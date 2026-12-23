#include "pipeline.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>

namespace pdc {

namespace {

struct Frame {
    uint64_t id = 0;
    uint64_t state_tag = 0;
    std::vector<uint64_t> data;
};

// Bounded lock-free SPSC ring buffer with cache-line padding
template <typename T>
class SpscQueue {
public:
    explicit SpscQueue(size_t capacity_pow2 = 64)
        : mask_(capacity_pow2 - 1), buf_(capacity_pow2) {}

    bool try_push(T& item) {
        size_t h = head_.load(std::memory_order_relaxed);
        size_t next = (h + 1) & mask_;
        if (next == tail_.load(std::memory_order_acquire)) {
            return false;
        }
        buf_[h] = std::move(item);
        head_.store(next, std::memory_order_release);
        return true;
    }

    bool try_pop(T& item) {
        size_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) {
            return false;
        }
        item = std::move(buf_[t]);
        tail_.store((t + 1) & mask_, std::memory_order_release);
        return true;
    }

    void push_blocking(T item) {
        int spins = 0;
        while (!try_push(item)) {
            if (++spins > 64) {
                std::this_thread::yield();
                spins = 0;
            }
        }
    }

    T pop_blocking() {
        T item;
        int spins = 0;
        while (!try_pop(item)) {
            if (++spins > 64) {
                std::this_thread::yield();
                spins = 0;
            }
        }
        return item;
    }

private:
    const size_t mask_;
    std::vector<T> buf_;
    alignas(64) std::atomic<size_t> head_{0};
    alignas(64) std::atomic<size_t> tail_{0};
};

// High-ILP compute kernel touching frame payload + 4 independent ALU lanes (models SIMD/DSP work).
// Stateful tasks keep/update a worker-local accumulator; stateless tasks depend only on frame data.
inline void execute_task_kernel(
    Frame& f,
    uint64_t iters,
    bool stateless,
    uint64_t& local_state
) {
    const size_t mask = f.data.size() - 4;
    uint64_t seed = stateless ? (f.id * 0x9e3779b97f4a7c15ULL + 1ULL) : local_state;
    uint64_t a0 = seed ^ 0x1111111111111111ULL;
    uint64_t a1 = seed ^ 0x2222222222222222ULL;
    uint64_t a2 = seed ^ 0x3333333333333333ULL;
    uint64_t a3 = seed ^ 0x4444444444444444ULL;
    uint64_t* ptr = f.data.data();

    for (uint64_t k = 0; k < iters; ++k) {
        size_t idx = (static_cast<size_t>(k) * 4) & mask;
        a0 = a0 * 0x9e3779b97f4a7c15ULL + ptr[idx];
        a1 = a1 * 0xbf58476d1ce4e5b9ULL + ptr[idx + 1];
        a2 = a2 * 0x94d049bb133111ebULL + ptr[idx + 2];
        a3 = a3 * 0x2545f4914f6cdd1dULL + ptr[idx + 3];
        ptr[idx]     = a0 ^ (a1 >> 7);
        ptr[idx + 1] = a1 ^ (a2 >> 11);
        ptr[idx + 2] = a2 ^ (a3 >> 13);
        ptr[idx + 3] = a3 ^ (a0 >> 17);
    }

    uint64_t combined = a0 ^ a1 ^ a2 ^ a3;
    if (!stateless) {
        local_state = combined;
        f.state_tag ^= combined;
    } else {
        f.state_tag ^= (combined & 0xFFFFULL);
    }
}

// Keeps the synthetic compute kernels observable to the optimizer in calibration
// runs, where frames are otherwise discarded after timing.
std::atomic<uint64_t> calibration_checksum{0};

uint64_t ns_to_iters(double us, double ns_per_iter) {
    if (ns_per_iter <= 0.0 || us <= 0.0) return 1;
    double iters = (us * 1000.0) / ns_per_iter;
    return static_cast<uint64_t>(std::max(1LL, std::llround(iters)));
}

} // namespace

CpuTopology detect_cpu_topology() {
    CpuTopology topo;
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    std::vector<uint8_t> buf(len);
    auto* info_base = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data());

    std::vector<std::vector<int>> cores;
    if (GetLogicalProcessorInformationEx(RelationProcessorCore, info_base, &len)) {
        DWORD offset = 0;
        while (offset < len) {
            auto* cur = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + offset);
            if (cur->Relationship == RelationProcessorCore) {
                std::vector<int> siblings;
                for (WORD g = 0; g < cur->Processor.GroupCount; ++g) {
                    KAFFINITY mask = cur->Processor.GroupMask[g].Mask;
                    for (int bit = 0; bit < 64; ++bit) {
                        if (mask & (static_cast<KAFFINITY>(1) << bit)) {
                            siblings.push_back(bit + g * 64);
                        }
                    }
                }
                if (!siblings.empty()) {
                    cores.push_back(std::move(siblings));
                }
            }
            offset += cur->Size;
        }
    }

    if (cores.empty()) {
        int n_log = static_cast<int>(std::thread::hardware_concurrency());
        if (n_log <= 0) n_log = 1;
        topo.physical_cores = n_log;
        topo.logical_cores = n_log;
        for (int i = 0; i < n_log; ++i) {
            topo.ordered_logical_ids.push_back(i);
            topo.physical_core_of.push_back(i);
        }
        return topo;
    }

    topo.physical_cores = static_cast<int>(cores.size());
    int max_id = 0;
    for (const auto& c : cores) {
        for (int id : c) max_id = std::max(max_id, id);
        topo.logical_cores += static_cast<int>(c.size());
    }
    topo.physical_core_of.assign(max_id + 1, 0);
    for (size_t p = 0; p < cores.size(); ++p) {
        for (int lid : cores[p]) {
            topo.physical_core_of[lid] = static_cast<int>(p);
        }
    }

    // Round-robin across physical cores: first primary thread of each core, then SMT siblings
    size_t max_smt = 0;
    for (const auto& c : cores) max_smt = std::max(max_smt, c.size());
    for (size_t s = 0; s < max_smt; ++s) {
        for (const auto& c : cores) {
            if (s < c.size()) {
                topo.ordered_logical_ids.push_back(c[s]);
            }
        }
    }
    return topo;
}

bool pin_current_thread(int logical_cpu_id) {
    if (logical_cpu_id < 0 || logical_cpu_id >= 64) return false;
    DWORD_PTR mask = (static_cast<DWORD_PTR>(1) << logical_cpu_id);
    return SetThreadAffinityMask(GetCurrentThread(), mask) != 0;
}

CalibrationParams calibrate_machine(int warmup_iters, int trials) {
    CpuTopology topo = detect_cpu_topology();
    CalibrationParams cal;

    // 1. Calibrate compute kernel speed (ns/iter) on physical core 0
    const uint64_t bench_iters = 400000;
    const size_t buf_u64s = 2048; // 16 KB (fits in L1 data cache)
    int cpu0 = topo.ordered_logical_ids[0];

    std::vector<double> solo_ns;
    for (int t = 0; t < trials + 2; ++t) {
        double measured_ns = 0.0;
        std::thread th([&]() {
            pin_current_thread(cpu0);
            Frame f;
            f.data.assign(buf_u64s, 0x123456789ABCDEF0ULL);
            uint64_t state = 42;
            // warmup
            for (int w = 0; w < warmup_iters; ++w) {
                execute_task_kernel(f, 5000, true, state);
            }
            auto t0 = std::chrono::steady_clock::now();
            execute_task_kernel(f, bench_iters, true, state);
            auto t1 = std::chrono::steady_clock::now();
            measured_ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
            calibration_checksum.fetch_xor(f.state_tag, std::memory_order_relaxed);
        });
        th.join();
        if (t >= 2) solo_ns.push_back(measured_ns / static_cast<double>(bench_iters));
    }
    std::sort(solo_ns.begin(), solo_ns.end());
    cal.ns_per_iter = solo_ns[solo_ns.size() / 2]; // median

    // 2. Calibrate Hyper-Threading slowdown alpha (2 threads pinned to same physical core)
    if (topo.logical_cores > topo.physical_cores) {
        // Find two logical CPUs sharing physical core 0
        int sib0 = topo.ordered_logical_ids[0];
        int sib1 = topo.ordered_logical_ids[topo.physical_cores];
        // Verify they share physical core 0
        for (int lid : topo.ordered_logical_ids) {
            if (lid != sib0 && topo.physical_core_of[lid] == topo.physical_core_of[sib0]) {
                sib1 = lid;
                break;
            }
        }

        std::vector<double> solo_pair_ns;
        std::vector<double> ht_pair_ns;
        const uint64_t ht_iters = 800000;
        for (int t = 0; t < trials; ++t) {
            // Use the identical kernel, iteration count, buffer size, and CPUs for
            // the solo and paired measurements. Comparing against the separately
            // calibrated ns_per_iter can hide SMT slowdown when that calibration
            // has a different cache or frequency state.
            double solo0 = 0.0, solo1 = 0.0;
            auto measure_solo = [&](int cpu_id, double& out_ns) {
                std::thread solo([&, cpu_id]() {
                    pin_current_thread(cpu_id);
                    Frame f;
                    f.data.assign(buf_u64s, 0xCAFEBABE12345678ULL);
                    uint64_t state = 99;
                    execute_task_kernel(f, 50000, true, state);
                    auto t0 = std::chrono::steady_clock::now();
                    execute_task_kernel(f, ht_iters, true, state);
                    auto t1 = std::chrono::steady_clock::now();
                    out_ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
                    calibration_checksum.fetch_xor(f.state_tag, std::memory_order_relaxed);
                });
                solo.join();
            };
            measure_solo(sib0, solo0);
            measure_solo(sib1, solo1);
            solo_pair_ns.push_back(0.5 * (solo0 + solo1));

            std::atomic<int> ready{0};
            std::atomic<bool> go{false};
            double ns0 = 0.0, ns1 = 0.0;

            auto worker = [&](int cpu_id, double& out_ns) {
                pin_current_thread(cpu_id);
                Frame f;
                f.data.assign(buf_u64s, 0xCAFEBABE12345678ULL);
                uint64_t state = 99;
                execute_task_kernel(f, 50000, true, state);
                ready.fetch_add(1, std::memory_order_release);
                while (!go.load(std::memory_order_acquire)) {}
                auto t0 = std::chrono::steady_clock::now();
                execute_task_kernel(f, ht_iters, true, state);
                auto t1 = std::chrono::steady_clock::now();
                out_ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
                calibration_checksum.fetch_xor(f.state_tag, std::memory_order_relaxed);
            };

            std::thread th0(worker, sib0, std::ref(ns0));
            std::thread th1(worker, sib1, std::ref(ns1));
            while (ready.load(std::memory_order_acquire) < 2) {
                std::this_thread::yield();
            }
            go.store(true, std::memory_order_release);
            th0.join();
            th1.join();

            double avg_ht = 0.5 * (ns0 + ns1);
            ht_pair_ns.push_back(avg_ht);
        }
        std::sort(solo_pair_ns.begin(), solo_pair_ns.end());
        std::sort(ht_pair_ns.begin(), ht_pair_ns.end());
        const double solo_median = solo_pair_ns[solo_pair_ns.size() / 2];
        const double paired_median = ht_pair_ns[ht_pair_ns.size() / 2];
        cal.ht_slowdown_alpha = std::max(1.0, paired_median / solo_median);
    } else {
        cal.ht_slowdown_alpha = 1.0;
    }

    // 3. Calibrate per-stage overhead delta using tiny-task pipelines of 1 stage vs K stages
    int max_phys_stages = std::min(4, topo.physical_cores);
    if (max_phys_stages >= 2) {
        const double tiny_w = 40.0; // 40 us tiny task
        std::vector<Task> t1 = {{tiny_w, false, "S0"}};
        TaskChain c1(t1);
        Schedule s1 = solve_otac(c1, 1);

        std::vector<Task> tk(max_phys_stages, Task{tiny_w, false, "Sk"});
        TaskChain ck(tk);
        Schedule sk = solve_otac(ck, max_phys_stages);

        std::vector<double> deltas;
        for (int t = 0; t < trials; ++t) {
            auto r1 = run_real_pipeline(c1, s1, topo, cal, 100, 600, 16384);
            auto rk = run_real_pipeline(ck, sk, topo, cal, 100, 600, 16384);
            // Both have simulated period 40 us. The excess period is the total
            // cost of (K-1) handoffs, so normalize to the per-boundary delta.
            double d = std::max(0.0, rk.measured_period_us - r1.measured_period_us);
            deltas.push_back(d / static_cast<double>(max_phys_stages - 1));
        }
        std::sort(deltas.begin(), deltas.end());
        cal.stage_overhead_us = deltas[deltas.size() / 2];

        // Measure replicated stage dispatch overhead if >= 3 physical cores
        if (topo.physical_cores >= 3) {
            int reps = std::min(3, topo.physical_cores);
            std::vector<Task> trep = {{tiny_w * reps, true, "Rep"}};
            TaskChain crep(trep);
            Schedule srep = solve_otac(crep, reps);
            std::vector<double> rep_oh;
            for (int t = 0; t < trials; ++t) {
                auto rr = run_real_pipeline(crep, srep, topo, cal, 100, 600, 16384);
                double excess = std::max(0.0, rr.measured_period_us - tiny_w);
                rep_oh.push_back(excess / std::max(1, reps - 1));
            }
            std::sort(rep_oh.begin(), rep_oh.end());
            cal.rep_overhead_us = rep_oh[rep_oh.size() / 2];
        }
    }

    return cal;
}

PipelineRunResult run_real_pipeline(
    const TaskChain& chain,
    const Schedule& sched,
    const CpuTopology& topo,
    const CalibrationParams& cal,
    int warmup_frames,
    int measured_frames,
    size_t frame_bytes
) {
    PipelineRunResult result;
    result.simulated_period_us = sched.period;
    result.simulated_fps = (sched.period > 0.0) ? (1e6 / sched.period) : 0.0;
    result.frames_processed = measured_frames;
    result.threads_used = sched.total_resources;

    const int K = static_cast<int>(sched.stages.size());
    const uint64_t total_frames = static_cast<uint64_t>(warmup_frames + measured_frames);
    const size_t num_u64 = std::max<size_t>(64, frame_bytes / sizeof(uint64_t));
    // Ensure power of 2 for bitmask indexing inside kernel
    size_t pow2_u64 = 64;
    while (pow2_u64 < num_u64) pow2_u64 <<= 1;

    // Precompute iteration counts for each task in the chain
    std::vector<uint64_t> task_iters(chain.size(), 1);
    for (int i = 0; i < chain.size(); ++i) {
        task_iters[i] = ns_to_iters(chain[i].weight, cal.ns_per_iter);
    }

    // Build stage-to-stage SPSC queue mesh: links[i][u][v] connects stage i replica u -> stage i+1 replica v
    using FramePtr = std::unique_ptr<Frame>;
    std::vector<std::vector<std::vector<std::unique_ptr<SpscQueue<FramePtr>>>>> links(std::max(0, K - 1));
    for (int i = 0; i + 1 < K; ++i) {
        int r_u = sched.stages[i].resources;
        int r_v = sched.stages[i + 1].resources;
        links[i].resize(r_u);
        for (int u = 0; u < r_u; ++u) {
            links[i][u].resize(r_v);
            for (int v = 0; v < r_v; ++v) {
                links[i][u][v] = std::make_unique<SpscQueue<FramePtr>>(64);
            }
        }
    }

    // Assign logical CPUs: guarantee uncontested solo physical cores to the heaviest stages first,
    // and place remaining threads onto HT-paired cores.
    const int P_phys = std::max(1, topo.physical_cores);
    const int B = sched.total_resources;
    const int h_pairs = std::min(P_phys, std::max(0, B - P_phys));
    const int n_solo = std::min(B, P_phys - h_pairs);

    std::vector<int> slot_cpus;
    slot_cpus.reserve(B);
    // First n_solo slots: primary thread of physical cores [h_pairs .. P_phys - 1] (never shared)
    for (int c = h_pairs; c < h_pairs + n_solo && c < topo.physical_cores; ++c) {
        slot_cpus.push_back(topo.ordered_logical_ids[c]);
    }
    // Remaining slots: primary + SMT siblings of physical cores [0 .. h_pairs - 1]
    for (int idx = 0; static_cast<int>(slot_cpus.size()) < B; ++idx) {
        int lid = topo.ordered_logical_ids[idx % topo.logical_cores];
        if (topo.physical_core_of[lid] < h_pairs || idx >= topo.logical_cores) {
            slot_cpus.push_back(lid);
        }
    }

    std::vector<int> stage_order(K);
    std::iota(stage_order.begin(), stage_order.end(), 0);
    std::sort(stage_order.begin(), stage_order.end(), [&](int a, int b) {
        // Pin using the original workload cost so two schedulers that return
        // the same partition do not receive different CPUs because their model
        // annotations differ.
        const auto& sa = sched.stages[a];
        const auto& sb = sched.stages[b];
        return chain.stage_weight(sa.begin, sa.end, sa.resources) >
               chain.stage_weight(sb.begin, sb.end, sb.resources);
    });

    std::vector<std::vector<int>> stage_cpus(K);
    int next_cpu_idx = 0;
    for (int i : stage_order) {
        int r_i = sched.stages[i].resources;
        stage_cpus[i].resize(r_i);
        for (int u = 0; u < r_i; ++u) {
            stage_cpus[i][u] = slot_cpus[next_cpu_idx % static_cast<int>(slot_cpus.size())];
            ++next_cpu_idx;
        }
    }

    std::atomic<int> ready_threads{0};
    std::atomic<bool> start_go{false};
    std::atomic<bool> pinning_ok{true};
    const int total_threads = sched.total_resources;

    std::atomic<int64_t> first_measured_ns{std::numeric_limits<int64_t>::max()};
    std::atomic<int64_t> last_measured_ns{0};
    std::atomic<uint64_t> completed_frames{0};
    std::atomic<uint64_t> pipeline_checksum{0};
    auto epoch_ref = std::chrono::steady_clock::now();

    std::vector<std::thread> workers;
    workers.reserve(total_threads);

    for (int i = 0; i < K; ++i) {
        Stage st = sched.stages[i];
        int r_i = st.resources;
        for (int u = 0; u < r_i; ++u) {
        int cpu_id = stage_cpus[i][u];
        workers.emplace_back([&, st, i, u, r_i, cpu_id]() {
                if (!pin_current_thread(cpu_id) ||
                    static_cast<int>(GetCurrentProcessorNumber()) != cpu_id) {
                    pinning_ok.store(false, std::memory_order_relaxed);
                }

                std::vector<uint64_t> task_states(st.size(), 0xA5A5A5A5A5A5A5A5ULL);

                ready_threads.fetch_add(1, std::memory_order_release);
                while (!start_go.load(std::memory_order_acquire)) {
                    std::this_thread::yield();
                }

                for (uint64_t fid = static_cast<uint64_t>(u); fid < total_frames; fid += static_cast<uint64_t>(r_i)) {
                    FramePtr frame;
                    if (i == 0) {
                        frame = std::make_unique<Frame>();
                        frame->id = fid;
                        frame->state_tag = fid;
                        frame->data.assign(pow2_u64, fid ^ 0x5555555555555555ULL);
                    } else {
                        int src_u = static_cast<int>(fid % static_cast<uint64_t>(sched.stages[i - 1].resources));
                        frame = links[i - 1][src_u][u]->pop_blocking();
                    }

                    // Execute all tasks fused in stage s_i
                    for (int t = st.begin; t <= st.end; ++t) {
                        execute_task_kernel(
                            *frame,
                            task_iters[t],
                            chain[t].stateless,
                            task_states[t - st.begin]
                        );
                    }

                    if (i + 1 < K) {
                        int dst_v = static_cast<int>(fid % static_cast<uint64_t>(sched.stages[i + 1].resources));
                        links[i][u][dst_v]->push_blocking(std::move(frame));
                    } else {
                        // Last stage: record steady-state measurement window
                        pipeline_checksum.fetch_xor(
                            frame->state_tag ^ (frame->id * 0x9e3779b97f4a7c15ULL),
                            std::memory_order_relaxed);
                        completed_frames.fetch_add(1, std::memory_order_relaxed);
                        if (fid >= static_cast<uint64_t>(warmup_frames)) {
                            int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now() - epoch_ref
                            ).count();

                            int64_t prev_min = first_measured_ns.load(std::memory_order_relaxed);
                            while (now_ns < prev_min &&
                                   !first_measured_ns.compare_exchange_weak(prev_min, now_ns, std::memory_order_relaxed)) {}

                            int64_t prev_max = last_measured_ns.load(std::memory_order_relaxed);
                            while (now_ns > prev_max &&
                                   !last_measured_ns.compare_exchange_weak(prev_max, now_ns, std::memory_order_relaxed)) {}
                        }
                    }
                }
            });
        }
    }

    while (ready_threads.load(std::memory_order_acquire) < total_threads) {
        std::this_thread::yield();
    }
    start_go.store(true, std::memory_order_release);

    for (auto& w : workers) w.join();
    result.pinning_ok = pinning_ok.load(std::memory_order_relaxed);
    result.checksum = pipeline_checksum.load(std::memory_order_relaxed);
    result.checksum_ok = completed_frames.load(std::memory_order_relaxed) == total_frames;

    double elapsed_ns = static_cast<double>(last_measured_ns.load() - first_measured_ns.load());
    if (elapsed_ns <= 0.0) elapsed_ns = 1.0;

    // Steady-state throughput over (measured_frames - 1) intervals between first and last measured exit
    double intervals = static_cast<double>(std::max(1, measured_frames - 1));
    result.total_time_ms = elapsed_ns / 1e6;
    result.measured_period_us = (elapsed_ns / 1000.0) / intervals;
    result.measured_fps = 1e6 / result.measured_period_us;
    if (result.simulated_fps > 0.0) {
        result.gap_percent = (result.simulated_fps - result.measured_fps) / result.simulated_fps * 100.0;
    }
    return result;
}

} // namespace pdc

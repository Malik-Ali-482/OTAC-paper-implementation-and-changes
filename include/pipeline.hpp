#pragma once

#include "scheduler.hpp"

#include <atomic>
#include <cstdint>
#include <vector>

namespace pdc {

struct CpuTopology {
    int physical_cores = 0;
    int logical_cores = 0;
    // Ordered list of logical CPU IDs: first all primary threads (1 per physical core),
    // then all SMT sibling threads.
    std::vector<int> ordered_logical_ids;
    // Map logical_id -> physical_core_id
    std::vector<int> physical_core_of;
};

struct PipelineRunResult {
    double measured_period_us = 0.0;
    double measured_fps = 0.0;
    double simulated_period_us = 0.0;
    double simulated_fps = 0.0;
    double gap_percent = 0.0; // (sim - measured) / sim * 100
    double total_time_ms = 0.0;
    int frames_processed = 0;
    int threads_used = 0;
    uint64_t checksum = 0;
    bool checksum_ok = true;
    bool pinning_ok = true;
};

struct CalibrationParams {
    double ns_per_iter = 0.0;        // Compute calibration on isolated physical core
    double ht_slowdown_alpha = 1.0;  // T_ht / T_solo (>1.0 means SMT sibling slows down threads)
    double stage_overhead_us = 0.0;  // Measured per-stage synchronization/handoff cost delta (us)
    double rep_overhead_us = 0.0;    // Additional per-replica dispatch cost (us per extra replica)
};

// Queries Windows processor topology (physical cores vs SMT logical CPUs)
CpuTopology detect_cpu_topology();

// Pins current thread to a specific logical CPU index
bool pin_current_thread(int logical_cpu_id);

// Calibrates compute kernel speed, SMT slowdown (alpha), and stage overhead (delta)
CalibrationParams calibrate_machine(int warmup_iters = 50, int trials = 5);

// Executes a TaskChain according to a Schedule using real pinned OS threads & SPSC queues
PipelineRunResult run_real_pipeline(
    const TaskChain& chain,
    const Schedule& sched,
    const CpuTopology& topo,
    const CalibrationParams& cal,
    int warmup_frames = 100,
    int measured_frames = 600,
    size_t frame_bytes = 16384
);

} // namespace pdc

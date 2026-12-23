#include "extension.hpp"
#include "pipeline.hpp"
#include "scheduler.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace pdc;

static TaskChain make_laptop_sdr_chain() {
    // Realistic 10-task scaled SDR-like chain (weights in us, scaled to run quickly on 4C/8T laptop)
    // Tasks 0-3: front-end stateful sync/filters; Tasks 4-8: stateless demod/LDPC/BCH; Task 9: stateful sink
    return TaskChain({
        {180.0, false, "1. Radio+AGC"},
        {220.0, false, "2. SyncCoarse"},
        {450.0, false, "3. FilterMatched"},
        {650.0, false, "4. SyncGardner"},
        {160.0, true,  "5. FreqFine"},
        {320.0, true,  "6. DemodPSK"},
        {1900.0, true, "7. DecoderLDPC"},
        {2400.0, true, "8. DecoderBCH"},
        {210.0, true,  "9. Descrambler"},
        {110.0, false, "10. Sink"},
    });
}

static std::string sched_str(const Schedule& s) {
    std::ostringstream oss;
    oss << "(";
    for (size_t i = 0; i < s.stages.size(); ++i) {
        if (i) oss << ",";
        oss << s.stages[i].size();
    }
    oss << ")|(";
    for (size_t i = 0; i < s.stages.size(); ++i) {
        if (i) oss << ",";
        oss << s.stages[i].resources;
    }
    oss << ")";
    return oss.str();
}

int main() {
    std::cout << std::unitbuf;
    fs::create_directories("results");

    CpuTopology topo = detect_cpu_topology();
    std::cout << "=== CPU Topology ===\n";
    std::cout << "Physical cores: " << topo.physical_cores
              << ", Logical CPUs: " << topo.logical_cores << "\n";

    std::cout << "\n=== Phase 3: Machine Calibration ===\n";
    CalibrationParams cal = calibrate_machine(50, 7);
    std::cout << std::fixed << std::setprecision(4)
              << "ns_per_iter       : " << cal.ns_per_iter << " ns\n"
              << "ht_slowdown_alpha : " << cal.ht_slowdown_alpha << " x\n"
              << "stage_overhead_us : " << cal.stage_overhead_us << " us\n"
              << "rep_overhead_us   : " << cal.rep_overhead_us << " us\n";

    {
        std::ofstream cfile("results/calibration.csv");
        cfile << "physical_cores,logical_cores,ns_per_iter,ht_slowdown_alpha,stage_overhead_us,rep_overhead_us\n";
        cfile << topo.physical_cores << "," << topo.logical_cores << ","
              << cal.ns_per_iter << "," << cal.ht_slowdown_alpha << ","
              << cal.stage_overhead_us << "," << cal.rep_overhead_us << "\n";
    }

    ExtModelParams ext_p;
    ext_p.physical_cores = topo.physical_cores;
    ext_p.ht_slowdown_alpha = cal.ht_slowdown_alpha;
    ext_p.stage_overhead_us = cal.stage_overhead_us;
    ext_p.rep_overhead_us = cal.rep_overhead_us;

    std::cout << "\n=== Phase 4a: Optimality Check (Modified OTAC vs Modified DP) ===\n";
    {
        std::ofstream opt_out("results/ext_optimality.csv");
        opt_out << "chain_id,N,SR,R,dp_ext_period,otac_ext_period,dp_R_used,otac_R_used,period_penalty_pct,status\n";
        int total_cases = 0;
        int optimal_cnt = 0;
        int excess_cnt = 0;
        int subopt_cnt = 0;
        int invalid_cnt = 0;
        double sum_gap_pct = 0.0;

        std::mt19937 ext_rng(20261209);
        std::uniform_int_distribution<int> n_dist(1, 25);
        std::uniform_int_distribution<int> r_dist(1, topo.logical_cores);
        std::uniform_real_distribution<double> sr_dist(0.0, 1.0);
        for (int cid = 0; cid < 1000; ++cid) {
            const int n = n_dist(ext_rng);
            const int R = r_dist(ext_rng);
            const double sr = sr_dist(ext_rng);
            TaskChain ch = generate_random_chain(n, 0.01, 35000.0, sr,
                                                   static_cast<unsigned int>(70000 + cid));
            Schedule s_dp = solve_dp_ext(ch, R, ext_p);
            Schedule s_otac = solve_otac_ext(ch, R, ext_p);

            std::string status = "optimal";
            double penalty_pct = 0.0;
            if (!s_dp.valid || !s_otac.valid) {
                status = "invalid";
                ++invalid_cnt;
            } else if (s_otac.period > s_dp.period * (1.0 + 1e-5)) {
                status = "suboptimal";
                ++subopt_cnt;
                penalty_pct = (s_otac.period - s_dp.period) / s_dp.period * 100.0;
                sum_gap_pct += penalty_pct;
            } else if (s_otac.total_resources > s_dp.total_resources) {
                status = "excess";
                ++excess_cnt;
            } else {
                ++optimal_cnt;
            }
            ++total_cases;
            opt_out << cid << "," << n << "," << sr << "," << R << ","
                    << s_dp.period << "," << s_otac.period << ","
                    << s_dp.total_resources << "," << s_otac.total_resources << ","
                    << penalty_pct << "," << status << "\n";
        }
        std::cout << "Tested " << total_cases << " chains (N=1..25, R=1.."
                  << topo.logical_cores << "):\n"
                  << "  Modified OTAC Optimal    : " << optimal_cnt << " (" << (100.0 * optimal_cnt / total_cases) << "%)\n"
                  << "  Modified OTAC Excess R'  : " << excess_cnt << "\n"
                  << "  Modified OTAC Suboptimal : " << subopt_cnt << " (" << (100.0 * subopt_cnt / total_cases) << "%)\n"
                  << "  Invalid solver outputs   : " << invalid_cnt << "\n";
        if (subopt_cnt > 0) {
            std::cout << "  Avg period penalty on suboptimal cases: +" << (sum_gap_pct / subopt_cnt) << "%\n";
        }
    }

    std::cout << "\n=== Phase 3 & 4b: Real Laptop Pipeline (Original OTAC vs Ext OTAC vs Ext DP) ===\n";
    {
        TaskChain chain = make_laptop_sdr_chain();
        // Baseline 1-core sequential measurement for speedup calculation
        Schedule seq_sched = solve_otac(chain, 1);
        const int reps = 10;
        std::vector<PipelineRunResult> baseline_trials;
        baseline_trials.reserve(reps);
        for (int t = 0; t < reps; ++t) {
            auto r = run_real_pipeline(chain, seq_sched, topo, cal, 60, 250, 16384);
            baseline_trials.push_back(std::move(r));
        }
        double seq_fps_sum = 0.0;
        std::ofstream baseline_out("results/real_pipeline_baseline.csv");
        baseline_out << "trial,measured_fps,measured_period_us,pinning_ok,checksum_ok,checksum\n";
        for (size_t i = 0; i < baseline_trials.size(); ++i) {
            const auto& b = baseline_trials[i];
            seq_fps_sum += b.measured_fps;
            baseline_out << i << "," << b.measured_fps << "," << b.measured_period_us
                         << "," << (b.pinning_ok ? "true" : "false")
                         << "," << (b.checksum_ok ? "true" : "false")
                         << "," << b.checksum << "\n";
        }
        baseline_out.flush();
        double baseline_1core_fps = seq_fps_sum / reps;
        std::cout << "1-core baseline measured FPS: " << baseline_1core_fps
                  << " (period=" << (1e6 / baseline_1core_fps) << " us, sim=" << seq_sched.period << " us)\n";

        std::ofstream bench_out("results/real_pipeline_bench.csv");
        bench_out << "R,algo,trial,R_used,sim_orig_fps,sim_ext_fps,measured_fps,speedup,efficiency_pct,gap_orig_pct,gap_ext_pct,pinning_ok,checksum_ok,checksum,schedule\n";
        bench_out.flush();

        for (int R = 1; R <= topo.logical_cores; ++R) {
            Schedule s_orig = solve_otac(chain, R);
            Schedule s_ext_otac = solve_otac_ext(chain, R, ext_p);
            Schedule s_ext_dp = solve_dp_ext(chain, R, ext_p);
            const char* names[] = {"OTAC_orig", "OTAC_ext", "DP_ext"};
            const Schedule* schedules[] = {&s_orig, &s_ext_otac, &s_ext_dp};
            double sums[3] = {0.0, 0.0, 0.0};

            // Interleave and rotate algorithm order across trials to reduce
            // bias from CPU frequency and temperature drift during the sweep.
            for (int t = 0; t < reps; ++t) {
                for (int offset = 0; offset < 3; ++offset) {
                    const int a = (t + offset) % 3;
                    const Schedule& s = *schedules[a];
                    const double sim_orig_fps = 1e6 / s.period;
                    const double sim_ext_fps = 1e6 / evaluate_schedule_ext(chain, s, ext_p);
                    PipelineRunResult rr = run_real_pipeline(chain, s, topo, cal, 60, 200, 16384);
                    if (!rr.pinning_ok || !rr.checksum_ok) {
                        std::cerr << "Pipeline validation failed at R=" << R
                                  << " algorithm=" << names[a] << " trial=" << t
                                  << " pinning=" << rr.pinning_ok
                                  << " checksum=" << rr.checksum_ok << "\n";
                    }
                    const double speedup = rr.measured_fps / baseline_1core_fps;
                    const double eff = (speedup / std::max(1, s.total_resources)) * 100.0;
                    const double gap_orig = (sim_orig_fps - rr.measured_fps) / sim_orig_fps * 100.0;
                    const double gap_ext = (sim_ext_fps - rr.measured_fps) / sim_ext_fps * 100.0;
                    sums[a] += rr.measured_fps;
                    bench_out << R << "," << names[a] << "," << t << "," << s.total_resources << ","
                              << sim_orig_fps << "," << sim_ext_fps << "," << rr.measured_fps << ","
                              << speedup << "," << eff << "," << gap_orig << "," << gap_ext << ","
                              << (rr.pinning_ok ? "true" : "false") << ","
                              << (rr.checksum_ok ? "true" : "false") << "," << rr.checksum << ",\""
                              << sched_str(s) << "\"\n";
                    bench_out.flush();
                }
            }
            for (int a = 0; a < 3; ++a) {
                const Schedule& s = *schedules[a];
                const double sim_orig_fps = 1e6 / s.period;
                const double sim_ext_fps = 1e6 / evaluate_schedule_ext(chain, s, ext_p);
                const double avg_fps = sums[a] / reps;
                std::cout << "R=" << R << " " << std::setw(9) << names[a]
                          << " R'=" << s.total_resources
                          << " | orig_sim=" << std::setw(7) << std::setprecision(1) << sim_orig_fps
                          << " ext_sim=" << std::setw(7) << sim_ext_fps
                          << " real=" << std::setw(7) << avg_fps
                          << " | gap_orig=" << std::setw(5) << ((sim_orig_fps - avg_fps) / sim_orig_fps * 100.0) << "%"
                          << " gap_ext=" << std::setw(5) << ((sim_ext_fps - avg_fps) / sim_ext_fps * 100.0) << "%"
                          << " | " << sched_str(s) << "\n";
            }
        }
    }

    std::cout << "\nSaved calibration, ext_optimality, and real_pipeline_bench CSVs to results/\n";
    return 0;
}

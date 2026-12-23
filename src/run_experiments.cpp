#include "scheduler.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace pdc;

static std::string stages_to_str(const Schedule& s) {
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

static void run_exec_time_experiment(const fs::path& out_path) {
    std::ofstream out(out_path);
    out << "algo,N,trial,time_sec\n";

    const int R = 128;
    const double SR = 0.2;
    const int trials = 30;
    const std::vector<int> Ns = {2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096};

    volatile double sink = 0.0; // prevent dead-code elimination

    for (int N : Ns) {
        std::cout << "[ExecTime] N=" << N << std::flush;
        for (int t = 0; t < trials; ++t) {
            TaskChain ch = generate_random_chain(N, 1.0, 10000.0, SR, static_cast<unsigned int>(N * 100 + t));

            auto bench = [&](const char* name, auto fn) {
                auto t0 = std::chrono::steady_clock::now();
                Schedule s = fn(ch, R);
                auto t1 = std::chrono::steady_clock::now();
                sink += s.period;
                double sec = std::chrono::duration<double>(t1 - t0).count();
                out << name << "," << N << "," << t << "," << std::setprecision(9) << sec << "\n";
            };

            bench("OTAC", solve_otac);
            bench("Nicol", solve_nicol);
            bench("RBm", solve_rbm);
            if (N <= 2048) {
                bench("RPTm", solve_rptm);
            }
            if (N <= 64) {
                bench("DP", solve_dp);
            }
            if (N <= 512) {
                bench("DP_opt", solve_dp_opt);
            }
        }
        std::cout << " done\n";
    }
    (void)sink;
}

static void run_sim_55k_experiment(const fs::path& out_path) {
    std::ofstream out(out_path);
    out << "chain_id,SR,R,algo,period_us,fps,R_used,quality\n";

    const int num_chains = 1000;
    const int N = 20;
    const std::vector<int> Rs = {5, 10, 15, 20, 25};
    const double eps = 1e-6;

    // Pre-generate 1000 base chains of 20 tasks; vary SR from 0.0 to 1.0 by flipping 2 tasks per step
    // (as described in Section 5.1.1: "for each chain, we vary their SR between zero and one with a step of 0.1")
    for (int cid = 0; cid < num_chains; ++cid) {
        if (cid % 200 == 0) {
            std::cout << "[Sim55k] chain " << cid << "/" << num_chains << "\n";
        }
        // Generate weights and a random permutation order in which tasks become stateless
        TaskChain base = generate_random_chain(N, 100.0, 35000.0, 0.0, static_cast<unsigned int>(50000 + cid));
        std::vector<int> flip_order(N);
        std::iota(flip_order.begin(), flip_order.end(), 0);
        // Deterministic shuffle per chain
        TaskChain perm_helper = generate_random_chain(N, 1.0, 2.0, 0.5, static_cast<unsigned int>(90000 + cid));
        // Simple Fisher-Yates using deterministic LCG for independence
        uint32_t st = static_cast<uint32_t>(1234567 + cid * 7919);
        for (int i = N - 1; i > 0; --i) {
            st = st * 1664525u + 1013904223u;
            int j = static_cast<int>(st % static_cast<uint32_t>(i + 1));
            std::swap(flip_order[i], flip_order[j]);
        }

        std::vector<Task> tasks = base.tasks();
        for (int sr_step = 0; sr_step <= 10; ++sr_step) {
            double sr = sr_step * 0.1;
            int k_sl = sr_step * 2;
            for (int i = 0; i < N; ++i) tasks[i].stateless = false;
            for (int i = 0; i < k_sl; ++i) tasks[flip_order[i]].stateless = true;
            TaskChain ch(tasks);

            for (int R : Rs) {
                Schedule s_otac = solve_otac(ch, R);
                Schedule s_nicol = solve_nicol(ch, R);
                Schedule s_rptm = solve_rptm(ch, R);
                Schedule s_rbm = solve_rbm(ch, R);

                auto write_row = [&](const char* name, const Schedule& s) {
                    std::string qual;
                    if (s.period > s_otac.period + eps * std::max(1.0, s_otac.period)) {
                        qual = "suboptimal";
                    } else if (s.total_resources > s_otac.total_resources) {
                        qual = "excess";
                    } else {
                        qual = "optimal";
                    }
                    double fps = 1e6 / s.period;
                    out << cid << "," << std::fixed << std::setprecision(1) << sr << ","
                        << R << "," << name << ","
                        << std::setprecision(4) << s.period << ","
                        << std::setprecision(4) << fps << ","
                        << s.total_resources << "," << qual << "\n";
                };

                write_row("OTAC", s_otac);
                write_row("Nicol", s_nicol);
                write_row("RPTm", s_rptm);
                write_row("RBm", s_rbm);
            }
        }
    }
}

static void run_dvbs2_experiment(const fs::path& out_path) {
    std::ofstream out(out_path);
    out << "R,algo,period_us,mbps,R_used,schedule\n";

    TaskChain dvbs2 = make_dvbs2_chain();
    // I = 16 frames/step, K = 14232 bits/frame -> 227,712 bits/step
    const double bits_per_step = 16.0 * 14232.0;

    for (int R = 1; R <= 36; ++R) {
        auto write_row = [&](const char* name, const Schedule& s) {
            double mbps = bits_per_step / s.period; // bits / us = Mbps
            out << R << "," << name << ","
                << std::fixed << std::setprecision(4) << s.period << ","
                << std::setprecision(4) << mbps << ","
                << s.total_resources << ",\"" << stages_to_str(s) << "\"\n";
        };
        write_row("OTAC", solve_otac(dvbs2, R));
        write_row("DP", solve_dp(dvbs2, R));
        write_row("Nicol", solve_nicol(dvbs2, R));
        write_row("RPTm", solve_rptm(dvbs2, R));
        write_row("RBm", solve_rbm(dvbs2, R));
    }
}

int main() {
    fs::create_directories("results");
    std::cout << "Running Phase 2 Paper Reproduction Experiments...\n";

    run_dvbs2_experiment("results/dvbs2_sim.csv");
    std::cout << "Saved results/dvbs2_sim.csv\n";

    run_exec_time_experiment("results/exec_time.csv");
    std::cout << "Saved results/exec_time.csv\n";

    run_sim_55k_experiment("results/sim_55k.csv");
    std::cout << "Saved results/sim_55k.csv\n";

    std::cout << "All Phase 2 simulations complete!\n";
    return 0;
}

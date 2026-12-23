#include "scheduler.hpp"

#include <cassert>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using namespace pdc;

static std::string format_sched(const Schedule& s) {
    std::ostringstream oss;
    oss << "P=" << std::fixed << std::setprecision(4) << s.period
        << " R'=" << s.total_resources << " |s|=(";
    for (size_t i = 0; i < s.stages.size(); ++i) {
        if (i) oss << ",";
        oss << s.stages[i].size();
    }
    oss << ") r=(";
    for (size_t i = 0; i < s.stages.size(); ++i) {
        if (i) oss << ",";
        oss << s.stages[i].resources;
    }
    oss << ")";
    return oss.str();
}

static bool approx_eq(double a, double b, double tol = 1e-6) {
    return std::abs(a - b) <= tol * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

int main() {
    std::cout << "=== Gate 1: Toy Example (Fig. 1, Section 2.1) ===\n";
    TaskChain toy = make_paper_toy_chain();

    for (int R : {3, 6}) {
        Schedule s_dp = solve_dp(toy, R);
        Schedule s_dpo = solve_dp_opt(toy, R);
        Schedule s_otac = solve_otac(toy, R);

        std::string err;
        assert(verify_schedule(toy, s_dp, R, &err) && err.c_str());
        assert(verify_schedule(toy, s_dpo, R, &err) && err.c_str());
        assert(verify_schedule(toy, s_otac, R, &err) && err.c_str());

        std::cout << "R=" << R << " DP  : " << format_sched(s_dp) << "\n";
        std::cout << "R=" << R << " DP+ : " << format_sched(s_dpo) << "\n";
        std::cout << "R=" << R << " OTAC: " << format_sched(s_otac) << "\n";

        assert(approx_eq(s_dp.period, s_otac.period));
        assert(s_dp.total_resources == s_otac.total_resources);
        assert(approx_eq(s_dp.period, s_dpo.period));
        assert(s_dp.total_resources == s_dpo.total_resources);

        if (R == 3) {
            assert(approx_eq(s_otac.period, 4.0) && s_otac.total_resources == 3);
        } else {
            assert(approx_eq(s_otac.period, 3.0) && s_otac.total_resources == 5);
        }
    }

    std::cout << "\n=== Gate 2: DVB-S2 Chain (Table 1, Fig. 2) ===\n";
    TaskChain dvbs2 = make_dvbs2_chain();
    {
        Schedule s_otac = solve_otac(dvbs2, 18);
        Schedule s_dp = solve_dp(dvbs2, 18);
        Schedule s_rptm = solve_rptm(dvbs2, 18);
        Schedule s_rbm = solve_rbm(dvbs2, 25);
        Schedule s_nicol = solve_nicol(dvbs2, 18);

        std::cout << "OTAC  (R=18): " << format_sched(s_otac) << "\n";
        std::cout << "DP    (R=18): " << format_sched(s_dp) << "\n";
        std::cout << "RPTm  (R=18): " << format_sched(s_rptm) << "\n";
        std::cout << "RBm   (R=25): " << format_sched(s_rbm) << "\n";
        std::cout << "Nicol (R=18): " << format_sched(s_nicol) << "\n";

        assert(approx_eq(s_otac.period, s_dp.period));
        assert(s_otac.total_resources == s_dp.total_resources);
        assert(s_otac.total_resources == 18);
        assert(s_otac.stages.size() == 5);
        // Expected |s| = (4, 1, 5, 7, 2), r = (1, 1, 1, 14, 1)
        std::vector<int> exp_sizes = {4, 1, 5, 7, 2};
        std::vector<int> exp_res = {1, 1, 1, 14, 1};
        for (size_t i = 0; i < 5; ++i) {
            assert(s_otac.stages[i].size() == exp_sizes[i]);
            assert(s_otac.stages[i].resources == exp_res[i]);
        }
    }

    std::cout << "\n=== Gate 3: Differential Oracle Test (OTAC vs DP vs DP+) ===\n";
    int cases = 0;
    for (int n : {1, 2, 5, 10, 15, 20}) {
        for (int R : {1, 2, 5, 10, 20}) {
            for (double sr : {0.0, 0.2, 0.5, 0.8, 1.0}) {
                for (int trial = 0; trial < 10; ++trial) {
                    unsigned int seed = static_cast<unsigned int>(n * 10000 + R * 100 + static_cast<int>(sr * 10) * 10 + trial);
                    TaskChain ch = generate_random_chain(n, 100.0, 35000.0, sr, seed);

                    Schedule s_dp = solve_dp(ch, R);
                    Schedule s_dpo = solve_dp_opt(ch, R);
                    Schedule s_otac = solve_otac(ch, R);
                    Schedule s_nicol = solve_nicol(ch, R);
                    Schedule s_rptm = solve_rptm(ch, R);
                    Schedule s_rbm = solve_rbm(ch, R);

                    std::string err;
                    if (!verify_schedule(ch, s_dp, R, &err)) {
                        std::cerr << "DP invalid: " << err << "\n";
                        return 1;
                    }
                    if (!verify_schedule(ch, s_dpo, R, &err)) {
                        std::cerr << "DP+ invalid: " << err << "\n";
                        return 1;
                    }
                    if (!verify_schedule(ch, s_otac, R, &err)) {
                        std::cerr << "OTAC invalid: " << err << "\n";
                        return 1;
                    }
                    if (!verify_schedule(ch, s_nicol, R, &err)) {
                        std::cerr << "Nicol invalid: " << err << "\n";
                        return 1;
                    }
                    if (!verify_schedule(ch, s_rptm, R, &err)) {
                        std::cerr << "RPTm invalid: " << err << "\n";
                        return 1;
                    }
                    if (!verify_schedule(ch, s_rbm, R, &err)) {
                        std::cerr << "RBm invalid: " << err << "\n";
                        return 1;
                    }

                    if (!approx_eq(s_dp.period, s_otac.period, 1e-5) || s_dp.total_resources != s_otac.total_resources) {
                        std::cerr << "MISMATCH OTAC vs DP! seed=" << seed
                                  << " n=" << n << " R=" << R << " sr=" << sr << "\n"
                                  << "  DP  : " << format_sched(s_dp) << "\n"
                                  << "  OTAC: " << format_sched(s_otac) << "\n";
                        return 1;
                    }
                    if (!approx_eq(s_dp.period, s_dpo.period, 1e-5) || s_dp.total_resources != s_dpo.total_resources) {
                        std::cerr << "MISMATCH DP+ vs DP! seed=" << seed
                                  << " n=" << n << " R=" << R << " sr=" << sr << "\n"
                                  << "  DP : " << format_sched(s_dp) << "\n"
                                  << "  DP+: " << format_sched(s_dpo) << "\n";
                        return 1;
                    }
                    // No baseline can beat DP/OTAC period
                    assert(s_nicol.period >= s_otac.period - 1e-6);
                    assert(s_rptm.period >= s_otac.period - 1e-6);
                    assert(s_rbm.period >= s_otac.period - 1e-6);
                    ++cases;
                }
            }
        }
    }
    std::cout << "Passed all " << cases << " differential test chains (100% OTAC == DP == DP+ match, all baselines valid)!\n";

    std::cout << "\n=== Gate 4: 5000 Random Differential Chains ===\n";
    std::mt19937 rng(20261209);
    std::uniform_int_distribution<int> n_dist(1, 25);
    std::uniform_int_distribution<int> r_dist(1, 20);
    std::uniform_real_distribution<double> sr_dist(0.0, 1.0);
    for (int trial = 0; trial < 5000; ++trial) {
        int n = n_dist(rng);
        int R = r_dist(rng);
        double sr = sr_dist(rng);
        TaskChain ch = generate_random_chain(n, 0.01, 35000.0, sr,
                                              static_cast<unsigned int>(trial + 900000));
        Schedule dp = solve_dp(ch, R);
        Schedule dpo = solve_dp_opt(ch, R);
        Schedule otac = solve_otac(ch, R);
        std::string err;
        if (!verify_schedule(ch, dp, R, &err) ||
            !verify_schedule(ch, dpo, R, &err) ||
            !verify_schedule(ch, otac, R, &err) ||
            !approx_eq(dp.period, dpo.period, 1e-5) ||
            !approx_eq(dp.period, otac.period, 1e-5) ||
            dp.total_resources != dpo.total_resources ||
            dp.total_resources != otac.total_resources) {
            std::cerr << "5000-chain differential failure at trial=" << trial
                      << " N=" << n << " R=" << R << " SR=" << sr
                      << " error=" << err << "\n"
                      << "DP: " << format_sched(dp) << "\n"
                      << "OTAC: " << format_sched(otac) << "\n";
            return 1;
        }
    }
    std::cout << "Passed all 5000 random chains with DP == DP+ == OTAC.\n";

    std::cout << "\n=== Gate 5: Explicit Scheduler Edge Cases ===\n";
    TaskChain huge_stateful({{1.0e9, false, "huge-stateful"}});
    for (int R : {1, 20}) {
        Schedule h = solve_otac(huge_stateful, R);
        std::string err;
        assert(verify_schedule(huge_stateful, h, R, &err));
        assert(h.stages.size() == 1 && h.stages[0].resources == 1);
        assert(approx_eq(h.period, 1.0e9));
    }
    TaskChain tiny({{1.0e-6, true, "tiny-a"}, {1.0e-6, true, "tiny-b"}});
    Schedule tiny_s = solve_otac(tiny, 20);
    std::string tiny_err;
    assert(verify_schedule(tiny, tiny_s, 20, &tiny_err));
    assert(tiny_s.period > 0.0 && tiny_s.period < 1.0e-6);
    std::cout << "Passed stateful-over-period, R>N, and tiny-positive-weight cases.\n";
    return 0;
}

#include "scheduler.hpp"

#include <cmath>
#include <limits>
#include <numeric>
#include <sstream>

namespace pdc {

namespace {

constexpr double kEps = 1e-9;
constexpr double kInf = std::numeric_limits<double>::infinity();

Schedule make_empty_schedule() {
    return Schedule{kInf, 0, {}, false};
}

void finalize_schedule(const TaskChain& chain, Schedule& sched) {
    double max_w = 0.0;
    int total_r = 0;
    for (auto& st : sched.stages) {
        st.stateless = chain.is_stateless(st.begin, st.end);
        if (!st.stateless) {
            st.resources = 1;
        }
        st.weight = chain.stage_weight(st.begin, st.end, st.resources);
        max_w = std::max(max_w, st.weight);
        total_r += st.resources;
    }
    sched.period = max_w;
    sched.total_resources = total_r;
    sched.valid = !sched.stages.empty();
}

// Merge consecutive stateless stages, summing their assigned resources
void merge_consecutive_stateless(const TaskChain& chain, std::vector<Stage>& stages) {
    if (stages.empty()) return;
    std::vector<Stage> merged;
    merged.reserve(stages.size());
    for (const auto& st : stages) {
        bool sl = chain.is_stateless(st.begin, st.end);
        if (!merged.empty() && merged.back().stateless && sl) {
            merged.back().end = st.end;
            merged.back().resources += st.resources;
        } else {
            Stage copy = st;
            copy.stateless = sl;
            if (!sl) copy.resources = 1;
            merged.push_back(copy);
        }
    }
    stages.swap(merged);
}

struct ProbeResult {
    bool valid = false;
    double period = kInf;
    int total_resources = 0;
    std::vector<Stage> stages;
};

int tight_resources(const TaskChain& chain, int b, int e, double p_plus) {
    double w1 = chain.stage_weight(b, e, 1);
    if (w1 <= p_plus + kEps) return 1;
    int r = static_cast<int>(std::ceil(w1 / p_plus));
    if (r < 1) r = 1;
    while (r > 1 && chain.stage_weight(b, e, r - 1) <= p_plus + kEps) {
        --r;
    }
    while (chain.stage_weight(b, e, r) > p_plus + kEps) {
        ++r;
    }
    return r;
}

// Algorithm 1: PROBE(P+) from Orhan et al. (JPDC 2025)
ProbeResult otac_probe(const TaskChain& chain, double p_plus, int R) {
    const int N = chain.size();
    ProbeResult res;
    if (N == 0 || R < 1 || p_plus <= 0.0) return res;

    int e = 0; // 0-based: [b, e)
    while (e < N) {
        int b = e;
        e = b + 1;

        // Guard: if the starting task is stateful and alone exceeds P+, impossible
        if (!chain[b].stateless && chain[b].weight > p_plus + kEps) {
            res.valid = false;
            res.period = p_plus;
            return res;
        }

        // Lines 6-7: Add tasks to s_i while they fit on 1 resource
        while (e < N && chain.stage_weight(b, e, 1) <= p_plus + kEps) {
            ++e;
        }

        int r_i = 1;
        if (chain.is_stateless(b, e - 1)) {
            r_i = tight_resources(chain, b, e - 1, p_plus);
        }

        // Line 9: Has not fitted all tasks and s_i is stateless
        if (e < N && chain.is_stateless(b, e - 1)) {
            int f = e;
            // Lines 11-12: Pack all consecutive stateless tasks
            while (f < N && chain[f].stateless) {
                ++f;
            }
            r_i = tight_resources(chain, b, f - 1, p_plus);

            if (f >= N) {
                // Line 14-15: No more successors
                e = f;
            } else if (e != f) {
                // Lines 16-25: tau_f is stateful; try leaving suffix stateless tasks for it
                // First ensure tau_f alone fits in 1 resource; if not, fail fast
                if (chain[f].weight > p_plus + kEps) {
                    res.valid = false;
                    res.period = p_plus;
                    return res;
                }
                e = f;
                while (e > b && chain.stage_weight(e - 1, f, 1) <= p_plus + kEps) {
                    --e;
                }
                if (e > b && r_i > 1 && chain.stage_weight(b, e - 1, r_i - 1) <= p_plus + kEps) {
                    r_i = r_i - 1;
                    while (e < f && chain.stage_weight(b, e, r_i) <= p_plus + kEps) {
                        ++e;
                    }
                } else {
                    e = f;
                    r_i = tight_resources(chain, b, e - 1, p_plus);
                }
            }
        }

        Stage st;
        st.begin = b;
        st.end = e - 1;
        st.stateless = chain.is_stateless(b, e - 1);
        st.resources = st.stateless ? r_i : 1;
        st.weight = chain.stage_weight(st.begin, st.end, st.resources);
        res.stages.push_back(st);
        res.total_resources += st.resources;
    }

    if (res.total_resources <= R) {
        double p_sol = 0.0;
        for (const auto& st : res.stages) {
            p_sol = std::max(p_sol, st.weight);
        }
        res.valid = true;
        res.period = p_sol;
        return res;
    }

    res.valid = false;
    res.period = p_plus;
    return res;
}

ProbeResult nicol_probe(const TaskChain& chain, double p_plus, int R) {
    const int N = chain.size();
    ProbeResult res;
    if (N == 0 || R < 1 || p_plus <= 0.0) return res;

    int e = 0;
    while (e < N) {
        int b = e;
        if (chain[b].weight > p_plus + kEps) {
            res.valid = false;
            res.period = p_plus;
            return res;
        }
        e = b + 1;
        while (e < N && chain.interval_weight_sum(b, e) <= p_plus + kEps) {
            ++e;
        }
        Stage st;
        st.begin = b;
        st.end = e - 1;
        st.stateless = chain.is_stateless(b, e - 1);
        st.resources = 1;
        st.weight = chain.interval_weight_sum(b, e - 1);
        res.stages.push_back(st);
        res.total_resources += 1;
    }

    if (res.total_resources <= R) {
        double p_sol = 0.0;
        for (const auto& st : res.stages) {
            p_sol = std::max(p_sol, st.weight);
        }
        res.valid = true;
        res.period = p_sol;
        return res;
    }

    res.valid = false;
    res.period = p_plus;
    return res;
}

void rbm_recurse(const TaskChain& chain, int b, int e, int r, std::vector<Stage>& out) {
    if (b == e || r <= 1) {
        Stage st;
        st.begin = b;
        st.end = e;
        st.stateless = chain.is_stateless(b, e);
        st.resources = st.stateless ? std::max(1, r) : 1;
        out.push_back(st);
        return;
    }

    double w_total = chain.interval_weight_sum(b, e);
    int best_m = b;
    double best_diff = kInf;
    for (int m = b; m < e; ++m) {
        double w_left = chain.interval_weight_sum(b, m);
        double w_right = w_total - w_left;
        double diff = std::abs(w_left - w_right);
        if (diff < best_diff) {
            best_diff = diff;
            best_m = m;
        }
    }

    double w_left = chain.interval_weight_sum(b, best_m);
    int r_left = static_cast<int>(std::llround(r * (w_left / w_total)));
    r_left = std::max(1, std::min(r - 1, r_left));
    int r_right = r - r_left;

    rbm_recurse(chain, b, best_m, r_left, out);
    rbm_recurse(chain, best_m + 1, e, r_right, out);
}

} // namespace

// Algorithm 3: Standard DP in O(N^2 R^2) time and O(N R) space
Schedule solve_dp(const TaskChain& chain, int R) {
    const int N = chain.size();
    if (N == 0 || R < 1) return make_empty_schedule();

    const int stride = R + 1;
    std::vector<double> time_dp((N + 1) * stride, kInf);
    std::vector<int> interval_dp((N + 1) * stride, 0);
    std::vector<int> res_stage_dp((N + 1) * stride, 0);
    std::vector<int> total_res_dp((N + 1) * stride, std::numeric_limits<int>::max() / 4);

    auto idx = [stride](int i, int r) { return i * stride + r; };

    // Base cases: single stage [0, i-1]
    for (int i = 1; i <= N; ++i) {
        bool sl = chain.is_stateless(0, i - 1);
        for (int r = 1; r <= R; ++r) {
            int r_prime = sl ? r : 1;
            int id = idx(i, r);
            time_dp[id] = chain.stage_weight(0, i - 1, r_prime);
            interval_dp[id] = i;
            res_stage_dp[id] = r_prime;
            total_res_dp[id] = r_prime;
        }
    }

    // Recurrence Eq. (3)
    for (int i = 2; i <= N; ++i) {
        for (int r = 2; r <= R; ++r) {
            int id = idx(i, r);
            for (int j = 1; j < i; ++j) {
                bool sl = chain.is_stateless(j, i - 1);
                for (int q = 1; q < r; ++q) {
                    int r_prime = sl ? (r - q) : 1;
                    double t = std::max(time_dp[idx(j, q)], chain.stage_weight(j, i - 1, r_prime));
                    int used = total_res_dp[idx(j, q)] + r_prime;
                    if (t < time_dp[id] - kEps ||
                        (std::abs(t - time_dp[id]) <= kEps && used < total_res_dp[id])) {
                        time_dp[id] = t;
                        interval_dp[id] = i - j;
                        res_stage_dp[id] = r_prime;
                        total_res_dp[id] = used;
                    }
                }
            }
        }
    }

    int best_r = 1;
    double best_p = time_dp[idx(N, 1)];
    for (int r = 2; r <= R; ++r) {
        double p = time_dp[idx(N, r)];
        if (p < best_p - kEps) {
            best_p = p;
            best_r = r;
        }
    }

    Schedule sched;
    int cur_i = N;
    int cur_r = best_r;
    while (cur_i > 0) {
        int id = idx(cur_i, cur_r);
        int len = interval_dp[id];
        int r_used = res_stage_dp[id];
        Stage st;
        st.begin = cur_i - len;
        st.end = cur_i - 1;
        st.resources = r_used;
        sched.stages.push_back(st);
        cur_i -= len;
        cur_r -= r_used;
    }
    std::reverse(sched.stages.begin(), sched.stages.end());
    finalize_schedule(chain, sched);
    return sched;
}

// Appendix A.3: Optimized DP in O(N R (N + R)) time
Schedule solve_dp_opt(const TaskChain& chain, int R) {
    const int N = chain.size();
    if (N == 0 || R < 1) return make_empty_schedule();

    const int stride = R + 1;
    std::vector<double> time_dp((N + 1) * stride, kInf);
    std::vector<int> interval_dp((N + 1) * stride, 0);
    std::vector<int> res_stage_dp((N + 1) * stride, 0);
    std::vector<int> total_res_dp((N + 1) * stride, std::numeric_limits<int>::max() / 4);

    auto idx = [stride](int i, int r) { return i * stride + r; };

    for (int i = 1; i <= N; ++i) {
        bool sl = chain.is_stateless(0, i - 1);
        for (int r = 1; r <= R; ++r) {
            int r_prime = sl ? r : 1;
            int id = idx(i, r);
            time_dp[id] = chain.stage_weight(0, i - 1, r_prime);
            interval_dp[id] = i;
            res_stage_dp[id] = r_prime;
            total_res_dp[id] = r_prime;
        }
    }

    for (int i = 2; i <= N; ++i) {
        for (int r = 2; r <= R; ++r) {
            int id = idx(i, r);
            int j = i - 1;
            int q = r - 1;
            while (j >= 1 && q >= 1) {
                bool sl = chain.is_stateless(j, i - 1);
                int r_prime = sl ? (r - q) : 1;
                double prev_p = time_dp[idx(j, q)];
                double last_w = chain.stage_weight(j, i - 1, r_prime);
                double t = std::max(prev_p, last_w);
                int used = total_res_dp[idx(j, q)] + r_prime;

                if (t < time_dp[id] - kEps ||
                    (std::abs(t - time_dp[id]) <= kEps && used < total_res_dp[id])) {
                    time_dp[id] = t;
                    interval_dp[id] = i - j;
                    res_stage_dp[id] = r_prime;
                    total_res_dp[id] = used;
                }

                if (prev_p > last_w + kEps) {
                    --j;
                } else if (last_w > prev_p + kEps) {
                    if (sl) {
                        --q;
                    } else {
                        break;
                    }
                } else {
                    break;
                }
            }
        }
    }

    int best_r = 1;
    double best_p = time_dp[idx(N, 1)];
    for (int r = 2; r <= R; ++r) {
        double p = time_dp[idx(N, r)];
        if (p < best_p - kEps) {
            best_p = p;
            best_r = r;
        }
    }

    Schedule sched;
    int cur_i = N;
    int cur_r = best_r;
    while (cur_i > 0) {
        int id = idx(cur_i, cur_r);
        int len = interval_dp[id];
        int r_used = res_stage_dp[id];
        Stage st;
        st.begin = cur_i - len;
        st.end = cur_i - 1;
        st.resources = r_used;
        sched.stages.push_back(st);
        cur_i -= len;
        cur_r -= r_used;
    }
    std::reverse(sched.stages.begin(), sched.stages.end());
    finalize_schedule(chain, sched);
    return sched;
}

// Algorithm 2: SOLVE(N, R) using OTAC PROBE
Schedule solve_otac(const TaskChain& chain, int R) {
    const int N = chain.size();
    if (N == 0 || R < 1) return make_empty_schedule();

    double p_min = chain.total_weight() / static_cast<double>(R);
    double p_max = p_min + chain.max_task_weight();

    // Initialize best with p_max (guaranteed valid upper bound)
    ProbeResult best = otac_probe(chain, p_max, R);
    if (!best.valid) {
        best = otac_probe(chain, chain.total_weight(), R);
        p_max = chain.total_weight();
    }

    // Scale the binary-search tolerance to the workload's time units. An
    // absolute 1/R tolerance can exceed the entire feasible-period range for
    // tiny but valid task weights (e.g. sub-microsecond kernels).
    double stop_tol = std::max(1e-12, 1e-9 * std::max(std::abs(p_min), std::abs(p_max)));
    for (int iter = 0; iter < 120 && (p_max - p_min) >= stop_tol; ++iter) {
        double p_mid = 0.5 * (p_max + p_min);
        ProbeResult res = otac_probe(chain, p_mid, R);
        if (res.valid) {
            best = std::move(res);
            if (p_max - best.period < 1e-12 * p_max) {
                p_max = p_mid;
            } else {
                p_max = best.period;
            }
        } else {
            p_min = p_mid;
        }
    }

    Schedule sched;
    sched.stages = std::move(best.stages);
    finalize_schedule(chain, sched);
    return sched;
}

// Nicol's algorithm: optimal pipelining-only (no replication)
Schedule solve_nicol(const TaskChain& chain, int R) {
    const int N = chain.size();
    if (N == 0 || R < 1) return make_empty_schedule();

    double max_w = chain.max_task_weight();
    double total_w = chain.total_weight();
    double p_min = std::max(max_w, total_w / static_cast<double>(R));
    double p_max = total_w;

    ProbeResult best = nicol_probe(chain, p_max, R);
    double stop_tol = std::max(1.0 / static_cast<double>(R), 1e-9);
    for (int iter = 0; iter < 120 && (p_max - p_min) >= stop_tol; ++iter) {
        double p_mid = 0.5 * (p_max + p_min);
        ProbeResult res = nicol_probe(chain, p_mid, R);
        if (res.valid) {
            best = std::move(res);
            p_max = best.period;
        } else {
            p_min = p_mid;
        }
    }
    // Check p_min directly in case exact optimum sits at the lower bound
    ProbeResult check_min = nicol_probe(chain, p_min, R);
    if (check_min.valid && check_min.period <= best.period + kEps) {
        best = std::move(check_min);
    }

    Schedule sched;
    sched.stages = std::move(best.stages);
    finalize_schedule(chain, sched);
    return sched;
}

// RPTm: 1 core per task; fuse smallest neighboring pair if R < N; merge stateless stages; assign excess if R > N
Schedule solve_rptm(const TaskChain& chain, int R) {
    const int N = chain.size();
    if (N == 0 || R < 1) return make_empty_schedule();

    std::vector<Stage> stages;
    stages.reserve(N);
    for (int i = 0; i < N; ++i) {
        Stage st;
        st.begin = i;
        st.end = i;
        st.resources = 1;
        st.stateless = chain[i].stateless;
        st.weight = chain[i].weight;
        stages.push_back(st);
    }

    // Fuse neighboring stages with smallest combined weight while #stages > R
    while (static_cast<int>(stages.size()) > R) {
        int best_idx = 0;
        double best_sum = kInf;
        for (int k = 0; k + 1 < static_cast<int>(stages.size()); ++k) {
            double combined = chain.interval_weight_sum(stages[k].begin, stages[k + 1].end);
            if (combined < best_sum) {
                best_sum = combined;
                best_idx = k;
            }
        }
        stages[best_idx].end = stages[best_idx + 1].end;
        stages[best_idx].stateless = chain.is_stateless(stages[best_idx].begin, stages[best_idx].end);
        stages[best_idx].resources = 1;
        stages.erase(stages.begin() + best_idx + 1);
    }

    // Merge consecutive stateless stages to share resources
    merge_consecutive_stateless(chain, stages);

    // If R > N (unused cores remain), distribute extra cores across stateless stages
    int used = 0;
    for (const auto& st : stages) used += st.resources;
    int extra = R - used;
    if (extra > 0) {
        std::vector<int> sl_indices;
        for (int k = 0; k < static_cast<int>(stages.size()); ++k) {
            if (stages[k].stateless) sl_indices.push_back(k);
        }
        if (!sl_indices.empty()) {
            while (extra > 0) {
                int best_k = sl_indices[0];
                double heaviest = -1.0;
                for (int k : sl_indices) {
                    double w = chain.stage_weight(stages[k].begin, stages[k].end, stages[k].resources);
                    if (w > heaviest) {
                        heaviest = w;
                        best_k = k;
                    }
                }
                stages[best_k].resources += 1;
                --extra;
            }
        }
    }

    Schedule sched;
    sched.stages = std::move(stages);
    finalize_schedule(chain, sched);
    return sched;
}

// RBm: Recursive bipartitioning + RPTm stateless merge at the end
Schedule solve_rbm(const TaskChain& chain, int R) {
    const int N = chain.size();
    if (N == 0 || R < 1) return make_empty_schedule();

    std::vector<Stage> stages;
    rbm_recurse(chain, 0, N - 1, R, stages);
    merge_consecutive_stateless(chain, stages);

    Schedule sched;
    sched.stages = std::move(stages);
    finalize_schedule(chain, sched);
    return sched;
}

bool verify_schedule(const TaskChain& chain, const Schedule& sched, int R, std::string* err) {
    auto fail = [err](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };

    if (!sched.valid || sched.stages.empty()) return fail("Schedule marked invalid or empty");
    if (sched.stages.front().begin != 0) return fail("First stage does not start at task 0");
    if (sched.stages.back().end != chain.size() - 1) return fail("Last stage does not end at N-1");

    int total_r = 0;
    double max_w = 0.0;
    for (size_t i = 0; i < sched.stages.size(); ++i) {
        const auto& st = sched.stages[i];
        if (st.begin > st.end) return fail("Stage has begin > end");
        if (i > 0 && st.begin != sched.stages[i - 1].end + 1) {
            return fail("Non-contiguous stages");
        }
        bool sl = chain.is_stateless(st.begin, st.end);
        if (!sl && st.resources != 1) {
            return fail("Stateful stage assigned != 1 resource");
        }
        if (st.resources < 1) return fail("Stage assigned < 1 resource");
        total_r += st.resources;
        max_w = std::max(max_w, chain.stage_weight(st.begin, st.end, st.resources));
    }

    if (total_r != sched.total_resources) return fail("total_resources mismatch");
    if (total_r > R) return fail("Exceeds resource budget R");
    if (std::abs(max_w - sched.period) > 1e-6 * std::max(1.0, max_w)) {
        std::ostringstream oss;
        oss << "Period mismatch: stored=" << sched.period << ", computed=" << max_w;
        return fail(oss.str());
    }
    return true;
}

} // namespace pdc

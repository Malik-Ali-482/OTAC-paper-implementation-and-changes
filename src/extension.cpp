#include "extension.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace pdc {

namespace {

constexpr double kEps = 1e-9;
constexpr double kInf = std::numeric_limits<double>::infinity();

double stage_overhead(int num_stages, int r_i, const ExtModelParams& p) {
    if (num_stages <= 1 && r_i <= 1) return 0.0;
    return p.stage_overhead_us + p.rep_overhead_us * static_cast<double>(std::max(0, r_i - 1));
}

// Compute effective stage period given s_solo physical cores and h_ht HT-sibling threads
double stage_weight_slots(
    const TaskChain& chain,
    int b,
    int e,
    int s_solo,
    int h_ht,
    int total_stages_hint,
    const ExtModelParams& p
) {
    int r = s_solo + h_ht;
    if (r < 1 || b > e) return kInf;
    bool sl = chain.is_stateless(b, e);
    if (!sl && r != 1) return kInf;

    double w_sum = chain.interval_weight_sum(b, e);
    double eff_cap = static_cast<double>(s_solo) + static_cast<double>(h_ht) / p.ht_slowdown_alpha;
    double ovh = stage_overhead(total_stages_hint, r, p);
    return (w_sum / eff_cap) + ovh;
}

} // namespace

double evaluate_schedule_ext(const TaskChain& chain, const Schedule& sched, const ExtModelParams& p) {
    if (!sched.valid || sched.stages.empty()) return kInf;
    const int K = static_cast<int>(sched.stages.size());
    const int B = sched.total_resources;
    const int P_phys = std::max(1, p.physical_cores);

    // Physical-first allocation: how many physical cores remain solo vs become HT-paired?
    int h_pairs = std::min(P_phys, std::max(0, B - P_phys));
    int n_solo = std::min(B, P_phys - h_pairs);
    int n_ht = B - n_solo; // equals 2 * h_pairs when B <= 2 * P_phys

    // Assign solo physical cores to stages with largest base (un-slowed) weight first
    // (mirrors smart pinning where critical stages avoid HT siblings)
    std::vector<int> order(K);
    for (int i = 0; i < K; ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        double wa = chain.stage_weight(sched.stages[a].begin, sched.stages[a].end, sched.stages[a].resources);
        double wb = chain.stage_weight(sched.stages[b].begin, sched.stages[b].end, sched.stages[b].resources);
        return wa > wb;
    });

    int rem_solo = n_solo;
    int rem_ht = n_ht;
    double max_p = 0.0;
    for (int idx : order) {
        const auto& st = sched.stages[idx];
        int r = st.resources;
        int take_solo = std::min(r, rem_solo);
        int take_ht = r - take_solo;
        rem_solo -= take_solo;
        rem_ht -= take_ht;
        (void)rem_ht;
        double w = stage_weight_slots(chain, st.begin, st.end, take_solo, take_ht, K, p);
        max_p = std::max(max_p, w);
    }
    return max_p;
}

Schedule solve_dp_ext(const TaskChain& chain, int R, const ExtModelParams& p) {
    const int N = chain.size();
    if (N == 0 || R < 1) return Schedule{kInf, 0, {}, false};

    const int P_phys = std::max(1, p.physical_cores);
    const int max_B = std::min(R, 2 * P_phys);

    Schedule global_best{kInf, 0, {}, false};

    // Test each exact thread budget B = 1 .. max_B so global HT pairing h = max(0, B - P_phys) is exact
    for (int B = 1; B <= max_B; ++B) {
        int h_pairs = std::max(0, B - P_phys);
        int S_tot = std::min(B, P_phys - h_pairs);
        int H_tot = B - S_tot;

        auto idx = [&](int i, int s, int h) {
            return (i * (S_tot + 1) + s) * (H_tot + 1) + h;
        };
        const int total_states = (N + 1) * (S_tot + 1) * (H_tot + 1);
        std::vector<double> dp(total_states, kInf);
        std::vector<int> prev_j(total_states, -1);
        std::vector<int> used_ds(total_states, 0);
        std::vector<int> used_dh(total_states, 0);

        // Base case: single stage [0, i-1]
        for (int i = 1; i <= N; ++i) {
            bool sl = chain.is_stateless(0, i - 1);
            for (int ds = 0; ds <= S_tot; ++ds) {
                for (int dh = 0; dh <= H_tot; ++dh) {
                    int r = ds + dh;
                    if (r < 1) continue;
                    if (!sl && r != 1) continue;
                    int hint_stages = (r > 1) ? 2 : 1; // r>1 still incurs rep overhead
                    double w = stage_weight_slots(chain, 0, i - 1, ds, dh, hint_stages, p);
                    int id = idx(i, ds, dh);
                    dp[id] = w;
                    prev_j[id] = 0;
                    used_ds[id] = ds;
                    used_dh[id] = dh;
                }
            }
        }

        // Transitions: K >= 2 stages
        for (int i = 2; i <= N; ++i) {
            for (int s = 0; s <= S_tot; ++s) {
                for (int h = 0; h <= H_tot; ++h) {
                    if (s + h < 2) continue;
                    int id = idx(i, s, h);
                    for (int j = 1; j < i; ++j) {
                        bool sl = chain.is_stateless(j, i - 1);
                        for (int ds = 0; ds <= s; ++ds) {
                            for (int dh = 0; dh <= h; ++dh) {
                                int r_last = ds + dh;
                                if (r_last < 1) continue;
                                if (!sl && r_last != 1) continue;
                                int prev_s = s - ds;
                                int prev_h = h - dh;
                                if (prev_s + prev_h < 1) continue;
                                double prev_p = dp[idx(j, prev_s, prev_h)];
                                if (!std::isfinite(prev_p)) continue;

                                double last_w = stage_weight_slots(chain, j, i - 1, ds, dh, 2, p);
                                double t = std::max(prev_p, last_w);
                                if (t < dp[id] - kEps) {
                                    dp[id] = t;
                                    prev_j[id] = j;
                                    used_ds[id] = ds;
                                    used_dh[id] = dh;
                                }
                            }
                        }
                    }
                }
            }
        }

        double p_B = dp[idx(N, S_tot, H_tot)];
        if (p_B < global_best.period - kEps ||
            (std::abs(p_B - global_best.period) <= kEps && (!global_best.valid || B < global_best.total_resources))) {
            Schedule cand;
            cand.period = p_B;
            cand.total_resources = B;
            cand.valid = true;

            int ci = N, cs = S_tot, ch = H_tot;
            while (ci > 0) {
                int id = idx(ci, cs, ch);
                int j = prev_j[id];
                int ds = used_ds[id];
                int dh = used_dh[id];
                Stage st;
                st.begin = j;
                st.end = ci - 1;
                st.resources = ds + dh;
                st.stateless = chain.is_stateless(st.begin, st.end);
                st.weight = stage_weight_slots(chain, st.begin, st.end, ds, dh, (ci == N && j == 0 && st.resources == 1) ? 1 : 2, p);
                cand.stages.push_back(st);
                ci = j;
                cs -= ds;
                ch -= dh;
            }
            std::reverse(cand.stages.begin(), cand.stages.end());
            cand.period = evaluate_schedule_ext(chain, cand, p);
            global_best = std::move(cand);
        }
    }

    return global_best;
}

namespace {

// Effective speedup of r_i replicas under HT slowdown alpha when physical cores are limited
// Heuristic local model used by Modified OTAC
double local_stage_weight_ext(
    const TaskChain& chain,
    int b,
    int e,
    int r_i,
    int remaining_phys_hint,
    bool multi_stage_hint,
    const ExtModelParams& p
) {
    if (r_i < 1 || b > e) return kInf;
    double sum = chain.interval_weight_sum(b, e);
    double ovh = (multi_stage_hint || r_i > 1)
        ? (p.stage_overhead_us + p.rep_overhead_us * static_cast<double>(r_i - 1))
        : 0.0;
    if (!chain.is_stateless(b, e)) {
        return sum + ovh;
    }
    int solo = std::min(r_i, std::max(0, remaining_phys_hint));
    int ht = r_i - solo;
    double eff_cap = static_cast<double>(solo) + static_cast<double>(ht) / p.ht_slowdown_alpha;
    if (eff_cap <= 0.0) return kInf;
    return (sum / eff_cap) + ovh;
}

struct ExtProbeRes {
    bool valid = false;
    double period = kInf;
    int total_resources = 0;
    std::vector<Stage> stages;
};

int tight_r_ext(
    const TaskChain& chain,
    int b,
    int e,
    double p_plus,
    int rem_phys,
    const ExtModelParams& p,
    int R_cap
) {
    for (int r = 1; r <= R_cap; ++r) {
        if (local_stage_weight_ext(chain, b, e, r, rem_phys, true, p) <= p_plus + kEps) {
            return r;
        }
    }
    return R_cap + 1;
}

ExtProbeRes otac_ext_probe(const TaskChain& chain, double p_plus, int R, const ExtModelParams& p) {
    const int N = chain.size();
    ExtProbeRes res;
    if (N == 0 || R < 1 || p_plus <= 0.0) return res;

    int e = 0;
    int used_threads = 0;
    while (e < N) {
        int b = e;
        e = b + 1;
        int rem_phys = std::max(0, p.physical_cores - used_threads);

        if (!chain[b].stateless &&
            local_stage_weight_ext(chain, b, b, 1, rem_phys, N > 1, p) > p_plus + kEps) {
            res.valid = false;
            res.period = p_plus;
            return res;
        }

        while (e < N && local_stage_weight_ext(chain, b, e, 1, rem_phys, true, p) <= p_plus + kEps) {
            ++e;
        }

        int r_i = 1;
        if (chain.is_stateless(b, e - 1)) {
            r_i = tight_r_ext(chain, b, e - 1, p_plus, rem_phys, p, R - used_threads);
        }

        if (e < N && chain.is_stateless(b, e - 1)) {
            int f = e;
            while (f < N && chain[f].stateless) {
                ++f;
            }
            r_i = tight_r_ext(chain, b, f - 1, p_plus, rem_phys, p, R);
            if (f >= N) {
                e = f;
            } else if (e != f) {
                if (local_stage_weight_ext(chain, f, f, 1, rem_phys, true, p) > p_plus + kEps) {
                    res.valid = false;
                    res.period = p_plus;
                    return res;
                }
                e = f;
                while (e > b && local_stage_weight_ext(chain, e - 1, f, 1, rem_phys, true, p) <= p_plus + kEps) {
                    --e;
                }
                if (e > b && r_i > 1 &&
                    local_stage_weight_ext(chain, b, e - 1, r_i - 1, rem_phys, true, p) <= p_plus + kEps) {
                    r_i = r_i - 1;
                    while (e < f && local_stage_weight_ext(chain, b, e, r_i, rem_phys, true, p) <= p_plus + kEps) {
                        ++e;
                    }
                } else {
                    e = f;
                    r_i = tight_r_ext(chain, b, e - 1, p_plus, rem_phys, p, R);
                }
            }
        }

        Stage st;
        st.begin = b;
        st.end = e - 1;
        st.stateless = chain.is_stateless(b, e - 1);
        st.resources = st.stateless ? r_i : 1;
        res.stages.push_back(st);
        used_threads += st.resources;
        res.total_resources = used_threads;
        if (res.total_resources > R) {
            res.valid = false;
            res.period = p_plus;
            return res;
        }
    }

    Schedule tmp;
    tmp.stages = res.stages;
    tmp.total_resources = res.total_resources;
    tmp.valid = true;
    res.period = evaluate_schedule_ext(chain, tmp, p);
    res.valid = (res.total_resources <= R && res.period <= p_plus + kEps);
    return res;
}

} // namespace

Schedule solve_otac_ext(const TaskChain& chain, int R, const ExtModelParams& p) {
    const int N = chain.size();
    if (N == 0 || R < 1) return Schedule{kInf, 0, {}, false};

    double max_single = chain.max_task_weight() + p.stage_overhead_us;
    double p_min = chain.total_weight() / static_cast<double>(R);
    double p_max = chain.total_weight() + p.stage_overhead_us * N;

    ExtProbeRes best = otac_ext_probe(chain, p_max, R, p);
    double stop_tol = std::max(1.0 / static_cast<double>(R), 1e-6);
    for (int iter = 0; iter < 120 && (p_max - p_min) >= stop_tol; ++iter) {
        double p_mid = 0.5 * (p_max + p_min);
        ExtProbeRes res = otac_ext_probe(chain, p_mid, R, p);
        if (res.valid) {
            best = std::move(res);
            if (p_max - best.period < 1e-12 * p_max) {
                p_max = p_mid;
            } else {
                p_max = std::min(p_max, p_mid);
            }
        } else {
            p_min = p_mid;
        }
    }
    (void)max_single;

    Schedule sched;
    sched.stages = std::move(best.stages);
    sched.total_resources = best.total_resources;
    sched.valid = best.valid;
    if (sched.valid) {
        for (auto& st : sched.stages) {
            st.weight = chain.stage_weight(st.begin, st.end, st.resources);
        }
        sched.period = evaluate_schedule_ext(chain, sched, p);
    }
    return sched;
}

} // namespace pdc

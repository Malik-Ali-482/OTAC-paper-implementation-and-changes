#pragma once

#include "pipeline.hpp"
#include "scheduler.hpp"

namespace pdc {

struct ExtModelParams {
    int physical_cores = 4;
    double ht_slowdown_alpha = 1.35; // Measured T_ht / T_solo
    double stage_overhead_us = 0.0;  // Measured delta per stage boundary
    double rep_overhead_us = 0.0;    // Measured fan-out/fan-in cost per extra replica
};

// Evaluates any schedule under the extended HT + overhead model (assuming physical-cores-first pinning)
double evaluate_schedule_ext(const TaskChain& chain, const Schedule& sched, const ExtModelParams& p);

// Exact DP under the extended HT + per-stage overhead model (oracle)
Schedule solve_dp_ext(const TaskChain& chain, int R, const ExtModelParams& p);

// Greedy Modified OTAC incorporating per-stage overhead + HT-aware effective capacity
Schedule solve_otac_ext(const TaskChain& chain, int R, const ExtModelParams& p);

} // namespace pdc

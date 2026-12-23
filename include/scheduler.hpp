#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace pdc {

struct Task {
    double weight = 0.0;   // Task latency in microseconds (or generic time units)
    bool stateless = false; // true = replicable (T_L), false = stateful (T_F)
    std::string name;
};

struct Stage {
    int begin = 0;         // Inclusive 0-based task index
    int end = 0;           // Inclusive 0-based task index
    int resources = 1;     // Number of cores/replicas assigned (r_i)
    bool stateless = false;
    double weight = 0.0;   // Effective stage weight w(s_i, r_i)

    int size() const { return end - begin + 1; }
};

struct Schedule {
    double period = std::numeric_limits<double>::infinity();
    int total_resources = 0; // R' <= R
    std::vector<Stage> stages;
    bool valid = false;
};

class TaskChain {
public:
    TaskChain() = default;
    explicit TaskChain(std::vector<Task> tasks) : tasks_(std::move(tasks)) {
        build_prefix();
    }

    int size() const { return static_cast<int>(tasks_.size()); }
    const Task& operator[](int idx) const { return tasks_[idx]; }
    const std::vector<Task>& tasks() const { return tasks_; }

    // Sum of task weights in [b, e] (0-based inclusive)
    double interval_weight_sum(int b, int e) const {
        return prefix_w_[e + 1] - prefix_w_[b];
    }

    // True iff all tasks in [b, e] are stateless
    bool is_stateless(int b, int e) const {
        return (prefix_stateful_[e + 1] - prefix_stateful_[b]) == 0;
    }

    // Eq. (1) from Orhan et al. (JPDC 2025): stage weight w([b, e], r)
    double stage_weight(int b, int e, int r) const {
        if (r < 1 || b > e) {
            return std::numeric_limits<double>::infinity();
        }
        double sum = interval_weight_sum(b, e);
        if (is_stateless(b, e)) {
            return sum / static_cast<double>(r);
        }
        return sum;
    }

    double total_weight() const { return prefix_w_.back(); }

    double max_task_weight() const {
        double m = 0.0;
        for (const auto& t : tasks_) {
            m = std::max(m, t.weight);
        }
        return m;
    }

    int stateless_count() const {
        return size() - prefix_stateful_.back();
    }

private:
    std::vector<Task> tasks_;
    std::vector<double> prefix_w_;
    std::vector<int> prefix_stateful_;

    void build_prefix() {
        int n = size();
        prefix_w_.assign(n + 1, 0.0);
        prefix_stateful_.assign(n + 1, 0);
        for (int i = 0; i < n; ++i) {
            prefix_w_[i + 1] = prefix_w_[i] + tasks_[i].weight;
            prefix_stateful_[i + 1] = prefix_stateful_[i] + (tasks_[i].stateless ? 0 : 1);
        }
    }
};

// Generator & exact paper benchmarks
TaskChain make_paper_toy_chain();
TaskChain make_dvbs2_chain();
TaskChain generate_random_chain(int n, double min_w, double max_w, double stateless_ratio, unsigned int seed);

// Core schedulers (Paper Algorithms 1, 2, 3 + Appendix A.3 + Section 5.1.2 baselines)
Schedule solve_dp(const TaskChain& chain, int R);
Schedule solve_dp_opt(const TaskChain& chain, int R);
Schedule solve_otac(const TaskChain& chain, int R);
Schedule solve_nicol(const TaskChain& chain, int R);
Schedule solve_rptm(const TaskChain& chain, int R);
Schedule solve_rbm(const TaskChain& chain, int R);

// Validation helper: verifies contiguity, stateful r_i==1, resource budget, and period
bool verify_schedule(const TaskChain& chain, const Schedule& sched, int R, std::string* err = nullptr);

} // namespace pdc

#include "scheduler.hpp"

#include <numeric>
#include <random>

namespace pdc {

TaskChain make_paper_toy_chain() {
    // Section 2.1 / Fig. 1 of Orhan et al. (JPDC 2025)
    return TaskChain({
        {1.0, false, "T1"},
        {3.0, false, "T2"},
        {4.0, true,  "T3"},
        {2.0, true,  "T4"},
        {2.0, false, "T5"},
    });
}

TaskChain make_dvbs2_chain() {
    // Fig. 2 of Orhan et al. (JPDC 2025): 19 tasks with rounded weights (us)
    // Tasks 1-10: stateful (solid); Tasks 11-18: stateless (dashed); Task 19: stateful (solid)
    return TaskChain({
        {521.0,   false, "1. Radio"},
        {668.4,   false, "2. Multiplier AGC"},
        {358.8,   false, "3. Sync. Freq. Coarse"},
        {1795.2,  false, "4. Filter Matched"},
        {4861.0,  false, "5. Sync. (Gardner)"},
        {507.5,   false, "6. Extract (Gardner)"},
        {343.4,   false, "7. Multiplier AGC"},
        {1621.1,  false, "8. Sync. Frame"},
        {137.7,   false, "9. Scrambler Symbol"},
        {201.3,   false, "10. Sync. Freq. L&R"},
        {2186.2,  true,  "11. Sync. Freq. P/F"},
        {321.2,   true,  "12. Framer PLH"},
        {208.4,   true,  "13. Noise Estimator"},
        {5252.0,  true,  "14. Modem PSK"},
        {193.0,   true,  "15. Interleaver"},
        {24727.1, true,  "16. Decoder LDPC"},
        {34183.9, true,  "17. Decoder BCH"},
        {2429.7,  true,  "18. Scrambler Binary"},
        {107.6,   false, "19. Sink Binary File"},
    });
}

TaskChain generate_random_chain(int n, double min_w, double max_w, double stateless_ratio, unsigned int seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> dist(min_w, max_w);

    int k_stateless = static_cast<int>(std::llround(stateless_ratio * n));
    k_stateless = std::max(0, std::min(n, k_stateless));

    std::vector<int> indices(n);
    std::iota(indices.begin(), indices.end(), 0);
    std::shuffle(indices.begin(), indices.end(), rng);

    std::vector<bool> flags(n, false);
    for (int i = 0; i < k_stateless; ++i) {
        flags[indices[i]] = true;
    }

    std::vector<Task> tasks;
    tasks.reserve(n);
    for (int i = 0; i < n; ++i) {
        tasks.push_back(Task{dist(rng), flags[i], "T" + std::to_string(i + 1)});
    }
    return TaskChain(std::move(tasks));
}

} // namespace pdc

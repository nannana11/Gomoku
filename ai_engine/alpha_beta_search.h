#pragma once

#include <gomoku_ai.h>

#include <chrono>
#include <cstddef>

namespace gomoku::alpha_beta {

using Board = std::array<int, BOARD_CELLS>;
using Priors = std::array<double, BOARD_CELLS>;
using Clock = std::chrono::steady_clock;

struct ThreatInfo {
    bool five = false;
    int live4 = 0;
    int sleep4 = 0;
    int live3 = 0;
    int sleep3 = 0;
    int live2 = 0;
};

ThreatInfo analyzeThreat(const Board& board, int row, int col, int color);

std::vector<int> orderCandidates(const Board& board, int color, const Priors* priors,
                                 int radius, std::size_t limit,
                                 Clock::time_point deadline = Clock::time_point::max(),
                                 const std::atomic_bool* cancel = nullptr);

struct SearchResult {
    int bestCell = -1;
    int completedDepth = 0;
    int nodes = 0;
    double score = 0.0;
    // The chosen cell comes first. Other cells use the root tactical and policy order.
    std::vector<int> orderedCells;
};

// Search even depths from 2 up to maxDepth. A legal fallback can be returned at depth 0.
SearchResult search(const Board& board, Player player, const Priors* rootPriors,
                    int maxDepth, Clock::time_point deadline, const std::atomic_bool* cancel = nullptr);

SearchTrend tacticalTrend(const SearchResult& result);

} // namespace gomoku::alpha_beta

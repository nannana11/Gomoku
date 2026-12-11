#include "alpha_beta_search.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace gomoku::alpha_beta {
namespace {

constexpr int DIRS[4][2] = {{0, 1}, {1, 0}, {1, 1}, {1, -1}};
constexpr double INF_SCORE = 1e9;
constexpr double tacticalScoreThreshold = 5e6;

inline bool in_bounds(int r, int c) {
    return r >= 0 && r < BOARD_SIZE && c >= 0 && c < BOARD_SIZE;
}

inline int idx(int r, int c) {
    return r * BOARD_SIZE + c;
}

bool check_win_at(const Board& board, int r, int c, int color) {
    for (const auto& d : DIRS) {
        int count = 1;
        for (int s = 1; s < 5; ++s) {
            int nr = r + d[0] * s, nc = c + d[1] * s;
            if (!in_bounds(nr, nc) || board[idx(nr, nc)] != color) break;
            ++count;
        }
        for (int s = 1; s < 5; ++s) {
            int nr = r - d[0] * s, nc = c - d[1] * s;
            if (!in_bounds(nr, nc) || board[idx(nr, nc)] != color) break;
            ++count;
        }
        if (count >= 5) return true;
    }
    return false;
}

// 分析在空位 (r, c) 落子 color 后形成的棋型
} // namespace

ThreatInfo analyzeThreat(const Board& board, int r, int c, int color) {
    ThreatInfo info;
    for (const auto& d : DIRS) {
        char line[9];
        for (int k = -4; k <= 4; ++k) {
            if (k == 0) {
                line[k + 4] = 'X';
            } else {
                int nr = r + d[0] * k, nc = c + d[1] * k;
                if (!in_bounds(nr, nc)) {
                    line[k + 4] = 'O';
                } else {
                    int v = board[idx(nr, nc)];
                    line[k + 4] = (v == color) ? 'X' : (v == 0 ? '.' : 'O');
                }
            }
        }
        const std::string_view s(line, sizeof(line));
        if (s.find("XXXXX") != std::string_view::npos) {
            info.five = true;
            continue;
        }
        if (s.find(".XXXX.") != std::string_view::npos) {
            info.live4 += 1;
            continue;
        }
        if (s.find("XXXX.") != std::string_view::npos || s.find(".XXXX") != std::string_view::npos ||
            s.find("XXX.X") != std::string_view::npos || s.find("X.XXX") != std::string_view::npos ||
            s.find("XX.XX") != std::string_view::npos) {
            info.sleep4 += 1;
            continue;
        }
        if (s.find("..XXX.") != std::string_view::npos || s.find(".XXX..") != std::string_view::npos ||
            s.find(".XX.X.") != std::string_view::npos || s.find(".X.XX.") != std::string_view::npos) {
            info.live3 += 1;
            continue;
        }
        if (s.find("XXX..") != std::string_view::npos || s.find("..XXX") != std::string_view::npos ||
            s.find(".XXX.O") != std::string_view::npos || s.find("O.XXX.") != std::string_view::npos ||
            s.find("XX.X.") != std::string_view::npos || s.find(".X.XX") != std::string_view::npos) {
            info.sleep3 += 1;
            continue;
        }
        if (s.find("..XX..") != std::string_view::npos || s.find(".X.X.") != std::string_view::npos) {
            info.live2 += 1;
        }
    }
    return info;
}

namespace {

struct SearchContext {
    int rootColor;
    Clock::time_point deadline;
    const std::atomic_bool* cancel;
    int nodes = 0;
    bool stopped = false;

    bool shouldStop() {
        if ((cancel && cancel->load(std::memory_order_relaxed)) ||
            (deadline != Clock::time_point::max() && Clock::now() >= deadline)) stopped = true;
        return stopped;
    }
};

std::vector<int> get_candidate_moves(const Board& board, int dist, SearchContext& context) {
    std::array<bool, BOARD_CELLS> mask{};
    bool has_stone = false;
    for (int r = 0; r < BOARD_SIZE; ++r) {
        if (context.shouldStop()) return {};
        for (int c = 0; c < BOARD_SIZE; ++c) {
            if (board[idx(r, c)] != 0) {
                has_stone = true;
                int r0 = std::max(0, r - dist), r1 = std::min(BOARD_SIZE - 1, r + dist);
                int c0 = std::max(0, c - dist), c1 = std::min(BOARD_SIZE - 1, c + dist);
                for (int nr = r0; nr <= r1; ++nr) {
                    for (int nc = c0; nc <= c1; ++nc) {
                        if (board[idx(nr, nc)] == 0) mask[idx(nr, nc)] = true;
                    }
                }
            }
        }
    }
    if (!has_stone) return {idx(7, 7)};
    std::vector<int> cands;
    cands.reserve(64);
    for (int i = 0; i < BOARD_CELLS; ++i) {
        if (mask[i]) cands.push_back(i);
    }
    return cands;
}

double score_move_tactical(const Board& board, int r, int c, int color) {
    ThreatInfo t = analyzeThreat(board, r, c, color);
    if (t.five) return 1000000.0;
    double s = 0.0;
    s += t.live4 * 80000.0;
    s += t.sleep4 * 8000.0;
    s += t.live3 * 6500.0;
    s += t.sleep3 * 600.0;
    s += t.live2 * 350.0;
    if (t.live3 >= 2) s += 35000.0;
    if (t.sleep4 >= 1 && t.live3 >= 1) s += 60000.0;
    if (t.sleep4 >= 2) s += 60000.0;
    double dist_center = std::abs(r - 7) + std::abs(c - 7);
    s += std::max(0.0, 14.0 - dist_center) * 5.0;
    return s;
}

// 静态全盘评估（从 root_me 视角）：基于双方在所有候选空位及连子上的攻防潜力
double evaluate_board(const Board& board, const std::vector<int>& candidates,
                      int next_player, SearchContext& context) {
    const int root_me = context.rootColor;
    int opp = (root_me == 1) ? 2 : 1;
    double my_best = 0.0, my_sum = 0.0;
    double opp_best = 0.0, opp_sum = 0.0;

    for (int cell : candidates) {
        if (context.shouldStop()) return 0.0;
        int r = cell / BOARD_SIZE, c = cell % BOARD_SIZE;
        double ms = score_move_tactical(board, r, c, root_me);
        double os = score_move_tactical(board, r, c, opp);
        my_best = std::max(my_best, ms);
        opp_best = std::max(opp_best, os);
        my_sum += ms * 0.15;
        opp_sum += os * 0.15;
    }
    // 先手行棋权加成
    double my_turn_bonus = (next_player == root_me) ? 1.15 : 0.90;
    double opp_turn_bonus = (next_player == opp) ? 1.20 : 0.90;
    return (my_best * my_turn_bonus + my_sum) - (opp_best * opp_turn_bonus + opp_sum);
}

double rootPrior(const Priors* priors, int cell) {
    const double prior = priors ? (*priors)[cell] : 0.0;
    return std::isfinite(prior) ? std::clamp(prior, 0.0, 1.0) : 0.0;
}

std::vector<int> order_candidates(const Board& board, const std::vector<int>& candidates,
                                  int player, const Priors* priors, std::size_t limit,
                                  SearchContext& context) {
    int opp = (player == 1) ? 2 : 1;
    struct Item { double sc; int mv; };
    std::vector<Item> items;
    items.reserve(candidates.size());
    for (int mv : candidates) {
        if (context.shouldStop()) return {};
        int r = mv / BOARD_SIZE, c = mv % BOARD_SIZE;
        double ms = score_move_tactical(board, r, c, player);
        double os = score_move_tactical(board, r, c, opp);
        items.push_back({ms * 1.1 + os + rootPrior(priors, mv) * 400.0, mv});
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const Item& a, const Item& b) { return a.sc > b.sc; });
    if (context.shouldStop()) return {};
    if (items.size() > limit) items.resize(limit);
    std::vector<int> out;
    out.reserve(items.size());
    for (const auto& it : items) out.push_back(it.mv);
    return out;
}

std::size_t branchWidth(int depth) {
    if (depth >= 4) return 10;
    return depth >= 2 ? 9 : 8;
}

int legalFallback(const Board& board, const Priors* priors) {
    constexpr int center = BOARD_SIZE / 2;
    int best = -1;
    double bestPrior = -1.0;
    int bestDistance = BOARD_SIZE * 2;
    for (int cell = 0; cell < BOARD_CELLS; ++cell) {
        if (board[cell] != 0) continue;
        const double prior = rootPrior(priors, cell);
        const int distance = std::abs(cell / BOARD_SIZE - center)
                           + std::abs(cell % BOARD_SIZE - center);
        if (prior > bestPrior || (prior == bestPrior && distance < bestDistance)) {
            best = cell;
            bestPrior = prior;
            bestDistance = distance;
        }
    }
    return best;
}

double alphaBeta(Board& board, int depth, double alpha, double beta, int player,
                 SearchContext& context, int& bestMove,
                 const std::vector<int>* rootOrder = nullptr) {
    if (context.shouldStop()) return 0.0;
    ++context.nodes;

    const auto nearby = rootOrder ? std::vector<int>{} : get_candidate_moves(board, 2, context);
    const auto ordered = rootOrder || depth == 0 ? std::vector<int>{}
        : order_candidates(board, nearby, player, nullptr, branchWidth(depth), context);
    const auto& candidates = rootOrder ? *rootOrder : depth == 0 ? nearby : ordered;
    if (candidates.empty() || context.shouldStop()) return 0.0;

    const bool maximizing = player == context.rootColor;
    const int opponent = player == 1 ? 2 : 1;
    const std::size_t count = depth == 0 ? candidates.size()
        : std::min(candidates.size(), branchWidth(depth));
    for (std::size_t i = 0; i < count; ++i) {
        if (context.shouldStop()) return 0.0;
        const int cell = candidates[i];
        if (check_win_at(board, cell / BOARD_SIZE, cell % BOARD_SIZE, player)) {
            bestMove = cell;
            const double score = 1e7 + depth * 1000.0;
            return maximizing ? score : -score;
        }
    }
    if (depth == 0) return evaluate_board(board, nearby, player, context);

    double bestScore = maximizing ? -INF_SCORE : INF_SCORE;
    for (std::size_t i = 0; i < count; ++i) {
        const int cell = candidates[i];
        board[cell] = player;
        int childMove = -1;
        const double score = alphaBeta(board, depth - 1, alpha, beta, opponent, context, childMove);
        board[cell] = 0;
        if (context.stopped) return 0.0;

        if (maximizing ? score > bestScore : score < bestScore) {
            bestMove = cell;
            bestScore = score;
        }
        if (maximizing) alpha = std::max(alpha, bestScore);
        else beta = std::min(beta, bestScore);
        if (alpha >= beta) break;
    }
    return bestScore;
}

} // namespace

std::vector<int> orderCandidates(const Board& board, int color, const Priors* priors,
                                 int radius, std::size_t limit, Clock::time_point deadline,
                                 const std::atomic_bool* cancel) {
    SearchContext context{color, deadline, cancel};
    const auto candidates = get_candidate_moves(board, std::clamp(radius, 1, BOARD_SIZE - 1), context);
    return order_candidates(board, candidates, color, priors, limit, context);
}

SearchResult search(const Board& board, Player player, const Priors* rootPriors,
                    int maxDepth, Clock::time_point deadline, const std::atomic_bool* cancel) {
    SearchResult result;
    if (player != Player::BLACK && player != Player::WHITE) return result;

    result.bestCell = legalFallback(board, rootPriors);
    if (result.bestCell < 0) return result;

    result.orderedCells.push_back(result.bestCell);
    SearchContext context{static_cast<int>(player), deadline, cancel};
    if (maxDepth < 2 || context.shouldStop()) return result;

    const auto candidates = get_candidate_moves(board, 2, context);
    const auto rootOrder = order_candidates(board, candidates, context.rootColor, rootPriors,
                                            branchWidth(maxDepth), context);
    if (rootOrder.empty() || context.shouldStop()) return result;
    result.bestCell = rootOrder.front();
    result.orderedCells = rootOrder;

    Board position = board;
    for (int depth = 2; depth <= std::min(maxDepth, 6); depth += 2) {
        int bestMove = result.bestCell;
        const double score = alphaBeta(position, depth, -INF_SCORE, INF_SCORE, context.rootColor,
                                       context, bestMove, &rootOrder);
        if (context.shouldStop()) break;
        result.bestCell = bestMove;
        result.score = score;
        result.completedDepth = depth;
        if (std::abs(score) > tacticalScoreThreshold) break;
    }

    result.nodes = context.nodes;
    const auto best = std::find(result.orderedCells.begin(), result.orderedCells.end(), result.bestCell);
    std::rotate(result.orderedCells.begin(), best, best + 1);
    return result;
}

SearchTrend tacticalTrend(const SearchResult& result) {
    if (result.completedDepth == 0) return SearchTrend::None;
    if (result.score > tacticalScoreThreshold) return SearchTrend::Advantage;
    if (result.score < -tacticalScoreThreshold) return SearchTrend::Disadvantage;
    return SearchTrend::None;
}

} // namespace gomoku::alpha_beta

#include "gomoku_ai.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <random>

namespace gomoku {

namespace {

constexpr int DIRS[4][2] = {{0, 1}, {1, 0}, {1, 1}, {1, -1}};

inline bool in_bounds(int r, int c) {
    return r >= 0 && r < BOARD_SIZE && c >= 0 && c < BOARD_SIZE;
}

inline int idx(int r, int c) {
    return r * BOARD_SIZE + c;
}

// 检查在 (r, c) 放置 color 后是否形成 >= 5 连
bool check_win_at(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
    for (const auto& d : DIRS) {
        int count = 1;
        for (int s = 1; s < 5; ++s) {
            int nr = r + d[0] * s;
            int nc = c + d[1] * s;
            if (!in_bounds(nr, nc) || board[idx(nr, nc)] != color) break;
            ++count;
        }
        for (int s = 1; s < 5; ++s) {
            int nr = r - d[0] * s;
            int nc = c - d[1] * s;
            if (!in_bounds(nr, nc) || board[idx(nr, nc)] != color) break;
            ++count;
        }
        if (count >= 5) return true;
    }
    return false;
}

// 评估在 (r, c) 落子对 color 的局部棋型分值
double evaluate_point(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
    double score = 0.0;
    for (const auto& d : DIRS) {
        int count = 1;
        int open_ends = 0;

        for (int s = 1; s < 5; ++s) {
            int nr = r + d[0] * s;
            int nc = c + d[1] * s;
            if (!in_bounds(nr, nc)) break;
            int v = board[idx(nr, nc)];
            if (v == color) {
                ++count;
            } else {
                if (v == 0) ++open_ends;
                break;
            }
        }
        for (int s = 1; s < 5; ++s) {
            int nr = r - d[0] * s;
            int nc = c - d[1] * s;
            if (!in_bounds(nr, nc)) break;
            int v = board[idx(nr, nc)];
            if (v == color) {
                ++count;
            } else {
                if (v == 0) ++open_ends;
                break;
            }
        }

        if (count >= 5) score += 100000.0;
        else if (count == 4 && open_ends == 2) score += 15000.0;
        else if (count == 4 && open_ends == 1) score += 2500.0;
        else if (count == 3 && open_ends == 2) score += 1800.0;
        else if (count == 3 && open_ends == 1) score += 250.0;
        else if (count == 2 && open_ends == 2) score += 120.0;
        else if (count == 2 && open_ends == 1) score += 20.0;
        else if (count == 1 && open_ends == 2) score += 5.0;
    }
    // 轻微中心偏好
    double dist_center = std::abs(r - 7) + std::abs(c - 7);
    score += std::max(0.0, 14.0 - dist_center) * 0.5;
    return score;
}

} // namespace

struct GomokuAI::Impl {
    std::string model_path;
    std::string last_error;
    bool initialized = false;
};

GomokuAI::~GomokuAI() {
    delete impl_;
    impl_ = nullptr;
}

bool GomokuAI::init(const std::string& model_path) {
    if (!impl_) {
        impl_ = new Impl();
    }
    impl_->model_path = model_path;
    impl_->last_error.clear();
    impl_->initialized = true; // Day-1 基线不依赖外部权重文件
    return true;
}

std::string GomokuAI::last_error() const {
    return impl_ ? impl_->last_error : "";
}

AIResponse GomokuAI::think(const AIRequest& req) const {
    auto t0 = std::chrono::steady_clock::now();
    AIResponse resp;

    int me = static_cast<int>(req.current_player);
    if (me != 1 && me != 2) {
        resp.ok = false;
        resp.error_msg = "Invalid current_player: must be BLACK (1) or WHITE (2).";
        return resp;
    }
    int opp = (me == 1) ? 2 : 1;

    std::vector<int> empty_cells;
    empty_cells.reserve(BOARD_CELLS);
    int stone_count = 0;

    for (int i = 0; i < BOARD_CELLS; ++i) {
        int v = req.board[i];
        if (v == 0) {
            empty_cells.push_back(i);
        } else if (v == 1 || v == 2) {
            ++stone_count;
        } else {
            resp.ok = false;
            resp.error_msg = "Invalid board cell value: must be 0, 1, or 2.";
            return resp;
        }
    }

    if (empty_cells.empty()) {
        resp.ok = false;
        resp.error_msg = "Board is full; no legal moves available.";
        return resp;
    }

    // 1. 战术兜底：己方一步成五 > 对方一步成五必堵
    for (int cell : empty_cells) {
        int r = cell / BOARD_SIZE;
        int c = cell % BOARD_SIZE;
        if (check_win_at(req.board, r, c, me)) {
            resp.ok = true;
            resp.best_move = {r, c};
            resp.win_rate = 0.99;
            if (req.top_k > 0) {
                resp.top_moves.push_back({r, c, 1.0});
            }
            resp.search_nodes = static_cast<int>(empty_cells.size());
            resp.elapsed_ms = static_cast<int>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0).count());
            return resp;
        }
    }

    if (req.difficulty != Difficulty::EASY) {
        for (int cell : empty_cells) {
            int r = cell / BOARD_SIZE;
            int c = cell % BOARD_SIZE;
            if (check_win_at(req.board, r, c, opp)) {
                resp.ok = true;
                resp.best_move = {r, c};
                resp.win_rate = 0.45;
                if (req.top_k > 0) {
                    resp.top_moves.push_back({r, c, 1.0});
                }
                resp.search_nodes = static_cast<int>(empty_cells.size());
                resp.elapsed_ms = static_cast<int>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0).count());
                return resp;
            }
        }
    }

    // 2. 启发式打分（Day-1 基线；后续替换为 ONNX + MCTS）
    struct ScoredCell {
        int r;
        int c;
        double score;
    };
    std::vector<ScoredCell> scored;
    scored.reserve(empty_cells.size());

    double atk_weight = (req.difficulty == Difficulty::EASY) ? 0.8 : 1.1;
    double def_weight = (req.difficulty == Difficulty::EASY) ? 0.6 : 1.0;

    for (int cell : empty_cells) {
        int r = cell / BOARD_SIZE;
        int c = cell % BOARD_SIZE;
        double atk = evaluate_point(req.board, r, c, me);
        double def = evaluate_point(req.board, r, c, opp);
        scored.push_back({r, c, atk * atk_weight + def * def_weight});
    }

    std::sort(scored.begin(), scored.end(), [](const ScoredCell& a, const ScoredCell& b) {
        return a.score > b.score;
    });

    // 3. 归一化概率用于 top_moves 与前 4 手安全采样
    double max_s = scored[0].score;
    double temp = (stone_count < 4) ? 15.0 : (req.difficulty == Difficulty::EASY ? 40.0 : 1.0);
    std::vector<double> probs(scored.size(), 0.0);
    double sum_exp = 0.0;
    for (size_t i = 0; i < scored.size(); ++i) {
        double e = std::exp((scored[i].score - max_s) / std::max(1.0, temp));
        probs[i] = e;
        sum_exp += e;
    }
    for (double& p : probs) {
        p /= sum_exp;
    }

    // 前 4 手或 EASY 难度做带护栏的随机采样，第 5 手起 HARD/MEDIUM 贪心最优
    size_t chosen_idx = 0;
    if (stone_count < 4 || req.difficulty == Difficulty::EASY) {
        size_t pool_limit = std::min<size_t>(scored.size(), stone_count < 4 ? 5 : 4);
        std::vector<double> pool_probs(probs.begin(), probs.begin() + pool_limit);
        std::mt19937 rng(static_cast<unsigned int>(
            std::chrono::steady_clock::now().time_since_epoch().count()));
        std::discrete_distribution<size_t> dist(pool_probs.begin(), pool_probs.end());
        chosen_idx = dist(rng);
    }

    resp.ok = true;
    resp.best_move = {scored[chosen_idx].r, scored[chosen_idx].c};
    resp.win_rate = std::clamp(0.5 + std::tanh(max_s / 5000.0) * 0.4, 0.05, 0.95);

    int k = std::min<int>(req.top_k, static_cast<int>(scored.size()));
    for (int i = 0; i < k; ++i) {
        resp.top_moves.push_back({scored[i].r, scored[i].c, probs[i]});
    }

    resp.search_nodes = static_cast<int>(empty_cells.size());
    resp.elapsed_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
    return resp;
}

} // namespace gomoku

#include "gomoku_ai.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <numeric>
#include <random>
#include <string>

#ifdef USE_ONNXRUNTIME
#include <onnxruntime_cxx_api.h>
#endif

namespace gomoku {

namespace {

constexpr int DIRS[4][2] = {{0, 1}, {1, 0}, {1, 1}, {1, -1}};
constexpr double INF_SCORE = 1e9;

inline bool in_bounds(int r, int c) {
    return r >= 0 && r < BOARD_SIZE && c >= 0 && c < BOARD_SIZE;
}

inline int idx(int r, int c) {
    return r * BOARD_SIZE + c;
}

bool check_win_at(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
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

struct ThreatInfo {
    bool five = false;
    int live4 = 0;
    int sleep4 = 0;
    int live3 = 0;
    int sleep3 = 0;
    int live2 = 0;
};

// 分析在空位 (r, c) 落子 color 后形成的棋型
ThreatInfo analyze_threat(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
    ThreatInfo info;
    for (const auto& d : DIRS) {
        char line[10];
        line[9] = '\0';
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
        std::string s(line);
        if (s.find("XXXXX") != std::string::npos) {
            info.five = true;
            continue;
        }
        if (s.find(".XXXX.") != std::string::npos) {
            info.live4 += 1;
            continue;
        }
        if (s.find("XXXX.") != std::string::npos || s.find(".XXXX") != std::string::npos ||
            s.find("XXX.X") != std::string::npos || s.find("X.XXX") != std::string::npos ||
            s.find("XX.XX") != std::string::npos) {
            info.sleep4 += 1;
            continue;
        }
        if (s.find("..XXX.") != std::string::npos || s.find(".XXX..") != std::string::npos ||
            s.find(".XX.X.") != std::string::npos || s.find(".X.XX.") != std::string::npos) {
            info.live3 += 1;
            continue;
        }
        if (s.find("XXX..") != std::string::npos || s.find("..XXX") != std::string::npos ||
            s.find(".XXX.O") != std::string::npos || s.find("O.XXX.") != std::string::npos ||
            s.find("XX.X.") != std::string::npos || s.find(".X.XX") != std::string::npos) {
            info.sleep3 += 1;
            continue;
        }
        if (s.find("..XX..") != std::string::npos || s.find(".X.X.") != std::string::npos) {
            info.live2 += 1;
        }
    }
    return info;
}

std::vector<int> get_candidate_moves(const std::array<int, BOARD_CELLS>& board, int dist = 2) {
    std::array<bool, BOARD_CELLS> mask{};
    bool has_stone = false;
    for (int r = 0; r < BOARD_SIZE; ++r) {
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

double score_move_tactical(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
    ThreatInfo t = analyze_threat(board, r, c, color);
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
double evaluate_board(const std::array<int, BOARD_CELLS>& board, int root_me, int next_player) {
    int opp = (root_me == 1) ? 2 : 1;
    auto cands = get_candidate_moves(board, 2);
    double my_best = 0.0, my_sum = 0.0;
    double opp_best = 0.0, opp_sum = 0.0;

    for (int cell : cands) {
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

std::vector<int> order_candidates(
    const std::array<int, BOARD_CELLS>& board, int player,
    const std::array<double, BOARD_CELLS>* net_probs, int dist, size_t limit) {
    int opp = (player == 1) ? 2 : 1;
    auto cands = get_candidate_moves(board, dist);
    struct Item { double sc; int mv; };
    std::vector<Item> items;
    items.reserve(cands.size());
    for (int mv : cands) {
        int r = mv / BOARD_SIZE, c = mv % BOARD_SIZE;
        double ms = score_move_tactical(board, r, c, player);
        double os = score_move_tactical(board, r, c, opp);
        double np = net_probs ? ((*net_probs)[mv] * 400.0) : 0.0;
        items.push_back({ms * 1.1 + os * 1.0 + np, mv});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.sc > b.sc; });
    if (items.size() > limit) items.resize(limit);
    std::vector<int> out;
    out.reserve(items.size());
    for (const auto& it : items) out.push_back(it.mv);
    return out;
}

struct SearchContext {
    int root_me = 1;
    const std::array<double, BOARD_CELLS>* net_probs = nullptr;
    std::chrono::steady_clock::time_point deadline;
    bool timed_out = false;
    int nodes = 0;
};

double alphabeta(std::array<int, BOARD_CELLS>& board, int depth, double alpha, double beta,
                 int player, SearchContext& ctx, int& best_move_out) {
    ++ctx.nodes;
    if ((ctx.nodes & 63) == 0 && std::chrono::steady_clock::now() >= ctx.deadline) {
        ctx.timed_out = true;
        return 0.0;
    }

    size_t width = (depth >= 4) ? 10 : (depth >= 2 ? 9 : 8);
    auto cands = order_candidates(board, player, (depth >= 3) ? ctx.net_probs : nullptr, 2, width);
    if (cands.empty()) return 0.0;

    int opp = (player == 1) ? 2 : 1;

    // 立即成五剪枝
    for (int mv : cands) {
        int r = mv / BOARD_SIZE, c = mv % BOARD_SIZE;
        if (check_win_at(board, r, c, player)) {
            best_move_out = mv;
            return (player == ctx.root_me) ? (1e7 + depth * 1000.0) : -(1e7 + depth * 1000.0);
        }
    }

    if (depth <= 0) {
        best_move_out = cands[0];
        return evaluate_board(board, ctx.root_me, player);
    }

    best_move_out = cands[0];
    if (player == ctx.root_me) {
        double val = -INF_SCORE;
        for (int mv : cands) {
            board[mv] = player;
            int dummy = -1;
            double child_v = alphabeta(board, depth - 1, alpha, beta, opp, ctx, dummy);
            board[mv] = 0;
            if (ctx.timed_out) return val;
            if (child_v > val) {
                val = child_v;
                best_move_out = mv;
            }
            alpha = std::max(alpha, val);
            if (alpha >= beta) break;
        }
        return val;
    } else {
        double val = INF_SCORE;
        for (int mv : cands) {
            board[mv] = player;
            int dummy = -1;
            double child_v = alphabeta(board, depth - 1, alpha, beta, opp, ctx, dummy);
            board[mv] = 0;
            if (ctx.timed_out) return val;
            if (child_v < val) {
                val = child_v;
                best_move_out = mv;
            }
            beta = std::min(beta, val);
            if (alpha >= beta) break;
        }
        return val;
    }
}

} // namespace

struct GomokuAI::Impl {
    std::string model_path;
    std::string last_error;
    bool initialized = false;
#ifdef USE_ONNXRUNTIME
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "GomokuAI"};
    std::unique_ptr<Ort::Session> session;
    Ort::MemoryInfo mem_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    std::pair<std::array<double, BOARD_CELLS>, double> eval_net(
        const std::array<int, BOARD_CELLS>& board, int me) const {
        int opp = (me == 1) ? 2 : 1;
        std::array<float, 3 * BOARD_CELLS> input_tensor{};
        for (int i = 0; i < BOARD_CELLS; ++i) {
            int v = board[i];
            if (v == me) input_tensor[i] = 1.0f;
            else if (v == opp) input_tensor[BOARD_CELLS + i] = 1.0f;
            else input_tensor[2 * BOARD_CELLS + i] = 1.0f;
        }
        std::array<int64_t, 4> input_shape{1, 3, BOARD_SIZE, BOARD_SIZE};
        Ort::Value in_val = Ort::Value::CreateTensor<float>(
            mem_info, input_tensor.data(), input_tensor.size(), input_shape.data(), input_shape.size());

        const char* in_names[] = {"input"};
        const char* out_names[] = {"policy_logits", "value"};
        auto outputs = session->Run(Ort::RunOptions{nullptr}, in_names, &in_val, 1, out_names, 2);

        const float* logits = outputs[0].GetTensorData<float>();
        float val = outputs[1].GetTensorData<float>()[0];

        std::array<double, BOARD_CELLS> probs{};
        float max_l = logits[0];
        for (int i = 1; i < BOARD_CELLS; ++i) max_l = std::max(max_l, logits[i]);
        double sum_e = 0.0;
        for (int i = 0; i < BOARD_CELLS; ++i) {
            probs[i] = std::exp(static_cast<double>(logits[i] - max_l));
            sum_e += probs[i];
        }
        for (int i = 0; i < BOARD_CELLS; ++i) probs[i] /= sum_e;
        return {probs, static_cast<double>(val)};
    }
#endif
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
#ifdef USE_ONNXRUNTIME
    try {
        Ort::SessionOptions opts;
        opts.SetIntraOpNumThreads(1);
        opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
#ifdef _WIN32
        std::wstring wpath(model_path.begin(), model_path.end());
        impl_->session = std::make_unique<Ort::Session>(impl_->env, wpath.c_str(), opts);
#else
        impl_->session = std::make_unique<Ort::Session>(impl_->env, model_path.c_str(), opts);
#endif
        impl_->initialized = true;
        return true;
    } catch (const std::exception& e) {
        impl_->last_error = e.what();
        impl_->initialized = false;
        return false;
    }
#else
    impl_->initialized = true;
    return true;
#endif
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
        if (v == 0) empty_cells.push_back(i);
        else if (v == 1 || v == 2) ++stone_count;
        else {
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

    // 0. 第一手黑棋固定天元 (7, 7)
    if (stone_count == 0) {
        resp.ok = true;
        resp.best_move = {7, 7};
        resp.win_rate = 0.52;
        if (req.top_k > 0) resp.top_moves.push_back({7, 7, 1.0});
        resp.search_nodes = 1;
        resp.elapsed_ms = 0;
        return resp;
    }

    auto return_tactical = [&](int r, int c, double wr, int nodes) {
        resp.ok = true;
        resp.best_move = {r, c};
        resp.win_rate = wr;
        if (req.top_k > 0) resp.top_moves.push_back({r, c, 1.0});
        resp.search_nodes = nodes;
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    };

    // 1. 即时战术兜底：成五 > 堵五 > 活四/双四/四三必胜 > 堵活四/双四/四三/双活三
    int opp_five = -1, my_force = -1, opp_kill = -1, opp_d3 = -1;
    for (int cell : empty_cells) {
        int r = cell / BOARD_SIZE, c = cell % BOARD_SIZE;
        ThreatInfo mt = analyze_threat(req.board, r, c, me);
        if (mt.five) return return_tactical(r, c, 0.99, static_cast<int>(empty_cells.size()));
        if (my_force == -1 && (mt.live4 > 0 || mt.sleep4 >= 2 || (mt.sleep4 >= 1 && mt.live3 >= 1))) {
            my_force = cell;
        }
        ThreatInfo ot = analyze_threat(req.board, r, c, opp);
        if (opp_five == -1 && ot.five) opp_five = cell;
        if (opp_kill == -1 && (ot.live4 > 0 || ot.sleep4 >= 2 || (ot.sleep4 >= 1 && ot.live3 >= 1))) {
            opp_kill = cell;
        }
        if (opp_d3 == -1 && ot.live3 >= 2) opp_d3 = cell;
    }

    if (req.difficulty != Difficulty::EASY) {
        if (opp_five != -1) return return_tactical(opp_five / BOARD_SIZE, opp_five % BOARD_SIZE, 0.45, static_cast<int>(empty_cells.size()));
        if (my_force != -1) return return_tactical(my_force / BOARD_SIZE, my_force % BOARD_SIZE, 0.95, static_cast<int>(empty_cells.size()));
        if (opp_kill != -1) return return_tactical(opp_kill / BOARD_SIZE, opp_kill % BOARD_SIZE, 0.40, static_cast<int>(empty_cells.size()));
        if (opp_d3 != -1) return return_tactical(opp_d3 / BOARD_SIZE, opp_d3 % BOARD_SIZE, 0.42, static_cast<int>(empty_cells.size()));
    }

    // 获取神经网络先验（若启用 ONNX Runtime）
    std::array<double, BOARD_CELLS> net_probs{};
    bool has_net = false;
#ifdef USE_ONNXRUNTIME
    if (impl_ && impl_->initialized && impl_->session) {
        auto [p, v] = impl_->eval_net(req.board, me);
        net_probs = p;
        has_net = true;
    }
#endif

    // EASY 难度：仅紧邻候选 + 高温度采样（不深搜）
    if (req.difficulty == Difficulty::EASY) {
        auto cands = order_candidates(req.board, me, has_net ? &net_probs : nullptr,
                                      (stone_count < 4) ? 1 : 2, 4);
        std::vector<double> w(cands.size());
        for (size_t i = 0; i < cands.size(); ++i) w[i] = std::pow(0.55, static_cast<double>(i));
        std::mt19937 rng(static_cast<unsigned int>(
            std::chrono::steady_clock::now().time_since_epoch().count()));
        std::discrete_distribution<size_t> dist(w.begin(), w.end());
        int mv = cands[dist(rng)];

        resp.ok = true;
        resp.best_move = {mv / BOARD_SIZE, mv % BOARD_SIZE};
        resp.win_rate = 0.50;
        double sw = std::accumulate(w.begin(), w.end(), 0.0);
        int k = std::min<int>(req.top_k, static_cast<int>(cands.size()));
        for (int i = 0; i < k; ++i) {
            resp.top_moves.push_back({cands[i] / BOARD_SIZE, cands[i] % BOARD_SIZE, w[i] / sw});
        }
        resp.search_nodes = static_cast<int>(cands.size());
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    }

    // 前 4 手：在紧邻 1 格的高分中心着法中安全采样，防止散到边角
    if (stone_count < 4) {
        auto cands = order_candidates(req.board, me, has_net ? &net_probs : nullptr, 1, 3);
        std::vector<double> w(cands.size());
        for (size_t i = 0; i < cands.size(); ++i) w[i] = std::pow(0.5, static_cast<double>(i));
        std::mt19937 rng(static_cast<unsigned int>(
            std::chrono::steady_clock::now().time_since_epoch().count()));
        std::discrete_distribution<size_t> dist(w.begin(), w.end());
        int mv = cands[dist(rng)];

        resp.ok = true;
        resp.best_move = {mv / BOARD_SIZE, mv % BOARD_SIZE};
        resp.win_rate = 0.52;
        double sw = std::accumulate(w.begin(), w.end(), 0.0);
        int k = std::min<int>(req.top_k, static_cast<int>(cands.size()));
        for (int i = 0; i < k; ++i) {
            resp.top_moves.push_back({cands[i] / BOARD_SIZE, cands[i] % BOARD_SIZE, w[i] / sw});
        }
        resp.search_nodes = static_cast<int>(cands.size());
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    }

    // MEDIUM (depth 2) / HARD (迭代加深 depth 2 -> 4 -> 6)
    int max_depth = (req.difficulty == Difficulty::HARD) ? 6 : 2;
    int budget = std::max(50, req.time_budget_ms - 25);

    SearchContext ctx;
    ctx.root_me = me;
    ctx.net_probs = has_net ? &net_probs : nullptr;
    ctx.deadline = t0 + std::chrono::milliseconds(budget);

    auto work_board = req.board;
    int best_mv = order_candidates(req.board, me, ctx.net_probs, 2, 1)[0];
    double best_val = 0.0;

    for (int d = 2; d <= max_depth; d += 2) {
        int cand_mv = best_mv;
        double v = alphabeta(work_board, d, -INF_SCORE, INF_SCORE, me, ctx, cand_mv);
        if (ctx.timed_out) break;
        best_mv = cand_mv;
        best_val = v;
        if (std::abs(v) > 5e6) break; // 已找到必胜/必败定式
    }

    auto top_cands = order_candidates(req.board, me, ctx.net_probs, 2, std::max(3, req.top_k));
    resp.ok = true;
    resp.best_move = {best_mv / BOARD_SIZE, best_mv % BOARD_SIZE};
    resp.win_rate = std::clamp(0.5 + std::tanh(best_val / 15000.0) * 0.48, 0.02, 0.98);

    if (req.top_k > 0) {
        resp.top_moves.push_back({best_mv / BOARD_SIZE, best_mv % BOARD_SIZE, 0.65});
        double rem = 0.35;
        int added = 1;
        for (int cmv : top_cands) {
            if (cmv == best_mv) continue;
            if (added >= req.top_k) break;
            resp.top_moves.push_back({cmv / BOARD_SIZE, cmv % BOARD_SIZE, rem / std::max(1, req.top_k - 1)});
            ++added;
        }
    }

    resp.search_nodes = ctx.nodes;
    resp.elapsed_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
    return resp;
}

} // namespace gomoku

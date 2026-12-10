#include "gomoku_ai.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <unordered_map>

#ifdef USE_ONNXRUNTIME
#include <onnxruntime_cxx_api.h>
#endif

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

struct ThreatInfo {
    bool five = false;
    int live4 = 0;
    int sleep4 = 0;
    int live3 = 0;
};

// 分析在空位 (r, c) 落子 color 后形成的棋型威胁（活四、冲四、活三、双三/四三）
ThreatInfo analyze_threat(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
    ThreatInfo info;
    for (const auto& d : DIRS) {
        char line[10];
        line[9] = '\0';
        for (int k = -4; k <= 4; ++k) {
            if (k == 0) {
                line[k + 4] = 'X';
            } else {
                int nr = r + d[0] * k;
                int nc = c + d[1] * k;
                if (!in_bounds(nr, nc)) {
                    line[k + 4] = 'O'; // 边界视为阻挡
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
        // 冲四（包括连四一头堵、跳四）
        if (s.find("XXXX.") != std::string::npos || s.find(".XXXX") != std::string::npos ||
            s.find("XXX.X") != std::string::npos || s.find("X.XXX") != std::string::npos ||
            s.find("XX.XX") != std::string::npos) {
            info.sleep4 += 1;
        }
        // 活三（连三或跳三，且再走一步能成活四）
        if (s.find("..XXX.") != std::string::npos || s.find(".XXX..") != std::string::npos ||
            s.find(".XX.X.") != std::string::npos || s.find(".X.XX.") != std::string::npos) {
            info.live3 += 1;
        }
    }
    return info;
}

// 获取距离已有棋子切比雪夫距离 <= dist 的空位（空盘返回天元）
[[maybe_unused]] std::vector<int> get_candidate_moves(const std::array<int, BOARD_CELLS>& board, int dist = 2) {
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
    if (!has_stone) {
        return {idx(7, 7)};
    }
    std::vector<int> cands;
    cands.reserve(64);
    for (int i = 0; i < BOARD_CELLS; ++i) {
        if (mask[i]) cands.push_back(i);
    }
    return cands;
}

// 启发式局部棋型打分（用作无 ONNX Runtime 时的基线兜底）
double evaluate_point(const std::array<int, BOARD_CELLS>& board, int r, int c, int color) {
    ThreatInfo t = analyze_threat(board, r, c, color);
    if (t.five) return 100000.0;
    double score = 0.0;
    score += t.live4 * 20000.0;
    score += t.sleep4 * 3000.0;
    score += t.live3 * 2200.0;
    if (t.live3 >= 2) score += 8000.0;              // 双活三
    if (t.sleep4 >= 1 && t.live3 >= 1) score += 12000.0; // 四三杀

    for (const auto& d : DIRS) {
        int count = 1, open_ends = 0;
        for (int s = 1; s < 5; ++s) {
            int nr = r + d[0] * s, nc = c + d[1] * s;
            if (!in_bounds(nr, nc)) break;
            int v = board[idx(nr, nc)];
            if (v == color) ++count;
            else { if (v == 0) ++open_ends; break; }
        }
        for (int s = 1; s < 5; ++s) {
            int nr = r - d[0] * s, nc = c - d[1] * s;
            if (!in_bounds(nr, nc)) break;
            int v = board[idx(nr, nc)];
            if (v == color) ++count;
            else { if (v == 0) ++open_ends; break; }
        }
        if (count == 2 && open_ends == 2) score += 150.0;
        else if (count == 2 && open_ends == 1) score += 25.0;
        else if (count == 1 && open_ends == 2) score += 6.0;
    }
    double dist_center = std::abs(r - 7) + std::abs(c - 7);
    score += std::max(0.0, 14.0 - dist_center) * 1.5;
    return score;
}

#ifdef USE_ONNXRUNTIME
struct MCTSNode {
    double prior = 0.0;
    int visits = 0;
    double value_sum = 0.0;
    std::unordered_map<int, std::unique_ptr<MCTSNode>> children;

    double q() const { return visits > 0 ? value_sum / visits : 0.0; }
};
#endif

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

    // 0. 第一手黑棋固定天元 (7, 7)，避免开局散落边角
    if (stone_count == 0) {
        resp.ok = true;
        resp.best_move = {7, 7};
        resp.win_rate = 0.52;
        if (req.top_k > 0) resp.top_moves.push_back({7, 7, 1.0});
        resp.search_nodes = 1;
        resp.elapsed_ms = 0;
        return resp;
    }

    // 1. 强化战术兜底：
    //    P1: 己方一步成五
    //    P2: 对方一步成五必堵
    //    P3: (MEDIUM/HARD) 己方活四 / 双四 / 四三必胜
    //    P4: (MEDIUM/HARD) 对方活四 / 双四 / 四三 / 双活三必堵（防止玩家中间连三直接赢）
    auto return_tactical = [&](int r, int c, double wr) {
        resp.ok = true;
        resp.best_move = {r, c};
        resp.win_rate = wr;
        if (req.top_k > 0) resp.top_moves.push_back({r, c, 1.0});
        resp.search_nodes = static_cast<int>(empty_cells.size());
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    };

    int opp_five = -1;
    int my_force_win = -1;
    int opp_live4_or_kill = -1;
    int opp_double3 = -1;

    for (int cell : empty_cells) {
        int r = cell / BOARD_SIZE, c = cell % BOARD_SIZE;
        ThreatInfo mt = analyze_threat(req.board, r, c, me);
        if (mt.five) return return_tactical(r, c, 0.99);
        if (my_force_win == -1 && (mt.live4 > 0 || mt.sleep4 >= 2 || (mt.sleep4 >= 1 && mt.live3 >= 1))) {
            my_force_win = cell;
        }
        ThreatInfo ot = analyze_threat(req.board, r, c, opp);
        if (opp_five == -1 && ot.five) opp_five = cell;
        if (opp_live4_or_kill == -1 && (ot.live4 > 0 || ot.sleep4 >= 2 || (ot.sleep4 >= 1 && ot.live3 >= 1))) {
            opp_live4_or_kill = cell;
        }
        if (opp_double3 == -1 && ot.live3 >= 2) {
            opp_double3 = cell;
        }
    }

    if (req.difficulty != Difficulty::EASY) {
        if (opp_five != -1) return return_tactical(opp_five / BOARD_SIZE, opp_five % BOARD_SIZE, 0.45);
        if (my_force_win != -1) return return_tactical(my_force_win / BOARD_SIZE, my_force_win % BOARD_SIZE, 0.95);
        if (opp_live4_or_kill != -1) return return_tactical(opp_live4_or_kill / BOARD_SIZE, opp_live4_or_kill % BOARD_SIZE, 0.40);
        if (opp_double3 != -1) return return_tactical(opp_double3 / BOARD_SIZE, opp_double3 % BOARD_SIZE, 0.42);
    }

    // 前 4 手限制在已有棋子 1 格紧邻内（或中心 5x5 内），防止开局散到外面
    int cand_dist = (stone_count < 4) ? 1 : 2;
    auto cands = get_candidate_moves(req.board, cand_dist);

#ifdef USE_ONNXRUNTIME
    if (impl_ && impl_->initialized && impl_->session) {
        auto [root_probs, root_val] = impl_->eval_net(req.board, me);

        int max_sims = 0;
        if (req.difficulty == Difficulty::HARD) max_sims = 400;
        else if (req.difficulty == Difficulty::MEDIUM) max_sims = 48;

        struct MoveStat { int mv; double score; double q; };
        std::vector<MoveStat> stats;

        if (max_sims == 0) {
            for (int mv : cands) stats.push_back({mv, root_probs[mv], root_val});
            resp.search_nodes = 1;
        } else {
            MCTSNode root;
            root.prior = 1.0;
            double sum_p = 0.0;
            for (int mv : cands) sum_p += root_probs[mv];
            for (int mv : cands) {
                auto ch = std::make_unique<MCTSNode>();
                ch->prior = (sum_p > 1e-8) ? (root_probs[mv] / sum_p) : (1.0 / cands.size());
                root.children[mv] = std::move(ch);
            }

            constexpr double cpuct = 1.5;
            int sims_done = 0;
            for (; sims_done < max_sims; ++sims_done) {
                if (sims_done % 16 == 0) {
                    auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0).count();
                    if (now_ms >= std::max(50, req.time_budget_ms - 20)) break;
                }

                MCTSNode* node = &root;
                auto sim_board = req.board;
                int player = me;
                std::vector<MCTSNode*> path{node};
                int winner = 0;

                while (!node->children.empty()) {
                    double sqrt_n = std::sqrt(static_cast<double>(node->visits + 1));
                    double best_score = -1e9;
                    int best_mv = -1;
                    MCTSNode* best_ch = nullptr;
                    for (auto& kv : node->children) {
                        double u = cpuct * kv.second->prior * sqrt_n / (1.0 + kv.second->visits);
                        double s = -kv.second->q() + u;
                        if (s > best_score) {
                            best_score = s;
                            best_mv = kv.first;
                            best_ch = kv.second.get();
                        }
                    }
                    int r = best_mv / BOARD_SIZE, c = best_mv % BOARD_SIZE;
                    sim_board[best_mv] = player;
                    path.push_back(best_ch);
                    if (check_win_at(sim_board, r, c, player)) {
                        winner = player;
                        break;
                    }
                    player = (player == 1) ? 2 : 1;
                    node = best_ch;
                }

                double leaf_v = 0.0;
                if (winner != 0) {
                    leaf_v = -1.0;
                } else {
                    auto lc = get_candidate_moves(sim_board, 2);
                    if (!lc.empty()) {
                        auto [lp, lv] = impl_->eval_net(sim_board, player);
                        leaf_v = lv;
                        double lsum = 0.0;
                        for (int mv : lc) lsum += lp[mv];
                        for (int mv : lc) {
                            auto ch = std::make_unique<MCTSNode>();
                            ch->prior = (lsum > 1e-8) ? (lp[mv] / lsum) : (1.0 / lc.size());
                            node->children[mv] = std::move(ch);
                        }
                    }
                }

                double v = leaf_v;
                for (auto it = path.rbegin(); it != path.rend(); ++it) {
                    (*it)->visits += 1;
                    (*it)->value_sum += v;
                    v = -v;
                }
            }

            for (const auto& kv : root.children) {
                stats.push_back({kv.first, static_cast<double>(kv.second->visits), -kv.second->q()});
            }
            resp.search_nodes = sims_done;
        }

        std::sort(stats.begin(), stats.end(), [](const MoveStat& a, const MoveStat& b) {
            return a.score > b.score;
        });

        double sum_s = 0.0;
        for (const auto& st : stats) sum_s += std::max(0.0, st.score);
        if (sum_s <= 1e-9) sum_s = 1.0;

        size_t chosen = 0;
        if (stone_count < 4 || req.difficulty == Difficulty::EASY) {
            size_t pool = std::min<size_t>(stats.size(), stone_count < 4 ? 3 : 3);
            std::vector<double> w;
            for (size_t i = 0; i < pool; ++i) w.push_back(std::max(1e-4, stats[i].score));
            std::mt19937 rng(static_cast<unsigned int>(
                std::chrono::steady_clock::now().time_since_epoch().count()));
            std::discrete_distribution<size_t> dist(w.begin(), w.end());
            chosen = dist(rng);
        }

        resp.ok = true;
        resp.best_move = {stats[chosen].mv / BOARD_SIZE, stats[chosen].mv % BOARD_SIZE};
        resp.win_rate = std::clamp((stats[0].q + 1.0) * 0.5, 0.02, 0.98);
        int k = std::min<int>(req.top_k, static_cast<int>(stats.size()));
        for (int i = 0; i < k; ++i) {
            resp.top_moves.push_back({stats[i].mv / BOARD_SIZE, stats[i].mv % BOARD_SIZE, stats[i].score / sum_s});
        }
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    }
#endif

    // 2. 无 ONNX Runtime 时的启发式兜底实现（同样限制在紧邻候选集 cands 内）
    struct ScoredCell { int r; int c; double score; };
    std::vector<ScoredCell> scored;
    scored.reserve(cands.size());

    double atk_weight = (req.difficulty == Difficulty::EASY) ? 0.8 : 1.1;
    double def_weight = (req.difficulty == Difficulty::EASY) ? 0.6 : 1.0;

    for (int cell : cands) {
        int r = cell / BOARD_SIZE, c = cell % BOARD_SIZE;
        scored.push_back({r, c, evaluate_point(req.board, r, c, me) * atk_weight +
                                evaluate_point(req.board, r, c, opp) * def_weight});
    }
    std::sort(scored.begin(), scored.end(), [](const ScoredCell& a, const ScoredCell& b) {
        return a.score > b.score;
    });

    double max_s = scored[0].score;
    double temp = (stone_count < 4) ? 15.0 : (req.difficulty == Difficulty::EASY ? 40.0 : 1.0);
    std::vector<double> probs(scored.size(), 0.0);
    double sum_exp = 0.0;
    for (size_t i = 0; i < scored.size(); ++i) {
        probs[i] = std::exp((scored[i].score - max_s) / std::max(1.0, temp));
        sum_exp += probs[i];
    }
    for (double& p : probs) p /= sum_exp;

    size_t chosen_idx = 0;
    if (stone_count < 4 || req.difficulty == Difficulty::EASY) {
        size_t pool_limit = std::min<size_t>(scored.size(), stone_count < 4 ? 3 : 4);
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
    resp.search_nodes = static_cast<int>(cands.size());
    resp.elapsed_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
    return resp;
}

} // namespace gomoku

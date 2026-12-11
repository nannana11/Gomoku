#include "alpha_beta_search.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <numeric>
#include <random>
#include <string>

#ifdef USE_ONNXRUNTIME
#ifdef __MINGW32__
#include <specstrings.h>
#ifndef _stdcall
#define _stdcall __stdcall
#endif
#ifndef _Frees_ptr_opt_
#define _Frees_ptr_opt_
#endif
#endif
#include <onnxruntime_cxx_api.h>
#endif

namespace gomoku {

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
        const auto path = std::filesystem::u8path(model_path);
        impl_->session = std::make_unique<Ort::Session>(impl_->env, path.c_str(), opts);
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
    if (req.time_budget_ms <= 0) {
        resp.error_msg = "The time budget must be positive.";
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

    const int reserve = std::min(20, req.time_budget_ms / 4);
    const auto deadline = t0 + std::chrono::milliseconds(req.time_budget_ms - reserve);

    // 0. 第一手黑棋固定天元 (7, 7)
    if (stone_count == 0) {
        resp.ok = true;
        resp.best_move = {7, 7};
        resp.win_rate = 0.52;
        if (req.top_k > 0) resp.top_moves.push_back({7, 7, 1.0});
        resp.elapsed_ms = 0;
        return resp;
    }

    auto return_tactical = [&](int cell, double wr) {
        const int r = cell / BOARD_SIZE;
        const int c = cell % BOARD_SIZE;
        resp.ok = true;
        resp.best_move = {r, c};
        resp.win_rate = wr;
        if (req.top_k > 0) resp.top_moves.push_back({r, c, 1.0});
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    };

    // 1. 即时战术兜底：成五 > 堵五 > 活四/双四/四三必胜 > 堵活四/双四/四三/双活三
    int opp_five = -1, opp_five_count = 0, my_force = -1, opp_kill = -1, opp_d3 = -1;
    for (int cell : empty_cells) {
        if (alpha_beta::Clock::now() >= deadline) {
            const auto fallback = alpha_beta::search(req.board, req.current_player, nullptr, 0, deadline);
            return return_tactical(opp_five == -1 ? fallback.bestCell : opp_five,
                                   opp_five_count >= 2 ? 0.0 : 0.5);
        }
        int r = cell / BOARD_SIZE, c = cell % BOARD_SIZE;
        const auto mt = alpha_beta::analyzeThreat(req.board, r, c, me);
        if (mt.five) return return_tactical(cell, 1.0);
        if (my_force == -1 && (mt.live4 > 0 || mt.sleep4 >= 2 || (mt.sleep4 >= 1 && mt.live3 >= 1))) {
            my_force = cell;
        }
        const auto ot = alpha_beta::analyzeThreat(req.board, r, c, opp);
        if (ot.five) {
            if (opp_five == -1) opp_five = cell;
            ++opp_five_count;
        }
        if (opp_kill == -1 && (ot.live4 > 0 || ot.sleep4 >= 2 || (ot.sleep4 >= 1 && ot.live3 >= 1))) {
            opp_kill = cell;
        }
        if (opp_d3 == -1 && ot.live3 >= 2) opp_d3 = cell;
    }

    if (req.difficulty != Difficulty::EASY) {
        if (opp_five != -1) return return_tactical(opp_five, opp_five_count >= 2 ? 0.0 : 0.45);
        if (my_force != -1) return return_tactical(my_force, 0.95);
        if (opp_kill != -1) return return_tactical(opp_kill, 0.40);
        if (opp_d3 != -1) return return_tactical(opp_d3, 0.42);
    }

    // 获取神经网络先验（若启用 ONNX Runtime）
    std::array<double, BOARD_CELLS> net_probs{};
    bool has_net = false;
#ifdef USE_ONNXRUNTIME
    if (impl_ && impl_->initialized && impl_->session && alpha_beta::Clock::now() < deadline) {
        try {
            net_probs = impl_->eval_net(req.board, me).first;
            has_net = true;
        } catch (const std::exception& error) {
            resp.error_msg = error.what();
            return resp;
        }
    }
#endif

    // EASY 难度：仅紧邻候选 + 高温度采样（不深搜）
    if (req.difficulty == Difficulty::EASY) {
        auto cands = alpha_beta::orderCandidates(req.board, me, has_net ? &net_probs : nullptr,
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
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    }

    // 前 4 手：在紧邻 1 格的高分中心着法中安全采样，防止散到边角
    if (stone_count < 4) {
        auto cands = alpha_beta::orderCandidates(req.board, me, has_net ? &net_probs : nullptr, 1, 3);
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
        resp.elapsed_ms = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count());
        return resp;
    }

    // MEDIUM (depth 2) / HARD (迭代加深 depth 2 -> 4 -> 6)
    const int maxDepth = req.difficulty == Difficulty::HARD ? 6 : 2;
    const auto result = alpha_beta::search(req.board, req.current_player,
                                           has_net ? &net_probs : nullptr, maxDepth, deadline);
    resp.ok = true;
    resp.best_move = {result.bestCell / BOARD_SIZE, result.bestCell % BOARD_SIZE};
    resp.win_rate = std::clamp(0.5 + std::tanh(result.score / 15000.0) * 0.48, 0.02, 0.98);

    const int returned = std::min(req.top_k, static_cast<int>(result.orderedCells.size()));
    for (int i = 0; i < returned; ++i) {
        const int cell = result.orderedCells[i];
        const double weight = returned == 1 ? 1.0 : (i == 0 ? 0.65 : 0.35 / (returned - 1));
        resp.top_moves.push_back({cell / BOARD_SIZE, cell % BOARD_SIZE, weight});
    }

    resp.search_nodes = result.nodes;
    resp.elapsed_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t0).count());
    return resp;
}

} // namespace gomoku

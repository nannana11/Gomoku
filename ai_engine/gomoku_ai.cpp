#include "alpha_beta_search.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>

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
#include "onnx_run_control.h"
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
        const std::array<int, BOARD_CELLS>& board, int me, const Ort::RunOptions& options) const {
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
        const auto outputs = session->Run(options, in_names, &in_val, 1, out_names, 2);
        const auto policyInfo = outputs[0].GetTensorTypeAndShapeInfo();
        const auto valueInfo = outputs[1].GetTensorTypeAndShapeInfo();
        if (policyInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT ||
            policyInfo.GetShape() != std::vector<int64_t>{1, BOARD_CELLS} ||
            valueInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT ||
            valueInfo.GetShape() != std::vector<int64_t>{1, 1}) {
            throw std::runtime_error("ONNX model returned incompatible output tensors.");
        }

        const float* logits = outputs[0].GetTensorData<float>();
        const double val = outputs[1].GetTensorData<float>()[0];
        if (!std::isfinite(val) || val < -1.000001 || val > 1.000001) {
            throw std::runtime_error("ONNX model returned an invalid value estimate.");
        }

        std::array<double, BOARD_CELLS> probs{};
        double max_l = -std::numeric_limits<double>::infinity();
        for (int i = 0; i < BOARD_CELLS; ++i) {
            if (board[i] != 0) continue;
            if (!std::isfinite(logits[i])) throw std::runtime_error("ONNX model returned an invalid policy score.");
            max_l = std::max(max_l, static_cast<double>(logits[i]));
        }
        double sum_e = 0.0;
        for (int i = 0; i < BOARD_CELLS; ++i) {
            if (board[i] != 0) continue;
            probs[i] = std::exp(static_cast<double>(logits[i]) - max_l);
            sum_e += probs[i];
        }
        for (int i = 0; i < BOARD_CELLS; ++i) probs[i] /= sum_e;
        return {probs, std::clamp(val, -1.0, 1.0)};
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
    const auto started = alpha_beta::Clock::now();
    AIResponse resp;
    resp.estimate_source = EstimateSource::Unavailable;
    const auto finish = [&] {
        resp.elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
            alpha_beta::Clock::now() - started).count());
        return resp;
    };
    const auto failed = [&](AIFailure reason, std::string message) {
        resp.failure = reason;
        resp.error_msg = std::move(message);
        return finish();
    };
    const auto cancelled = [&] { return req.cancel && req.cancel->load(std::memory_order_relaxed); };
    const auto cancelResponse = [&] { return failed(AIFailure::Cancelled, "AI request cancelled."); };
    if (cancelled()) return cancelResponse();

    const int me = static_cast<int>(req.current_player);
    if (me != 1 && me != 2) {
        return failed(AIFailure::InvalidRequest, "Invalid current_player: expected BLACK or WHITE.");
    }
    if (req.time_budget_ms <= 0) return failed(AIFailure::InvalidRequest, "The time budget must be positive.");
    if (req.difficulty != Difficulty::EASY && req.difficulty != Difficulty::MEDIUM &&
        req.difficulty != Difficulty::HARD) return failed(AIFailure::InvalidRequest, "Invalid difficulty.");

    const int opp = me == 1 ? 2 : 1;
    std::vector<int> emptyCells;
    emptyCells.reserve(BOARD_CELLS);
    for (int cell = 0; cell < BOARD_CELLS; ++cell) {
        if (cancelled()) return cancelResponse();
        const int stone = req.board[cell];
        if (stone < 0 || stone > 2) return failed(AIFailure::InvalidRequest, "Invalid board cell value.");
        if (stone == 0) {
            emptyCells.push_back(cell);
        } else if (alpha_beta::analyzeThreat(req.board, cell / BOARD_SIZE, cell % BOARD_SIZE, stone).five) {
            return failed(AIFailure::InvalidRequest, "The game has already ended.");
        }
    }
    if (emptyCells.empty()) return failed(AIFailure::InvalidRequest, "Board is full; no legal moves available.");

    const auto selected = [&](int bestCell, const std::vector<int>& cells, CandidateSource source) {
        resp.ok = true;
        resp.candidate_source = source;
        resp.best_move = {bestCell / BOARD_SIZE, bestCell % BOARD_SIZE};
        const int count = std::min(req.top_k, static_cast<int>(cells.size()));
        for (int i = 0; i < count; ++i) {
            resp.top_moves.push_back({cells[i] / BOARD_SIZE, cells[i] % BOARD_SIZE, 0.0});
        }
        return finish();
    };
    const int stoneCount = BOARD_CELLS - static_cast<int>(emptyCells.size());
    if (stoneCount == 0) {
        constexpr int center = (BOARD_SIZE / 2) * BOARD_SIZE + BOARD_SIZE / 2;
        return selected(center, {center}, CandidateSource::HeuristicOrder);
    }

    const int reserve = std::min(20, req.time_budget_ms / 4);
    const auto deadline = started + std::chrono::milliseconds(req.time_budget_ms - reserve);
    std::vector<int> wins;
    std::vector<int> blocks;
    int myForce = -1, opponentForce = -1, opponentDoubleThree = -1;
    const auto forcing = [](const alpha_beta::ThreatInfo& threat) {
        return threat.live4 > 0 || threat.sleep4 >= 2 || (threat.sleep4 >= 1 && threat.live3 >= 1);
    };
    for (int cell : emptyCells) {
        if (cancelled()) return cancelResponse();
        const int row = cell / BOARD_SIZE;
        const int col = cell % BOARD_SIZE;
        const auto myThreat = alpha_beta::analyzeThreat(req.board, row, col, me);
        if (myThreat.five) wins.push_back(cell);
        if (myForce == -1 && forcing(myThreat)) myForce = cell;

        const auto oppThreat = alpha_beta::analyzeThreat(req.board, row, col, opp);
        if (oppThreat.five) blocks.push_back(cell);
        if (opponentForce == -1 && forcing(oppThreat)) opponentForce = cell;
        if (opponentDoubleThree == -1 && oppThreat.live3 >= 2) opponentDoubleThree = cell;
    }
    if (!wins.empty()) {
        resp.win_rate = 1.0;
        resp.estimate_source = EstimateSource::Tactical;
        return selected(wins.front(), wins, CandidateSource::Tactical);
    }
    if (blocks.size() > 1) {
        resp.win_rate = 0.0;
        resp.estimate_source = EstimateSource::Tactical;
        return selected(blocks.front(), blocks, CandidateSource::Tactical);
    }

    if (blocks.empty() && req.difficulty != Difficulty::EASY) {
        // The standalone engine keeps its original heuristic threat short-circuits.
        for (int cell : {myForce, opponentForce, opponentDoubleThree}) {
            if (cell >= 0) return selected(cell, {cell}, CandidateSource::HeuristicOrder);
        }
    }

    alpha_beta::Priors netProbs{};
    const bool forcedBlock = !blocks.empty();
    AIFailure inferenceFailure = AIFailure::None;
    std::string inferenceError;
#ifdef USE_ONNXRUNTIME
    if (cancelled()) {
        if (forcedBlock) return selected(blocks.front(), blocks, CandidateSource::Tactical);
        return cancelResponse();
    }
    const auto rootDeadline = forcedBlock
        ? std::min(deadline, alpha_beta::Clock::now() + std::chrono::milliseconds(20)) : deadline;
    if (!impl_ || !impl_->initialized || !impl_->session) {
        inferenceFailure = AIFailure::Model;
        inferenceError = "ONNX engine is not initialized.";
    } else if (alpha_beta::Clock::now() >= rootDeadline) {
        inferenceFailure = AIFailure::Timeout;
    } else {
        try {
            ort_support::RunControl control(rootDeadline, req.cancel.get());
            inferenceFailure = control.stopReason();
            if (inferenceFailure == AIFailure::None) {
                try {
                    auto [policy, value] = impl_->eval_net(req.board, me, control.options());
                    inferenceFailure = control.stopReason();
                    if (inferenceFailure == AIFailure::None) {
                        netProbs = policy;
                        resp.win_rate = (value + 1.0) / 2.0;
                        resp.estimate_source = EstimateSource::Model;
                    }
                } catch (const std::exception& error) {
                    inferenceFailure = control.stopReason();
                    if (inferenceFailure == AIFailure::None) inferenceFailure = AIFailure::Model;
                    inferenceError = error.what();
                }
            }
        } catch (const std::exception& error) {
            inferenceFailure = AIFailure::Model;
            inferenceError = error.what();
        }
    }
#endif
    if (forcedBlock) {
        if (cancelled()) resp.estimate_source = EstimateSource::Unavailable;
        return selected(blocks.front(), blocks, CandidateSource::Tactical);
    }
    if (cancelled() || inferenceFailure == AIFailure::Cancelled) return cancelResponse();
    if (inferenceFailure == AIFailure::Timeout) return failed(AIFailure::Timeout, "ONNX root inference exceeded its time budget.");
    if (inferenceFailure == AIFailure::Model) return failed(AIFailure::Model, std::move(inferenceError));

    const auto* priors = resp.estimate_source == EstimateSource::Model ? &netProbs : nullptr;
    if (req.difficulty == Difficulty::EASY || stoneCount < 4) {
        const bool easy = req.difficulty == Difficulty::EASY;
        const auto candidates = alpha_beta::orderCandidates(req.board, me, priors, stoneCount < 4 ? 1 : 2,
            easy ? 4 : 3, deadline, req.cancel.get());
        if (cancelled()) return cancelResponse();
        if (candidates.empty()) {
            const auto fallback = alpha_beta::search(req.board, req.current_player, priors, 0, deadline);
            return selected(fallback.bestCell, fallback.orderedCells, CandidateSource::HeuristicOrder);
        }
        std::vector<double> weights(candidates.size());
        for (std::size_t i = 0; i < weights.size(); ++i) {
            weights[i] = std::pow(easy ? 0.55 : 0.5, static_cast<double>(i));
        }
        std::mt19937 random(static_cast<unsigned int>(started.time_since_epoch().count()));
        std::discrete_distribution<std::size_t> pick(weights.begin(), weights.end());
        return selected(candidates[pick(random)], candidates, CandidateSource::HeuristicOrder);
    }

    const int maxDepth = req.difficulty == Difficulty::HARD ? 6 : 2;
    const auto result = alpha_beta::search(req.board, req.current_player, req.use_policy_prior ? priors : nullptr,
        maxDepth, deadline, req.cancel.get());
    if (cancelled()) return cancelResponse();
    resp.search_nodes = result.nodes;
    resp.completed_depth = result.completedDepth;
    resp.search_trend = alpha_beta::tacticalTrend(result);
    const auto source = result.completedDepth > 0 ? CandidateSource::AlphaBetaOrder : CandidateSource::HeuristicOrder;
    return selected(result.bestCell, result.orderedCells, source);
}

} // namespace gomoku

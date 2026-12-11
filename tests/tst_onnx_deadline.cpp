#include "gomoku_ai.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using Clock = std::chrono::steady_clock;
using namespace gomoku;
using namespace std::chrono_literals;

constexpr int budgetMs = 90;
constexpr int baselineBudgetMs = 15000;
constexpr double minimumSlowMs = 300.0;

void require(bool condition, std::string_view message)
{
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

struct Measured {
    AIResponse response;
    double wallMs;
};

Measured think(const GomokuAI& engine, const AIRequest& request)
{
    const auto started = Clock::now();
    auto response = engine.think(request);
    const double wallMs = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
    return {std::move(response), wallMs};
}

int checkedIndex(Move move, const AIRequest& request)
{
    require(move.row >= 0 && move.row < BOARD_SIZE && move.col >= 0 && move.col < BOARD_SIZE,
        "Response placed a move outside the board.");
    const int index = move.row * BOARD_SIZE + move.col;
    require(request.board[index] == static_cast<int>(Player::EMPTY), "Response placed a move on an occupied point.");
    return index;
}

void legal(const Measured& measurement, const AIRequest& request)
{
    const auto& response = measurement.response;
    if (!response.ok) {
        throw std::runtime_error("Expected a legal engine response: " + response.error_msg);
    }
    checkedIndex(response.best_move, request);
    require(response.top_moves.size() <= static_cast<std::size_t>(request.top_k), "Response returned too many candidates.");
    std::array<bool, BOARD_CELLS> seen{};
    double previous = 1.0;
    for (const auto& move : response.top_moves) {
        const auto index = checkedIndex({move.row, move.col}, request);
        require(!seen[index] && std::isfinite(move.prob) && move.prob >= 0 && move.prob <= previous,
            "Response returned duplicate or unsorted candidates.");
        seen[index] = true;
        previous = move.prob;
    }
}

void loaded(GomokuAI& engine, const std::filesystem::path& model)
{
    if (!engine.init(model.u8string())) {
        throw std::runtime_error("Could not initialize deadline fixture: " + engine.last_error());
    }
}

void measuredCancellation(const Measured& actual, const Measured& baseline)
{
    // Validate a clear margin against completed work while allowing scheduler noise.
    require(actual.wallMs < baseline.wallMs * 0.75 && actual.wallMs < budgetMs + 500.0,
        "The cancellation call did not return substantially before the slow inference.");
    require(actual.response.elapsed_ms >= 0 && actual.response.elapsed_ms < baseline.response.elapsed_ms,
        "The reported cancellation duration did not drop below the slow inference.");
}

Measured cancelActive(const GomokuAI& engine, AIRequest request, std::chrono::milliseconds probe)
{
    const auto flag = std::make_shared<std::atomic_bool>(false);
    request.cancel = flag;
    std::promise<void> started;
    auto active = started.get_future();
    auto work = std::async(std::launch::async, [&] {
        started.set_value();
        return think(engine, request);
    });
    active.wait();
    const auto previous = work.wait_for(probe);
    flag->store(true, std::memory_order_relaxed);
    auto result = work.get();
    require(previous == std::future_status::timeout, "The request finished before explicit cancellation was issued.");
    return result;
}

void run(const std::filesystem::path& fixtures)
{
    GomokuAI slowEngine;
    loaded(slowEngine, fixtures / "deadline_loop.onnx");
    AIRequest slowRoot;
    slowRoot.board.back() = static_cast<int>(Player::BLACK);
    slowRoot.board.front() = static_cast<int>(Player::WHITE);
    slowRoot.difficulty = Difficulty::MEDIUM;
    slowRoot.time_budget_ms = baselineBudgetMs;
    const auto baseline = think(slowEngine, slowRoot);
    legal(baseline, slowRoot);
    std::cout << "Slow fixture baseline " << baseline.wallMs << " ms\n";
    require(baseline.wallMs >= minimumSlowMs, "The slow graph did not exceed the short budget by enough to test cancellation.");

    slowRoot.time_budget_ms = budgetMs;
    double maxTimeoutWall = 0.0;
    for (const auto difficulty : {Difficulty::EASY, Difficulty::MEDIUM, Difficulty::HARD}) {
        slowRoot.difficulty = difficulty;
        const auto timedOut = think(slowEngine, slowRoot);
        require(!timedOut.response.ok && timedOut.response.failure == AIFailure::Timeout,
            "The slow root did not report a typed budget timeout.");
        require(timedOut.response.estimate_source == EstimateSource::Unavailable,
            "A timed-out root should expose no model estimate.");
        const auto& error = timedOut.response.error_msg;
        require(error.find("ONNX") != std::string::npos && error.find("思考时限") != std::string::npos,
            "The root deadline did not expose an ONNX budget error.");
        measuredCancellation(timedOut, baseline);
        maxTimeoutWall = std::max(maxTimeoutWall, timedOut.wallMs);
    }

    AIRequest explicitRequest = slowRoot;
    explicitRequest.difficulty = Difficulty::EASY;
    explicitRequest.time_budget_ms = baselineBudgetMs;
    const auto explicitCancellation = cancelActive(slowEngine, explicitRequest, 30ms);
    require(!explicitCancellation.response.ok && explicitCancellation.response.failure == AIFailure::Cancelled,
        "Explicit cancellation of a live graph did not return a typed cancellation.");
    measuredCancellation(explicitCancellation, baseline);

    AIRequest onlyBlock = explicitRequest;
    for (const int col : {0, 1, 2, 4, 5}) onlyBlock.board[col] = static_cast<int>(Player::WHITE);
    const auto assertBlock = [&](const Measured& block) {
        legal(block, onlyBlock);
        require(checkedIndex(block.response.best_move, onlyBlock) == 3 &&
            block.response.candidate_source == CandidateSource::Tactical &&
            block.response.estimate_source == EstimateSource::Unavailable &&
            block.response.failure == AIFailure::None,
            "The proven unique edge block did not survive an unavailable ONNX estimate.");
        measuredCancellation(block, baseline);
    };
    assertBlock(think(slowEngine, onlyBlock));
    assertBlock(cancelActive(slowEngine, onlyBlock, 5ms));
    onlyBlock.time_budget_ms = 1;
    assertBlock(think(slowEngine, onlyBlock));

    AIRequest fastRoot = slowRoot;
    fastRoot.board.front() = static_cast<int>(Player::BLACK);
    fastRoot.board.back() = static_cast<int>(Player::WHITE);
    fastRoot.difficulty = Difficulty::MEDIUM;
    const auto recovered = think(slowEngine, fastRoot);
    legal(recovered, fastRoot);
    require(recovered.response.search_nodes > 1 && recovered.response.win_rate == 0.625,
        "The same ONNX session did not produce the expected zero-trip result after cancelling the root.");

    fastRoot.difficulty = Difficulty::HARD;
    const auto alphaBeta = think(slowEngine, fastRoot);
    legal(alphaBeta, fastRoot);
    require(alphaBeta.response.search_nodes > 1 && alphaBeta.response.win_rate == 0.625,
        "HARD should search with the root evaluation without running the slow graph at each leaf.");
    measuredCancellation(alphaBeta, baseline);

    fastRoot.difficulty = Difficulty::MEDIUM;
    legal(think(slowEngine, fastRoot), fastRoot);

    GomokuAI canonical;
    loaded(canonical, fixtures / "canonical.onnx");
    AIRequest ordinary;
    ordinary.board[0] = static_cast<int>(Player::BLACK);
    ordinary.board[10] = static_cast<int>(Player::WHITE);
    ordinary.board[112] = static_cast<int>(Player::BLACK);
    ordinary.board[224] = static_cast<int>(Player::WHITE);
    ordinary.time_budget_ms = 300;
    const auto uninterrupted = think(canonical, ordinary);
    legal(uninterrupted, ordinary);
    require(uninterrupted.response.search_nodes > 1, "HARD did not visit any Alpha-Beta search nodes.");
    ordinary.time_budget_ms = 1000;
    const auto cancelledSearch = cancelActive(canonical, ordinary, 15ms);
    require(!cancelledSearch.response.ok && cancelledSearch.response.failure == AIFailure::Cancelled,
        "Explicit cancellation during Alpha-Beta did not return a typed cancellation.");
    require(cancelledSearch.wallMs < 300.0, "Alpha-Beta continued despite cancellation.");
    legal(think(canonical, ordinary), ordinary);

    std::cout << "Root timeout max " << maxTimeoutWall << " ms, explicit ONNX cancel "
        << explicitCancellation.wallMs << " ms, explicit search cancel " << cancelledSearch.wallMs
        << " ms, canonical HARD " << uninterrupted.response.search_nodes << " nodes\n";
}

int command(int argc, const std::filesystem::path& fixtures)
{
    if (argc != 2) {
        std::cerr << "Usage: tst_onnx_deadline FIXTURE_DIR\n";
        return 2;
    }
    try {
        run(fixtures);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    return command(argc, argc == 2 ? std::filesystem::path(argv[1]) : std::filesystem::path{});
}

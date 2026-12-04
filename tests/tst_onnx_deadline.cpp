#include "gomoku_ai.h"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using Clock = std::chrono::steady_clock;
using namespace gomoku;

constexpr int budgetMs = 90;
constexpr int baselineBudgetMs = 15000;
constexpr double minimumSlowMs = 300.0;
constexpr int center = 7 * BOARD_SIZE + 7;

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

    slowRoot.difficulty = Difficulty::HARD;
    slowRoot.time_budget_ms = budgetMs;
    const auto cancelled = think(slowEngine, slowRoot);
    require(!cancelled.response.ok, "The slow root unexpectedly returned a move after the deadline.");
    const auto& error = cancelled.response.error_msg;
    require(error.find("ONNX") != std::string::npos &&
        (error.find("思考时限") != std::string::npos || error.find("预算") != std::string::npos ||
            error.find("budget") != std::string::npos || error.find("deadline") != std::string::npos),
        "The root cancellation did not expose an ONNX budget error.");
    measuredCancellation(cancelled, baseline);

    AIRequest fastRoot = slowRoot;
    fastRoot.board.front() = static_cast<int>(Player::BLACK);
    fastRoot.board.back() = static_cast<int>(Player::WHITE);
    fastRoot.difficulty = Difficulty::MEDIUM;
    const auto recovered = think(slowEngine, fastRoot);
    legal(recovered, fastRoot);
    require(recovered.response.search_nodes == 1 && recovered.response.win_rate == 0.625,
        "The same ONNX session did not produce the expected zero-trip result after cancelling the root.");

    fastRoot.difficulty = Difficulty::HARD;
    const auto lateCancellation = think(slowEngine, fastRoot);
    legal(lateCancellation, fastRoot);
    require(lateCancellation.response.search_nodes == 1 && checkedIndex(lateCancellation.response.best_move, fastRoot) == center,
        "Cancelling the first HARD leaf should preserve the completed root recommendation.");
    require(lateCancellation.wallMs >= budgetMs / 2.0,
        "The late-leaf test returned before reaching the expected deadline.");
    measuredCancellation(lateCancellation, baseline);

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
    require(uninterrupted.response.search_nodes > 1, "The canonical model did not finish any HARD simulation.");

    std::cout << "Root cancellation " << cancelled.wallMs << " ms, slow leaf fallback "
              << lateCancellation.wallMs << " ms, canonical HARD " << uninterrupted.response.search_nodes << " nodes\n";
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

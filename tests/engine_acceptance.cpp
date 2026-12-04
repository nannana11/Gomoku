#include "core/GameState.h"
#include "gomoku_ai.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using game::EndReason;
using game::GameState;
using game::RulesEngine;
using gomoku::AIRequest;
using gomoku::AIResponse;
using gomoku::Difficulty;
using gomoku::Move;
using gomoku::Player;

constexpr int acceptanceGames = 100;
constexpr int mediumLimitMs = 100;

struct Options {
    std::string modelPath;
    std::string label;
    std::uint32_t seed = 20261205;
    int games = acceptanceGames;
    int hardSamples = 12;
    std::vector<int> hardBudgets;
    bool smoke = false;
};

void printUsage(std::ostream& out)
{
    out << "Usage: gomoku_acceptance --model PATH [options]\n"
           "  --seed N           Opponent and sample-selection seed (default 20261205)\n"
           "  --games N          Complete MEDIUM games (default 100)\n"
           "  --hard-samples N   Sampled turns to run at each HARD budget (default 12)\n"
           "  --hard-budget MS   Repeat for multiple budgets (default 500, 1000, 1500)\n"
           "  --smoke            Default to 2 games and 2 positions for a fixture check\n"
           "  --label TEXT       Optional CPU, engine, or fixture identification\n"
           "  --help             Show usage\n"
           "AI alternates black and white against a uniformly random legal opponent.\n"
           "The model's own opening randomness is outside the runner seed.\n";
}

template<typename Integer>
Integer number(std::string_view argument, std::string_view option)
{
    Integer value{};
    const char* end = argument.data() + argument.size();
    const auto parsed = std::from_chars(argument.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || (option != "--seed" && value <= 0)) {
        throw std::invalid_argument("Invalid numeric value for " + std::string(option));
    }
    return value;
}

std::optional<Options> parseOptions(const std::vector<std::string>& arguments)
{
    Options options;
    std::optional<int> games;
    std::optional<int> samples;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view option = arguments[i];
        if (option == "--help") {
            return std::nullopt;
        }
        if (option == "--smoke") {
            options.smoke = true;
            continue;
        }
        if (i + 1 == arguments.size()) {
            throw std::invalid_argument("Missing value for " + std::string(option));
        }
        const std::string_view argument = arguments[++i];
        if (option == "--model") {
            options.modelPath = argument;
        } else if (option == "--seed") {
            options.seed = number<std::uint32_t>(argument, option);
        } else if (option == "--games") {
            games = number<int>(argument, option);
        } else if (option == "--hard-samples") {
            samples = number<int>(argument, option);
        } else if (option == "--hard-budget") {
            options.hardBudgets.push_back(number<int>(argument, option));
        } else if (option == "--label") {
            options.label = argument;
        } else {
            throw std::invalid_argument("Unknown option " + std::string(option));
        }
    }
    if (options.modelPath.empty()) {
        throw std::invalid_argument("Provide an ONNX path with --model.");
    }
    options.games = games.value_or(options.smoke ? 2 : acceptanceGames);
    options.hardSamples = samples.value_or(options.smoke ? 2 : 12);
    if (options.hardBudgets.empty()) {
        options.hardBudgets = {500, 1000, 1500};
    }
    return options;
}

struct Position {
    AIRequest request;
    int game;
    std::size_t ply;
};

struct Totals {
    std::size_t calls = 0;
    std::size_t candidates = 0;
    std::size_t wallViolations = 0;
    std::size_t reportedViolations = 0;
    double wallMaxMs = 0.0;
    double wallTotalMs = 0.0;
    int reportedMaxMs = 0;
    int maxNodes = 0;
};

bool unitValue(double value)
{
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

void printPosition(const Position& position)
{
    const auto& request = position.request;
    const char* side = request.current_player == Player::BLACK ? "black" : "white";
    std::cerr << "  game=" << position.game << " ply=" << position.ply << " player=" << side
              << " budget_ms=" << request.time_budget_ms << '\n';
    for (int row = 0; row < gomoku::BOARD_SIZE; ++row) {
        std::cerr << "  ";
        for (int col = 0; col < gomoku::BOARD_SIZE; ++col) {
            std::cerr << request.board[RulesEngine::index({row, col})];
        }
        std::cerr << '\n';
    }
}

[[noreturn]] void invalidResponse(const Position& position, std::string_view message)
{
    std::cerr << "Invalid engine response: " << message << '\n';
    printPosition(position);
    throw std::runtime_error("The benchmark stopped at an invalid engine response.");
}

void validate(const Position& position, const AIResponse& response)
{
    const auto& request = position.request;
    if (!response.ok) {
        invalidResponse(position, response.error_msg.empty() ? "ok=false" : response.error_msg);
    }
    if (!RulesEngine::isLegal(request.board, response.best_move)) {
        invalidResponse(position, "best_move is out of bounds or occupied");
    }
    if (!unitValue(response.win_rate) || response.elapsed_ms < 0 || response.search_nodes < 0) {
        invalidResponse(position, "invalid win_rate, elapsed_ms or search_nodes");
    }
    if (response.top_moves.size() > static_cast<std::size_t>(request.top_k)) {
        invalidResponse(position, "candidate count exceeds top_k");
    }
    std::array<bool, gomoku::BOARD_CELLS> seen{};
    double previous = 1.0;
    for (const auto& candidate : response.top_moves) {
        const Move move{candidate.row, candidate.col};
        if (!RulesEngine::isLegal(request.board, move)) {
            invalidResponse(position, "candidate is out of bounds or occupied");
        }
        const int index = RulesEngine::index(move);
        if (seen[index] || !unitValue(candidate.prob) || candidate.prob > previous) {
            invalidResponse(position, "duplicate candidate, invalid probability or unsorted candidates");
        }
        seen[index] = true;
        previous = candidate.prob;
    }
}

double millisecondsSince(Clock::time_point started)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - started).count();
}

AIResponse measure(const gomoku::GomokuAI& engine, const Position& position, Totals& totals)
{
    const auto started = Clock::now();
    const AIResponse response = engine.think(position.request);
    const double wallMs = millisecondsSince(started);
    validate(position, response);

    const bool hard = position.request.difficulty == Difficulty::HARD;
    const int limit = hard ? position.request.time_budget_ms : mediumLimitMs;
    const bool wallViolation = hard ? wallMs > limit : wallMs >= limit;
    const bool reportedViolation = hard ? response.elapsed_ms > limit : response.elapsed_ms >= limit;
    if ((wallViolation || reportedViolation) && totals.wallViolations == 0 && totals.reportedViolations == 0) {
        std::cerr << (hard ? "HARD" : "MEDIUM") << " timing violation: wall=" << wallMs
                  << " ms, reported=" << response.elapsed_ms << " ms\n";
        printPosition(position);
    }
    totals.wallViolations += wallViolation;
    totals.reportedViolations += reportedViolation;
    totals.wallMaxMs = std::max(totals.wallMaxMs, wallMs);
    totals.wallTotalMs += wallMs;
    totals.reportedMaxMs = std::max(totals.reportedMaxMs, response.elapsed_ms);
    totals.maxNodes = std::max(totals.maxNodes, response.search_nodes);
    totals.candidates += response.top_moves.size();
    ++totals.calls;
    return response;
}

void printTotals(std::string_view mode, int budget, const Totals& totals)
{
    std::cout << mode << " budget_ms=" << budget << " calls=" << totals.calls
              << " candidates=" << totals.candidates << " max_wall_ms=" << totals.wallMaxMs
              << " mean_wall_ms=" << totals.wallTotalMs / totals.calls
              << " max_reported_ms=" << totals.reportedMaxMs << " max_search_nodes=" << totals.maxNodes
              << " wall_violations=" << totals.wallViolations << " reported_violations=" << totals.reportedViolations
              << std::endl;
}

Move randomLegalMove(const GameState& state, std::mt19937& random)
{
    std::array<int, gomoku::BOARD_CELLS> empties{};
    int count = 0;
    for (int index = 0; index < gomoku::BOARD_CELLS; ++index) {
        if (state.board()[index] == static_cast<int>(Player::EMPTY)) {
            empties[count++] = index;
        }
    }
    if (count == 0) {
        throw std::logic_error("The rules engine did not detect a full board.");
    }
    std::uniform_int_distribution<int> choose(0, count - 1);
    return RulesEngine::moveAt(empties[choose(random)]);
}

void retainSample(std::vector<Position>& samples, const Position& position, std::size_t seen,
    std::size_t limit, std::mt19937& random)
{
    if (samples.size() < limit) {
        samples.push_back(position);
        return;
    }
    std::uniform_int_distribution<std::size_t> choose(0, seen - 1);
    const auto slot = choose(random);
    if (slot < limit) {
        samples[slot] = position;
    }
}

const char* compiler()
{
#if defined(__clang__)
    return "Clang " __clang_version__;
#elif defined(__GNUC__)
    return "GCC " __VERSION__;
#elif defined(_MSC_VER)
    return "MSVC";
#else
    return "unknown";
#endif
}

const char* engineMode()
{
#if defined(GOMOKU_USE_MOCK)
    return GOMOKU_USE_MOCK ? "mock" : "formal";
#else
    return "unspecified";
#endif
}

bool run(const Options& options)
{
    const auto* detectedCpu = std::getenv("PROCESSOR_IDENTIFIER");
    const std::string_view scope = options.smoke ? "smoke" :
        (options.games >= acceptanceGames ? "at least 100 games" : "partial (<100 games)");
    std::cout << std::fixed << std::setprecision(3)
              << "scope=" << scope << " engine=" << engineMode() << " model=" << options.modelPath << " seed=" << options.seed
              << " games=" << options.games << " hard_samples_per_budget=" << options.hardSamples << '\n'
              << "compiler=" << compiler() << " cpu=" << (detectedCpu ? detectedCpu : "unavailable")
              << " label=" << (options.label.empty() ? "none" : options.label) << std::endl;

    gomoku::GomokuAI engine;
    const auto initStarted = Clock::now();
    if (!engine.init(options.modelPath)) {
        throw std::runtime_error("Cannot load model: " + engine.last_error());
    }
    std::cout << "init_wall_ms=" << millisecondsSince(initStarted) << std::endl;

    std::mt19937 opponentRandom(options.seed);
    std::mt19937 sampleRandom(options.seed ^ 0x93a5781du);
    std::vector<Position> samples;
    Totals medium;
    int wins = 0;
    int losses = 0;
    int draws = 0;

    for (int index = 0; index < options.games; ++index) {
        const Player aiSide = index % 2 == 0 ? Player::BLACK : Player::WHITE;
        GameState state;
        while (state.outcome().reason == EndReason::None) {
            Move move;
            if (state.currentPlayer() == aiSide) {
                Position position{{state.board(), aiSide, Difficulty::MEDIUM, mediumLimitMs, 3},
                    index + 1, state.history().size()};
                move = measure(engine, position, medium).best_move;
                retainSample(samples, position, medium.calls, static_cast<std::size_t>(options.hardSamples), sampleRandom);
            } else {
                move = randomLegalMove(state, opponentRandom);
            }
            if (!state.place(move)) {
                throw std::logic_error("The rules engine rejected a move validated by the benchmark.");
            }
        }
        const auto outcome = state.outcome();
        if (outcome.reason == EndReason::Draw) {
            ++draws;
        } else if (outcome.winner == aiSide) {
            ++wins;
        } else {
            ++losses;
        }
    }

    std::cout << "games_completed=" << options.games << " ai_black=" << options.games / 2 + options.games % 2
              << " ai_white=" << options.games / 2 << " ai_wins=" << wins << " ai_losses=" << losses
              << " draws=" << draws << '\n';
    printTotals("MEDIUM", mediumLimitMs, medium);
    if (samples.size() != static_cast<std::size_t>(options.hardSamples)) {
        throw std::runtime_error("Too few nonterminal engine turns for the requested HARD sample count.");
    }
    std::sort(samples.begin(), samples.end(), [](const Position& left, const Position& right) {
        return std::tie(left.game, left.ply) < std::tie(right.game, right.ply);
    });
    std::cout << "hard_sample_turns (game:ply)=";
    for (const auto& sample : samples) {
        std::cout << ' ' << sample.game << ':' << sample.ply;
    }
    std::cout << '\n';

    bool passed = medium.wallViolations == 0 && medium.reportedViolations == 0;
    for (int budget : options.hardBudgets) {
        Totals hard;
        for (auto position : samples) {
            position.request.difficulty = Difficulty::HARD;
            position.request.time_budget_ms = budget;
            measure(engine, position, hard);
        }
        printTotals("HARD", budget, hard);
        passed = passed && hard.wallViolations == 0 && hard.reportedViolations == 0;
    }
    std::cout << "result=" << (passed ? "PASS" : "FAIL") << '\n';
    return passed;
}

int command(const std::vector<std::string>& arguments)
{
    std::optional<Options> options;
    try {
        options = parseOptions(arguments);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        printUsage(std::cerr);
        return 2;
    }
    if (!options) {
        printUsage(std::cout);
        return 0;
    }

    try {
        return run(*options) ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
{
    std::vector<std::string> arguments;
    arguments.reserve(static_cast<std::size_t>(argc - 1));
    for (int i = 1; i < argc; ++i) {
        arguments.push_back(std::filesystem::path(argv[i]).u8string());
    }
    return command(arguments);
}
#else
int main(int argc, char** argv)
{
    return command({argv + 1, argv + argc});
}
#endif

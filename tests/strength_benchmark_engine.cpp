#include "gomoku_ai.h"

#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void reportError(std::string message)
{
    for (char& character : message) {
        if (character == '\n' || character == '\r') {
            character = ' ';
        }
    }
    std::cout << "ERROR " << message << std::endl;
}

void think(const gomoku::GomokuAI& engine, const std::string& line)
{
    int player = 0;
    int difficulty = 0;
    int budget = 0;
    int prior = 0;
    std::string board;
    std::istringstream requestLine(line);
    if (!(requestLine >> player >> difficulty >> budget >> prior >> board)
        || board.size() != gomoku::BOARD_CELLS) {
        reportError("Expected player, difficulty, budget, prior, and 225 cells.");
        return;
    }

    gomoku::AIRequest request;
    request.current_player = static_cast<gomoku::Player>(player);
    request.difficulty = static_cast<gomoku::Difficulty>(difficulty);
    request.time_budget_ms = budget;
    request.top_k = 0;
#ifndef GOMOKU_STRENGTH_HISTORY
    request.use_policy_prior = prior != 0;
#endif
    for (std::size_t cell = 0; cell < board.size(); ++cell) {
        request.board[cell] = board[cell] - '0';
    }

    const auto started = std::chrono::steady_clock::now();
    const auto response = engine.think(request);
    const auto wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    if (!response.ok) {
        std::cout << "REJECT " << wallMs << ' ' << response.elapsed_ms << " " << response.search_nodes << std::endl;
        return;
    }

    int depth = -1;
#ifndef GOMOKU_STRENGTH_HISTORY
    depth = response.completed_depth;
#endif
    std::cout << "OK " << response.best_move.row << ' ' << response.best_move.col << ' '
              << wallMs << ' ' << response.elapsed_ms << ' ' << response.search_nodes << ' ' << depth << std::endl;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    if (argc != 2) {
        std::cerr << "Usage: gomoku_strength_engine MODEL.onnx\n";
        return 2;
    }

    try {
        gomoku::GomokuAI engine;
        if (!engine.init(std::filesystem::path(argv[1]).u8string())) {
            reportError(engine.last_error());
            return 1;
        }
        std::cout << std::setprecision(12);
#if defined(__VERSION__)
        std::cout << "READY " << __VERSION__ << std::endl;
#elif defined(_MSC_VER)
        std::cout << "READY MSVC " << _MSC_VER << std::endl;
#else
        std::cout << "READY unknown compiler" << std::endl;
#endif
        for (std::string line; std::getline(std::cin, line) && line != "STOP";) {
            think(engine, line);
        }
    } catch (const std::exception& error) {
        reportError(error.what());
        return 1;
    }
    return 0;
}

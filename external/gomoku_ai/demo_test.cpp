#include "gomoku_ai.h"

#include <filesystem>
#include <iostream>

int main(int argc, char* argv[])
{
    const auto model = argc > 1 ? std::filesystem::path(argv[1]).u8string() : std::string{};
    gomoku::GomokuAI engine;
    if (!engine.init(model)) {
        std::cerr << engine.last_error() << '\n';
        return 1;
    }

    gomoku::AIRequest request;
    request.board[7 * gomoku::BOARD_SIZE + 7] = static_cast<int>(gomoku::Player::BLACK);
    request.current_player = gomoku::Player::WHITE;
    request.difficulty = gomoku::Difficulty::MEDIUM;
    const auto response = engine.think(request);
    if (!response.ok) {
        std::cerr << response.error_msg << '\n';
        return 1;
    }
    const auto& [row, col] = response.best_move;
    if (row < 0 || row >= gomoku::BOARD_SIZE || col < 0 || col >= gomoku::BOARD_SIZE ||
        request.board[row * gomoku::BOARD_SIZE + col] != static_cast<int>(gomoku::Player::EMPTY)) {
        std::cerr << "The engine returned an illegal move.\n";
        return 1;
    }
    std::cout << "Move " << static_cast<char>('A' + col) << row + 1
              << ", elapsed " << response.elapsed_ms << " ms, nodes " << response.search_nodes << '\n';
}

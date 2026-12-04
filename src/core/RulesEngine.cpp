#include "core/RulesEngine.h"

#include <algorithm>

namespace game {

bool RulesEngine::inBounds(gomoku::Move move)
{
    return move.row >= 0 && move.row < gomoku::BOARD_SIZE
        && move.col >= 0 && move.col < gomoku::BOARD_SIZE;
}

int RulesEngine::index(gomoku::Move move)
{
    if (!inBounds(move)) {
        return -1;
    }
    return move.row * gomoku::BOARD_SIZE + move.col;
}

gomoku::Move RulesEngine::moveAt(int index)
{
    if (index < 0 || index >= gomoku::BOARD_CELLS) {
        return {};
    }
    return {index / gomoku::BOARD_SIZE, index % gomoku::BOARD_SIZE};
}

gomoku::Player RulesEngine::opponent(gomoku::Player player)
{
    switch (player) {
    case gomoku::Player::BLACK:
        return gomoku::Player::WHITE;
    case gomoku::Player::WHITE:
        return gomoku::Player::BLACK;
    default:
        return gomoku::Player::EMPTY;
    }
}

bool RulesEngine::isLegal(const Board& board, gomoku::Move move)
{
    const int cell = index(move);
    return cell >= 0 && board[cell] == static_cast<int>(gomoku::Player::EMPTY);
}

std::vector<gomoku::Move> RulesEngine::checkWin(const Board& board, gomoku::Move last)
{
    const int cell = index(last);
    if (cell < 0) {
        return {};
    }

    const int player = board[cell];
    if (player != static_cast<int>(gomoku::Player::BLACK)
        && player != static_cast<int>(gomoku::Player::WHITE)) {
        return {};
    }

    const auto count = [&board, last, player](int rowStep, int colStep) {
        int length = 0;
        gomoku::Move next{last.row + rowStep, last.col + colStep};
        while (inBounds(next) && board[index(next)] == player) {
            ++length;
            next.row += rowStep;
            next.col += colStep;
        }
        return length;
    };

    constexpr std::array<gomoku::Move, 4> directions{{{1, 0}, {0, 1}, {1, 1}, {1, -1}}};
    for (const auto direction : directions) {
        const int before = count(-direction.row, -direction.col);
        const int after = count(direction.row, direction.col);
        const int length = before + 1 + after;
        if (length < 5) {
            continue;
        }

        std::vector<gomoku::Move> line;
        line.reserve(static_cast<std::size_t>(length));
        for (int offset = -before; offset <= after; ++offset) {
            line.push_back({last.row + offset * direction.row, last.col + offset * direction.col});
        }
        return line;
    }
    return {};
}

bool RulesEngine::checkDraw(const Board& board)
{
    const bool full = std::all_of(board.begin(), board.end(), [](int cell) {
        return cell == static_cast<int>(gomoku::Player::BLACK)
            || cell == static_cast<int>(gomoku::Player::WHITE);
    });
    if (!full) {
        return false;
    }

    for (int index = 0; index < gomoku::BOARD_CELLS; ++index) {
        if (!checkWin(board, moveAt(index)).empty()) {
            return false;
        }
    }
    return true;
}

} // namespace game

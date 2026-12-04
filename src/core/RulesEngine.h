#pragma once

#include "gomoku_ai.h"

#include <array>
#include <vector>

namespace game {

using Board = std::array<int, gomoku::BOARD_CELLS>;

class RulesEngine {
public:
    static bool inBounds(gomoku::Move move);
    static int index(gomoku::Move move);
    static gomoku::Move moveAt(int index);
    static gomoku::Player opponent(gomoku::Player player);
    static bool isLegal(const Board& board, gomoku::Move move);
    static std::vector<gomoku::Move> checkWin(const Board& board, gomoku::Move last);
    static bool checkDraw(const Board& board);
};

} // namespace game

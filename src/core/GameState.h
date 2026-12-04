#pragma once

#include "core/RulesEngine.h"

#include <optional>

namespace game {

enum class EndReason { None, Five, Draw, Resign };

struct GameOptions {
    gomoku::Player human = gomoku::Player::BLACK;
    gomoku::Difficulty difficulty = gomoku::Difficulty::MEDIUM;
    int budgetMs = 1000;
    bool showCandidates = true;
};

struct Outcome {
    EndReason reason = EndReason::None;
    gomoku::Player winner = gomoku::Player::EMPTY;
    std::vector<gomoku::Move> line;
};

struct PlacedMove {
    gomoku::Move move;
    gomoku::Player player;
};

class GameState {
public:
    const Board& board() const { return board_; }
    const std::vector<PlacedMove>& history() const { return history_; }
    gomoku::Player currentPlayer() const { return currentPlayer_; }
    const Outcome& outcome() const { return outcome_; }
    std::optional<PlacedMove> lastMove() const;

    bool place(gomoku::Move move);
    bool resign(gomoku::Player player);
    bool canUndoHuman(gomoku::Player human) const;
    bool undoHuman(gomoku::Player human);
    void reset();

private:
    Board board_{};
    std::vector<PlacedMove> history_;
    gomoku::Player currentPlayer_ = gomoku::Player::BLACK;
    Outcome outcome_;
};

} // namespace game

#include "core/GameState.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace game {

std::optional<PlacedMove> GameState::lastMove() const
{
    if (history_.empty()) {
        return std::nullopt;
    }
    return history_.back();
}

bool GameState::place(gomoku::Move move)
{
    if (outcome_.reason != EndReason::None || !RulesEngine::isLegal(board_, move)) {
        return false;
    }

    const auto player = currentPlayer_;
    Board nextBoard = board_;
    nextBoard[RulesEngine::index(move)] = static_cast<int>(player);
    auto line = RulesEngine::checkWin(nextBoard, move);

    history_.push_back({move, player});
    board_ = nextBoard;
    currentPlayer_ = RulesEngine::opponent(player);

    if (!line.empty()) {
        outcome_ = {EndReason::Five, player, std::move(line)};
    } else if (history_.size() == board_.size() && RulesEngine::checkDraw(board_)) {
        outcome_ = {EndReason::Draw, gomoku::Player::EMPTY, {}};
    }
    return true;
}

bool GameState::resign(gomoku::Player player)
{
    const auto winner = RulesEngine::opponent(player);
    if (outcome_.reason != EndReason::None || winner == gomoku::Player::EMPTY) {
        return false;
    }
    outcome_ = {EndReason::Resign, winner, {}};
    return true;
}

bool GameState::canUndoHuman(gomoku::Player human) const
{
    return std::any_of(history_.begin(), history_.end(), [human](const PlacedMove& entry) {
        return entry.player == human;
    });
}

bool GameState::undoHuman(gomoku::Player human)
{
    const auto lastHuman = std::find_if(history_.rbegin(), history_.rend(), [human](const PlacedMove& entry) {
        return entry.player == human;
    });
    if (lastHuman == history_.rend()) {
        return false;
    }

    const auto firstRemoved = std::prev(lastHuman.base());
    for (auto entry = firstRemoved; entry != history_.end(); ++entry) {
        board_[RulesEngine::index(entry->move)] = static_cast<int>(gomoku::Player::EMPTY);
    }
    history_.erase(firstRemoved, history_.end());
    currentPlayer_ = human;
    outcome_ = {};
    return true;
}

void GameState::reset()
{
    board_.fill(static_cast<int>(gomoku::Player::EMPTY));
    history_.clear();
    currentPlayer_ = gomoku::Player::BLACK;
    outcome_ = {};
}

} // namespace game

#pragma once

#include <QString>
#include <optional>
#include <vector>

#include "core/GameState.h"

namespace game {

struct GameRecord {
    GameOptions options;
    std::vector<PlacedMove> moves;
    EndReason reason = EndReason::None;
    gomoku::Player winner = gomoku::Player::EMPTY;
};

class RecordService {
public:
    static GameRecord fromState(const GameState& state, const GameOptions& options);
    static bool save(const QString& path, const GameRecord& record, QString* error = nullptr);
    static std::optional<GameRecord> load(const QString& path, QString* error = nullptr);
    static GameState replayTo(const GameRecord& record, int moveCount);
};

} // namespace game

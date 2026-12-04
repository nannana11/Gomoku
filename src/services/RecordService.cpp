#include "services/RecordService.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>

namespace game {
namespace {

bool fail(QString* error, const QString& text)
{
    if (error) {
        *error = text;
    }
    return false;
}

bool isPlayer(gomoku::Player player)
{
    return player == gomoku::Player::BLACK || player == gomoku::Player::WHITE;
}

gomoku::Player opponentOf(gomoku::Player player)
{
    return player == gomoku::Player::BLACK ? gomoku::Player::WHITE : gomoku::Player::BLACK;
}

QString reasonName(EndReason reason)
{
    switch (reason) {
    case EndReason::None: return {};
    case EndReason::Five: return QStringLiteral("five");
    case EndReason::Draw: return QStringLiteral("draw");
    case EndReason::Resign: return QStringLiteral("resign");
    }
    return {};
}

bool validate(const GameRecord& record, QString* error)
{
    const auto difficulty = static_cast<int>(record.options.difficulty);
    if (!isPlayer(record.options.human) || difficulty < 0 || difficulty > 2 || record.options.budgetMs <= 0) {
        return fail(error, QStringLiteral("棋谱的执子、难度或思考时间无效。"));
    }
    if (record.moves.size() > gomoku::BOARD_CELLS) {
        return fail(error, QStringLiteral("棋谱的落子数量超过棋盘容量。"));
    }

    GameState state;
    for (size_t index = 0; index < record.moves.size(); ++index) {
        const PlacedMove& turn = record.moves[index];
        if (turn.player != state.currentPlayer() || !state.place(turn.move)) {
            return fail(error, QStringLiteral("第 %1 手无效，请检查轮次、坐标、占位和终局。").arg(index + 1));
        }
    }

    if (record.reason == EndReason::Resign) {
        if (record.winner != opponentOf(record.options.human) || state.outcome().reason != EndReason::None) {
            return fail(error, QStringLiteral("认输结果与人机对弈记录不一致。"));
        }
        state.resign(record.options.human);
    }
    if (state.outcome().reason != record.reason || state.outcome().winner != record.winner) {
        return fail(error, QStringLiteral("棋谱记录的结果与落子历史不一致。"));
    }
    return true;
}

std::optional<GameRecord> parse(const QJsonObject& object, QString* error)
{
    if (object.value(QStringLiteral("schemaVersion")).toInt(-1) != 1
        || object.value(QStringLiteral("boardSize")).toInt(-1) != gomoku::BOARD_SIZE
        || object.value(QStringLiteral("rules")).toString() != QStringLiteral("freestyle")
        || object.value(QStringLiteral("mode")).toString() != QStringLiteral("human_vs_ai")) {
        fail(error, QStringLiteral("棋谱版本、棋盘规格、规则或对弈模式不受支持。"));
        return std::nullopt;
    }

    const auto moves = object.value(QStringLiteral("moves"));
    const auto resultValue = object.value(QStringLiteral("result"));
    if (!moves.isArray() || !resultValue.isObject()) {
        fail(error, QStringLiteral("棋谱缺少有效的落子记录或结果。"));
        return std::nullopt;
    }

    GameRecord record;
    record.options.human = static_cast<gomoku::Player>(object.value(QStringLiteral("humanPlayer")).toInt(-1));
    record.options.difficulty = static_cast<gomoku::Difficulty>(object.value(QStringLiteral("difficulty")).toInt(-1));
    record.options.budgetMs = object.value(QStringLiteral("timeBudgetMs")).toInt(-1);
    for (const auto item : moves.toArray()) {
        if (!item.isObject() || record.moves.size() >= gomoku::BOARD_CELLS) {
            fail(error, QStringLiteral("棋谱的落子记录格式无效。"));
            return std::nullopt;
        }
        const auto move = item.toObject();
        const int row = move.value(QStringLiteral("row")).toInt(-1);
        const int col = move.value(QStringLiteral("col")).toInt(-1);
        const auto color = static_cast<gomoku::Player>(move.value(QStringLiteral("player")).toInt(-1));
        record.moves.push_back({{row, col}, color});
    }

    const auto result = resultValue.toObject();
    const auto status = result.value(QStringLiteral("status")).toString();
    const auto winner = result.value(QStringLiteral("winner"));
    const auto reason = result.value(QStringLiteral("reason"));
    if (status == QStringLiteral("finished")) {
        if (reason.toString() == QStringLiteral("five")) {
            record.reason = EndReason::Five;
        } else if (reason.toString() == QStringLiteral("draw")) {
            record.reason = EndReason::Draw;
        } else if (reason.toString() == QStringLiteral("resign")) {
            record.reason = EndReason::Resign;
        } else {
            fail(error, QStringLiteral("棋谱的终局原因无效。"));
            return std::nullopt;
        }
        if (record.reason == EndReason::Draw && !winner.isNull()) {
            fail(error, QStringLiteral("平局不能指定胜方。"));
            return std::nullopt;
        }
        if (!winner.isNull()) {
            record.winner = static_cast<gomoku::Player>(winner.toInt(-1));
        }
    } else if (status != QStringLiteral("ongoing") || !reason.isNull() || !winner.isNull()) {
        fail(error, QStringLiteral("棋谱的进行中结果格式无效。"));
        return std::nullopt;
    }

    if (!validate(record, error)) {
        return std::nullopt;
    }
    return record;
}

QJsonObject toJson(const GameRecord& record)
{
    QJsonArray moves;
    for (const auto& entry : record.moves) {
        moves.append(QJsonObject{
            {QStringLiteral("row"), entry.move.row},
            {QStringLiteral("col"), entry.move.col},
            {QStringLiteral("player"), static_cast<int>(entry.player)},
        });
    }

    const bool ongoing = record.reason == EndReason::None;
    const QJsonObject result{
        {QStringLiteral("status"), ongoing ? QStringLiteral("ongoing") : QStringLiteral("finished")},
        {QStringLiteral("winner"), isPlayer(record.winner) ? QJsonValue(static_cast<int>(record.winner)) : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("reason"), ongoing ? QJsonValue(QJsonValue::Null) : QJsonValue(reasonName(record.reason))},
    };

    return {
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("boardSize"), gomoku::BOARD_SIZE},
        {QStringLiteral("rules"), QStringLiteral("freestyle")},
        {QStringLiteral("mode"), QStringLiteral("human_vs_ai")},
        {QStringLiteral("humanPlayer"), static_cast<int>(record.options.human)},
        {QStringLiteral("difficulty"), static_cast<int>(record.options.difficulty)},
        {QStringLiteral("timeBudgetMs"), record.options.budgetMs},
        {QStringLiteral("moves"), moves},
        {QStringLiteral("result"), result},
    };
}

} // namespace

GameRecord RecordService::fromState(const GameState& state, const GameOptions& options)
{
    return {options, state.history(), state.outcome().reason, state.outcome().winner};
}

bool RecordService::save(const QString& path, const GameRecord& record, QString* error)
{
    if (!validate(record, error)) {
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return fail(error, QStringLiteral("无法写入棋谱：%1").arg(file.errorString()));
    }
    const QByteArray data = QJsonDocument(toJson(record)).toJson();
    if (file.write(data) != data.size() || !file.commit()) {
        return fail(error, QStringLiteral("保存棋谱失败：%1").arg(file.errorString()));
    }
    if (error) {
        error->clear();
    }
    return true;
}

std::optional<GameRecord> RecordService::load(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        fail(error, QStringLiteral("无法读取棋谱：%1").arg(file.errorString()));
        return std::nullopt;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        fail(error, QStringLiteral("棋谱不是有效的 JSON 对象。"));
        return std::nullopt;
    }
    auto record = parse(document.object(), error);
    if (record && error) {
        error->clear();
    }
    return record;
}

GameState RecordService::replayTo(const GameRecord& record, int moveCount)
{
    GameState state;
    const int count = std::clamp(moveCount, 0, static_cast<int>(record.moves.size()));
    for (int index = 0; index < count; ++index) {
        const PlacedMove& entry = record.moves[static_cast<size_t>(index)];
        if (entry.player != state.currentPlayer() || !state.place(entry.move)) {
            return state;
        }
    }
    if (count == static_cast<int>(record.moves.size()) && record.reason == EndReason::Resign
        && isPlayer(record.winner)) {
        state.resign(opponentOf(record.winner));
    }
    return state;
}

} // namespace game

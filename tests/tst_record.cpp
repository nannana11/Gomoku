#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "services/RecordService.h"
#include "services/SettingsService.h"

using namespace game;
using gomoku::Player;

class RecordTest final : public QObject {
    Q_OBJECT

private slots:
    void saveLoadAndReplay();
    void invalidHistoryCannotReplaceFile();
    void rejectsInvalidImportedMetadata();
    void resignationAndVictory();
    void persistsSettingsAndValidatesStoredValues();
};

void RecordTest::saveLoadAndReplay()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("对局.json"));
    GameState state;
    QVERIFY(state.place({7, 7}));
    QVERIFY(state.place({7, 8}));
    QVERIFY(state.place({6, 7}));

    GameOptions options;
    options.human = Player::WHITE;
    options.budgetMs = 1500;
    options.difficulty = gomoku::Difficulty::HARD;
    QString error;
    QVERIFY2(RecordService::save(path, RecordService::fromState(state, options), &error), qPrintable(error));
    const auto loaded = RecordService::load(path, &error);
    QVERIFY2(loaded.has_value(), qPrintable(error));
    QCOMPARE(loaded->options.human, Player::WHITE);
    QCOMPARE(loaded->options.budgetMs, 1500);
    QCOMPARE(loaded->options.difficulty, gomoku::Difficulty::HARD);
    QCOMPARE(RecordService::replayTo(*loaded, 0).history().size(), size_t(0));
    QCOMPARE(RecordService::replayTo(*loaded, 1).currentPlayer(), Player::WHITE);
    QCOMPARE(RecordService::replayTo(*loaded, 2).history().size(), size_t(2));
    QCOMPARE(RecordService::replayTo(*loaded, 3).board(), state.board());
}

void RecordTest::invalidHistoryCannotReplaceFile()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto path = folder.filePath(QStringLiteral("game.json"));
    GameRecord record;
    record.moves = {{{7, 7}, Player::BLACK}};
    QVERIFY(RecordService::save(path, record));
    record.moves.push_back({{7, 7}, Player::WHITE});
    QString error;
    QVERIFY(!RecordService::save(path, record, &error));
    QVERIFY(!error.isEmpty());
    const auto retained = RecordService::load(path, &error);
    QVERIFY2(retained.has_value(), qPrintable(error));
    QCOMPARE(retained->moves.size(), size_t(1));
}

void RecordTest::rejectsInvalidImportedMetadata()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto path = folder.filePath(QStringLiteral("invalid.json"));
    QVERIFY(RecordService::save(path, {}));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject valid = QJsonDocument::fromJson(file.readAll()).object();
    file.close();

    const QList<QPair<QString, QJsonValue>> invalid{
        {QStringLiteral("schemaVersion"), 2},
        {QStringLiteral("timeBudgetMs"), -1},
        {QStringLiteral("moves"), QJsonArray{QJsonObject{{QStringLiteral("row"), 1.5}, {QStringLiteral("col"), 2}, {QStringLiteral("player"), 1}}}},
        {QStringLiteral("moves"), QJsonArray{QJsonObject{{QStringLiteral("row"), 1}, {QStringLiteral("col"), 2}, {QStringLiteral("player"), 2}}}},
        {QStringLiteral("result"), QJsonObject{{QStringLiteral("status"), QStringLiteral("finished")}, {QStringLiteral("winner"), 1}, {QStringLiteral("reason"), QStringLiteral("five")}}},
    };
    for (const auto& pair : invalid) {
        QJsonObject changed = valid;
        changed.insert(pair.first, pair.second);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QVERIFY(file.write(QJsonDocument(changed).toJson()) > 0);
        file.close();
        QString error;
        QVERIFY(!RecordService::load(path, &error));
        QVERIFY(!error.isEmpty());
    }
}

void RecordTest::resignationAndVictory()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto path = folder.filePath(QStringLiteral("terminal.json"));
    GameState state;
    QVERIFY(state.place({7, 7}));
    QVERIFY(state.resign(Player::BLACK));
    auto record = RecordService::fromState(state, {});
    QVERIFY(RecordService::save(path, record));
    QCOMPARE(RecordService::replayTo(record, 0).outcome().reason, EndReason::None);
    QCOMPARE(RecordService::replayTo(record, 1).outcome().reason, EndReason::Resign);
    QCOMPARE(RecordService::replayTo(record, 1).outcome().winner, Player::WHITE);

    state.reset();
    for (int col = 0; col < 5; ++col) {
        QVERIFY(state.place({0, col}));
        if (col < 4) {
            QVERIFY(state.place({2, col}));
        }
    }
    record = RecordService::fromState(state, {});
    QVERIFY(RecordService::save(path, record));
    QVERIFY(RecordService::load(path));
    record.moves.push_back({{2, 4}, Player::WHITE});
    QVERIFY(!RecordService::save(path, record));
}

void RecordTest::persistsSettingsAndValidatesStoredValues()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
    QCoreApplication::setOrganizationName(QStringLiteral("GomokuTests"));
    QCoreApplication::setApplicationName(QStringLiteral("Settings"));
    const auto defaults = SettingsService::load();
    QCOMPARE(defaults.defaults.budgetMs, 1000);
    QVERIFY(defaults.defaults.showCandidates);

    AppSettings options = defaults;
    options.defaults.difficulty = gomoku::Difficulty::HARD;
    options.defaults.budgetMs = 1500;
    options.defaults.showCandidates = false;
    QVERIFY(SettingsService::save(options));
    QCOMPARE(SettingsService::load().defaults.budgetMs, 1500);
    QCOMPARE(SettingsService::load().defaults.difficulty, gomoku::Difficulty::HARD);
    QVERIFY(!SettingsService::load().defaults.showCandidates);

    QSettings raw;
    raw.setValue(QStringLiteral("game/budgetMs"), -8);
    raw.setValue(QStringLiteral("game/showCandidates"), QStringLiteral("invalid"));
    raw.sync();
    const auto repaired = SettingsService::load();
    QCOMPARE(repaired.defaults.budgetMs, defaults.defaults.budgetMs);
    QCOMPARE(repaired.defaults.showCandidates, defaults.defaults.showCandidates);
}

QTEST_GUILESS_MAIN(RecordTest)
#include "tst_record.moc"

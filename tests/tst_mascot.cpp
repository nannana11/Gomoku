#include "ai/AIService.h"
#include "core/RulesEngine.h"
#include "ui/MascotReactions.h"

#include <QSignalSpy>
#include <QtTest>

#include <memory>
#include <vector>

using game::EndReason;
using game::GameController;
using game::GameOptions;
using game::Phase;
using game::RulesEngine;
using gomoku::AIRequest;
using gomoku::AIResponse;
using gomoku::Difficulty;
using gomoku::Move;
using gomoku::Player;
using mascot::Reaction;
using mascot::Reactions;

namespace {

class ControlledService : public AIService {
public:
    void initialize(const QString&) override { emit initialized(true, {}); }
    void submit(quint64 id, AIRequest) override { latest = id; }
    void invalidate() override {}

    void answer(quint64 id, Move move)
    {
        AIResponse response;
        response.ok = true;
        response.best_move = move;
        emit responseReady(id, response);
    }

    void answer(Move move) { answer(latest, move); }

    quint64 latest = 0;
};

struct Fixture {
    Fixture() { controller.initialize({}); }

    void defeatAi(Difficulty difficulty = Difficulty::MEDIUM)
    {
        GameOptions options;
        options.difficulty = difficulty;
        controller.startGame(options);
        for (int col = 0; col < 4; ++col) {
            QVERIFY(controller.playHuman({0, col}));
            service.answer({4, col});
        }
        QVERIFY(controller.playHuman({0, 4}));
        QCOMPARE(controller.state().outcome().winner, Player::BLACK);
    }

    void draw()
    {
        std::vector<Move> black;
        std::vector<Move> white;
        for (int index = 0; index < gomoku::BOARD_CELLS; ++index) {
            const auto move = RulesEngine::moveAt(index);
            auto& side = (move.row + 2 * move.col) % 4 < 2 ? black : white;
            side.push_back(move);
        }
        QCOMPARE(black.size(), white.size() + 1);
        controller.startGame();
        for (std::size_t index = 0; index < white.size(); ++index) {
            QVERIFY(controller.playHuman(black[index]));
            service.answer(white[index]);
        }
        QVERIFY(controller.playHuman(black.back()));
        QCOMPARE(controller.state().outcome().reason, EndReason::Draw);
    }

    ControlledService service;
    GameController controller{&service};
    Reactions reactions{&controller};
};

int shown(const QSignalSpy& changes, Reaction reaction, bool animate)
{
    int count = 0;
    for (const auto& event : changes) {
        if (event.at(0).value<Reaction>() == reaction && event.at(1).toBool() == animate) {
            ++count;
        }
    }
    return count;
}

} // namespace

class MascotTest : public QObject {
    Q_OBJECT

private slots:
    void thinkingWaitsAndFastRepliesStayQuiet();
    void undoOnlyAfterSuccessAndCooldown();
    void terminalAnimationSettles();
    void outcomesFollowAiColorAndStreaks();
    void undoFinishedGameDoesNotCountItTwice();
    void hidingAndReplayCancelAnimations();
    void restartingAndDestroyingCancelPendingThinking();
};

void MascotTest::thinkingWaitsAndFastRepliesStayQuiet()
{
    Fixture fixture;
    QSignalSpy changes(&fixture.reactions, &Reactions::changed);
    QVERIFY(changes.isValid());
    fixture.controller.startGame();
    QCOMPARE(fixture.reactions.reaction(), Reaction::NewGame);
    QCOMPARE(shown(changes, Reaction::NewGame, true), 1);

    QVERIFY(fixture.controller.playHuman({7, 7}));
    fixture.service.answer({7, 8});
    QTest::qWait(260);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);

    QVERIFY(fixture.controller.playHuman({8, 7}));
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.reactions.reaction(), Reaction::Thinking, 1000);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 1);
    fixture.reactions.skip();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Thinking);
    QCOMPARE(shown(changes, Reaction::Thinking, false), 1);
    fixture.service.answer({8, 8});
    QCOMPARE(fixture.reactions.reaction(), Reaction::Idle);
}

void MascotTest::undoOnlyAfterSuccessAndCooldown()
{
    Fixture fixture;
    QSignalSpy changes(&fixture.reactions, &Reactions::changed);
    fixture.controller.startGame();
    QVERIFY(!fixture.controller.undo());
    QCOMPARE(shown(changes, Reaction::Undo, true), 0);

    QVERIFY(fixture.controller.playHuman({7, 7}));
    QVERIFY(fixture.controller.undo());
    QCOMPARE(fixture.reactions.reaction(), Reaction::Undo);
    QCOMPARE(shown(changes, Reaction::Undo, true), 1);

    QVERIFY(fixture.controller.playHuman({7, 7}));
    QVERIFY(fixture.controller.undo());
    QCOMPARE(shown(changes, Reaction::Undo, true), 1);
    QTest::qWait(1040);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);

    QVERIFY(fixture.controller.playHuman({7, 7}));
    QVERIFY(fixture.controller.undo());
    QCOMPARE(shown(changes, Reaction::Undo, true), 2);
}

void MascotTest::terminalAnimationSettles()
{
    Fixture fixture;
    QSignalSpy changes(&fixture.reactions, &Reactions::changed);
    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    QCOMPARE(shown(changes, Reaction::Lose, true), 1);
    QCOMPARE(shown(changes, Reaction::Lose, false), 0);
    QTRY_COMPARE_WITH_TIMEOUT(shown(changes, Reaction::Lose, false), 1, 4500);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);

    fixture.reactions.skip();
    QCOMPARE(shown(changes, Reaction::Lose, false), 1);
    fixture.controller.setReplayActive(true);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Idle);
    fixture.controller.setReplayActive(false);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    QCOMPARE(shown(changes, Reaction::Lose, true), 1);
    QCOMPARE(shown(changes, Reaction::Lose, false), 2);
}

void MascotTest::outcomesFollowAiColorAndStreaks()
{
    Fixture fixture;
    GameOptions options;
    options.human = Player::WHITE;
    fixture.controller.startGame(options);
    for (int col = 0; col < 4; ++col) {
        fixture.service.answer({0, col});
        QVERIFY(fixture.controller.playHuman({4, col}));
    }
    fixture.service.answer({0, 4});
    QCOMPARE(fixture.controller.state().outcome().winner, Player::BLACK);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Win);

    fixture.controller.startGame();
    QVERIFY(fixture.controller.resign());
    QCOMPARE(fixture.reactions.reaction(), Reaction::Win);
    fixture.controller.startGame();
    QVERIFY(fixture.controller.resign());
    QCOMPARE(fixture.reactions.reaction(), Reaction::WinStreak);

    fixture.draw();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Draw);
    fixture.controller.startGame();
    QVERIFY(fixture.controller.resign());
    QCOMPARE(fixture.reactions.reaction(), Reaction::Win);

    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    fixture.defeatAi(Difficulty::HARD);
    QCOMPARE(fixture.reactions.reaction(), Reaction::HardLoss);
    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::LoseStreak);
}

void MascotTest::undoFinishedGameDoesNotCountItTwice()
{
    Fixture fixture;
    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    QVERIFY(fixture.controller.undo());
    QCOMPARE(fixture.controller.state().outcome().reason, EndReason::None);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Undo);

    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::Lose);
    fixture.defeatAi();
    QCOMPARE(fixture.reactions.reaction(), Reaction::LoseStreak);
}

void MascotTest::hidingAndReplayCancelAnimations()
{
    Fixture fixture;
    QSignalSpy changes(&fixture.reactions, &Reactions::changed);
    fixture.controller.startGame();
    QVERIFY(fixture.controller.playHuman({7, 7}));
    fixture.reactions.setEnabled(false);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Idle);
    QTest::qWait(260);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);

    fixture.reactions.setEnabled(true);
    const quint64 pending = fixture.service.latest;
    fixture.controller.setReplayActive(true);
    fixture.service.answer(pending, {7, 8});
    QCOMPARE(fixture.reactions.reaction(), Reaction::Idle);
    QTest::qWait(260);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);
    fixture.controller.setReplayActive(false);
    QVERIFY(fixture.service.latest != pending);
    QTRY_COMPARE_WITH_TIMEOUT(fixture.reactions.reaction(), Reaction::Thinking, 1000);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 1);

    fixture.reactions.setEnabled(false);
    QVERIFY(fixture.controller.resign());
    QCOMPARE(fixture.reactions.reaction(), Reaction::Idle);
    QCOMPARE(shown(changes, Reaction::Win, true), 0);
    fixture.reactions.setEnabled(true);
    QCOMPARE(fixture.reactions.reaction(), Reaction::Win);
    QCOMPARE(shown(changes, Reaction::Win, true), 0);
    QCOMPARE(shown(changes, Reaction::Win, false), 1);
}

void MascotTest::restartingAndDestroyingCancelPendingThinking()
{
    ControlledService service;
    auto controller = std::make_unique<GameController>(&service);
    controller->initialize({});
    Reactions reactions(controller.get());
    QSignalSpy changes(&reactions, &Reactions::changed);
    controller->startGame();
    QVERIFY(controller->playHuman({7, 7}));
    const quint64 oldRequest = service.latest;
    controller->startGame();
    controller->startGame();
    service.answer(oldRequest, {7, 8});
    QCOMPARE(shown(changes, Reaction::NewGame, true), 3);
    QTest::qWait(260);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);

    QVERIFY(controller->playHuman({7, 7}));
    controller.reset();
    QCOMPARE(reactions.reaction(), Reaction::Idle);
    QTest::qWait(260);
    QCOMPARE(shown(changes, Reaction::Thinking, true), 0);
}

QTEST_GUILESS_MAIN(MascotTest)

#include "tst_mascot.moc"

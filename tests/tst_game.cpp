#include "ai/AIService.h"
#include "controller/GameController.h"
#include "core/GameState.h"

#include <QSignalSpy>
#include <QtTest>

#include <limits>

using game::EndReason;
using game::GameController;
using game::GameOptions;
using game::GameState;
using game::Phase;
using game::RulesEngine;
using gomoku::AIRequest;
using gomoku::AIResponse;
using gomoku::Move;
using gomoku::Player;

namespace {

class ControlledAIService : public AIService {
public:
    struct Submission {
        quint64 id;
        AIRequest request;
    };

    void initialize(const QString& path) override { modelPaths.push_back(path); }
    void submit(quint64 id, AIRequest request) override { submissions.push_back({id, request}); }
    void invalidate() override { ++invalidations; }

    std::vector<QString> modelPaths;
    std::vector<Submission> submissions;
    int invalidations = 0;
};

AIResponse legalResponse(Move move, double winRate = 0.5)
{
    AIResponse response;
    response.ok = true;
    response.best_move = move;
    response.win_rate = winRate;
    response.elapsed_ms = 17;
    response.search_nodes = 42;
    response.estimate_source = gomoku::EstimateSource::Model;
    response.candidate_source = gomoku::CandidateSource::ModelPolicy;
    return response;
}

} // namespace

class GameTest : public QObject {
    Q_OBJECT

private slots:
    void coordinatesAndLegalMoves();
    void winningDirections_data();
    void winningDirections();
    void freestylePermitsMultipleThreats_data();
    void freestylePermitsMultipleThreats();
    void fullBoard_data();
    void fullBoard();
    void undoHumanAndResignation();
    void controllerBlackAlwaysStarts();
    void controllerRecoversFromErrors();
    void controllerKeepsHintsReadOnly();
    void controllerSeparatesEstimatesAndRankings();
    void controllerRejectsStaleMoves();
};

void GameTest::coordinatesAndLegalMoves()
{
    GameState state;
    QCOMPARE(state.board().size(), std::size_t{225});
    QCOMPARE(state.currentPlayer(), Player::BLACK);
    for (int index = 0; index < gomoku::BOARD_CELLS; ++index) {
        const auto move = RulesEngine::moveAt(index);
        QCOMPARE(move.row, index / 15);
        QCOMPARE(move.col, index % 15);
        QCOMPARE(RulesEngine::index(move), index);
        QVERIFY(RulesEngine::isLegal(state.board(), move));
    }

    QCOMPARE(RulesEngine::index({7, 7}), 112);
    QCOMPARE(RulesEngine::index({14, 14}), 224);
    QCOMPARE(RulesEngine::index({-1, 7}), -1);
    QVERIFY(!RulesEngine::inBounds(RulesEngine::moveAt(225)));
    QVERIFY(!state.place({15, 2}));
    QVERIFY(!state.place({2, -1}));
    QVERIFY(state.place({0, 0}));
    QCOMPARE(state.board()[0], 1);
    QCOMPARE(state.currentPlayer(), Player::WHITE);
    QVERIFY(!state.place({0, 0}));
    QVERIFY(state.place({14, 14}));
    QCOMPARE(state.board()[224], 2);
    QVERIFY(state.lastMove().has_value());
    QCOMPARE(state.lastMove()->move.row, 14);
    QCOMPARE(state.lastMove()->move.col, 14);
    QCOMPARE(state.lastMove()->player, Player::WHITE);
}

void GameTest::winningDirections_data()
{
    QTest::addColumn<int>("row");
    QTest::addColumn<int>("col");
    QTest::addColumn<int>("rowStep");
    QTest::addColumn<int>("colStep");
    QTest::addColumn<int>("length");
    QTest::newRow("horizontal-edge") << 0 << 0 << 0 << 1 << 5;
    QTest::newRow("vertical-edge") << 0 << 0 << 1 << 0 << 5;
    QTest::newRow("diagonal") << 0 << 0 << 1 << 1 << 5;
    QTest::newRow("anti-diagonal-edge") << 0 << 14 << 1 << -1 << 5;
    QTest::newRow("overline-bridged-on-two-sides") << 3 << 4 << 0 << 1 << 6;
}

void GameTest::winningDirections()
{
    QFETCH(int, row);
    QFETCH(int, col);
    QFETCH(int, rowStep);
    QFETCH(int, colStep);
    QFETCH(int, length);

    const auto moveAt = [=](int offset) {
        return Move{row + offset * rowStep, col + offset * colStep};
    };
    GameState state;
    int whiteCol = 0;
    constexpr int finalOffset = 2;
    for (int offset = 0; offset < length; ++offset) {
        if (offset == finalOffset) {
            continue;
        }
        QVERIFY(state.place(moveAt(offset)));
        QCOMPARE(state.outcome().reason, EndReason::None);
        QVERIFY(state.place({14, whiteCol}));
        whiteCol += 2;
    }
    QVERIFY(state.place(moveAt(finalOffset)));
    QCOMPARE(state.outcome().reason, EndReason::Five);
    QCOMPARE(state.outcome().winner, Player::BLACK);
    QCOMPARE(state.outcome().line.size(), static_cast<std::size_t>(length));
    for (int offset = 0; offset < length; ++offset) {
        QCOMPARE(state.outcome().line[offset].row, moveAt(offset).row);
        QCOMPARE(state.outcome().line[offset].col, moveAt(offset).col);
    }
    QVERIFY(!state.place({13, 13}));
    QVERIFY(!state.resign(Player::BLACK));
    QVERIFY(state.undoHuman(Player::BLACK));
    QCOMPARE(state.outcome().reason, EndReason::None);
    QCOMPARE(state.currentPlayer(), Player::BLACK);
    QVERIFY(RulesEngine::isLegal(state.board(), moveAt(finalOffset)));
}

void GameTest::freestylePermitsMultipleThreats_data()
{
    QTest::addColumn<bool>("four");
    QTest::newRow("double-three") << false;
    QTest::newRow("double-four") << true;
}

void GameTest::freestylePermitsMultipleThreats()
{
    QFETCH(bool, four);
    std::vector<Move> black{{7, 6}, {7, 8}, {6, 7}, {8, 7}};
    if (four) {
        black.push_back({7, 5});
        black.push_back({5, 7});
    }

    GameState state;
    int whiteCol = 0;
    for (const auto move : black) {
        QVERIFY(state.place(move));
        QVERIFY(state.place({14, whiteCol}));
        whiteCol += 2;
    }
    QVERIFY(state.place({7, 7}));
    QCOMPARE(state.outcome().reason, EndReason::None);
    QCOMPARE(state.board()[112], 1);
}

void GameTest::fullBoard_data()
{
    QTest::addColumn<bool>("five");
    QTest::newRow("draw-without-five") << false;
    QTest::newRow("last-move-five-takes-priority") << true;
}

void GameTest::fullBoard()
{
    QFETCH(bool, five);
    const Move finalMove{0, 2};
    game::Board layout{};
    for (int index = 0; index < gomoku::BOARD_CELLS; ++index) {
        const auto move = RulesEngine::moveAt(index);
        layout[index] = (move.row + 2 * move.col) % 4 < 2 ? 1 : 2;
    }
    if (five) {
        layout[RulesEngine::index({0, 1})] = 1;
        layout[RulesEngine::index({0, 3})] = 1;
        layout[RulesEngine::index({14, 13})] = 2;
        layout[RulesEngine::index({12, 10})] = 2;
    }

    std::vector<Move> black;
    std::vector<Move> white;
    for (int index = 0; index < gomoku::BOARD_CELLS; ++index) {
        if (index != RulesEngine::index(finalMove)) {
            (layout[index] == 1 ? black : white).push_back(RulesEngine::moveAt(index));
        }
    }
    QCOMPARE(white.size(), std::size_t{112});
    QCOMPARE(black.size(), white.size());

    GameState state;
    for (std::size_t index = 0; index < white.size(); ++index) {
        QVERIFY(state.place(black[index]));
        QVERIFY(state.place(white[index]));
        QCOMPARE(state.outcome().reason, EndReason::None);
    }
    QVERIFY(state.place(finalMove));
    QCOMPARE(state.outcome().reason, five ? EndReason::Five : EndReason::Draw);
    QCOMPARE(state.outcome().winner, five ? Player::BLACK : Player::EMPTY);
    QCOMPARE(state.outcome().line.size(), five ? std::size_t{5} : std::size_t{0});
    QVERIFY(state.board() == layout);
    QCOMPARE(RulesEngine::checkDraw(state.board()), !five);
}

void GameTest::undoHumanAndResignation()
{
    GameState state;
    QVERIFY(state.place({7, 7}));
    QVERIFY(!state.canUndoHuman(Player::WHITE));
    QVERIFY(!state.undoHuman(Player::WHITE));
    QVERIFY(!state.resign(Player::EMPTY));
    QVERIFY(state.place({7, 8}));
    QVERIFY(state.place({8, 8}));
    QVERIFY(state.undoHuman(Player::WHITE));
    QCOMPARE(state.history().size(), std::size_t{1});
    QCOMPARE(state.currentPlayer(), Player::WHITE);
    QCOMPARE(state.board()[112], 1);
    QVERIFY(RulesEngine::isLegal(state.board(), {7, 8}));
    QVERIFY(RulesEngine::isLegal(state.board(), {8, 8}));
    QVERIFY(state.place({0, 0}));
    QVERIFY(state.resign(Player::WHITE));
    QCOMPARE(state.outcome().reason, EndReason::Resign);
    QCOMPARE(state.outcome().winner, Player::BLACK);
    QVERIFY(state.outcome().line.empty());
    QVERIFY(!state.place({0, 1}));
    QVERIFY(state.undoHuman(Player::WHITE));
    QCOMPARE(state.outcome().reason, EndReason::None);
    QCOMPARE(state.history().size(), std::size_t{1});
    state.reset();
    QCOMPARE(state.board()[112], 0);
    QVERIFY(state.history().empty());
    QVERIFY(!state.lastMove());
    QCOMPARE(state.currentPlayer(), Player::BLACK);
}

void GameTest::controllerBlackAlwaysStarts()
{
    ControlledAIService service;
    GameController controller(&service);
    const QSignalSpy changes(&controller, &GameController::stateChanged);
    controller.initialize(QStringLiteral("model.onnx"));
    QCOMPARE(controller.phase(), Phase::Ready);
    QVERIFY(controller.isInitializing());
    QCOMPARE(service.modelPaths.size(), std::size_t{1});

    GameOptions options;
    options.human = Player::WHITE;
    options.difficulty = gomoku::Difficulty::HARD;
    options.budgetMs = 1500;
    controller.startGame(options);
    QVERIFY(service.submissions.empty());
    QVERIFY(!controller.playHuman({7, 7}));
    emit service.initialized(true, {});
    QVERIFY(controller.engineReady());
    QCOMPARE(controller.phase(), Phase::AIThinking);
    QCOMPARE(service.submissions.size(), std::size_t{1});
    const auto opening = service.submissions.back();
    QCOMPARE(opening.request.current_player, Player::BLACK);
    QCOMPARE(opening.request.difficulty, gomoku::Difficulty::HARD);
    QCOMPARE(opening.request.time_budget_ms, 1500);
    QCOMPARE(opening.request.top_k, 3);
    QVERIFY(opening.request.board == controller.state().board());

    emit service.responseReady(opening.id, legalResponse({7, 7}, 0.6));
    QCOMPARE(controller.phase(), Phase::HumanTurn);
    QCOMPARE(controller.state().currentPlayer(), Player::WHITE);
    QCOMPARE(controller.state().board()[112], 1);
    QVERIFY(!controller.canUndo());
    QVERIFY(controller.analysis());
    QCOMPARE(*controller.analysis()->blackWinRate, 0.6);
    QCOMPARE(controller.analysis()->moveCount, 0);
    QVERIFY(controller.analysis()->revision < controller.revision());
    QVERIFY(controller.analysis()->candidates.empty());
    QCOMPARE(controller.analysis()->elapsedMs, 17);
    QCOMPARE(controller.analysis()->searchNodes, 42);

    QVERIFY(controller.playHuman({7, 8}));
    QVERIFY(!controller.analysis());
    QCOMPARE(controller.phase(), Phase::AIThinking);
    QCOMPARE(service.submissions.back().request.current_player, Player::BLACK);
    QCOMPARE(service.submissions.back().request.board[113], 2);
    QVERIFY(!controller.playHuman({8, 8}));
    QVERIFY(controller.undo());
    QCOMPARE(controller.phase(), Phase::HumanTurn);
    QCOMPARE(controller.state().history().size(), std::size_t{1});
    QVERIFY(changes.count() >= 6);
}

void GameTest::controllerRecoversFromErrors()
{
    ControlledAIService service;
    GameController controller(&service);
    controller.startGame();
    controller.initialize(QStringLiteral("engine.onnx"));
    emit service.initialized(false, QStringLiteral("model failure"));
    QVERIFY(!controller.engineReady());
    QCOMPARE(controller.statusMessage(), QStringLiteral("model failure"));
    QVERIFY(controller.canRetry());
    QVERIFY(controller.retry());
    QCOMPARE(service.modelPaths.size(), std::size_t{2});
    QCOMPARE(service.modelPaths.front(), service.modelPaths.back());
    emit service.initialized(true, {});
    QVERIFY(controller.playHuman({0, 0}));

    AIResponse failed;
    failed.error_msg = "engine failure";
    emit service.responseReady(service.submissions.back().id, failed);
    QCOMPARE(controller.phase(), Phase::Error);
    QCOMPARE(controller.statusMessage(), QStringLiteral("engine failure"));
    QCOMPARE(controller.state().history().size(), std::size_t{1});
    QVERIFY(controller.retry());

    emit service.responseReady(service.submissions.back().id, legalResponse({0, 0}));
    QCOMPARE(controller.phase(), Phase::Error);
    QCOMPARE(controller.state().history().size(), std::size_t{1});
    QVERIFY(controller.retry());

    const auto timeoutId = service.submissions.back().id;
    AIResponse timedOut;
    timedOut.failure = gomoku::AIFailure::Timeout;
    emit service.responseReady(timeoutId, timedOut);
    QCOMPARE(controller.phase(), Phase::Error);
    QCOMPARE(controller.statusMessage(), QStringLiteral("AI 思考超时，请重试"));
    QVERIFY(controller.retry());
    QVERIFY(service.submissions.back().id != timeoutId);
    emit service.responseReady(timeoutId, legalResponse({0, 2}));
    QCOMPARE(controller.phase(), Phase::AIThinking);
    QVERIFY(RulesEngine::isLegal(controller.state().board(), {0, 2}));

    emit service.responseReady(service.submissions.back().id, legalResponse({0, 1}, 0.25));
    QCOMPARE(controller.phase(), Phase::HumanTurn);
    QCOMPARE(controller.state().board()[1], 2);
    QVERIFY(controller.analysis());
    QCOMPARE(*controller.analysis()->blackWinRate, 0.75);
    QVERIFY(!controller.canRetry());
}

void GameTest::controllerKeepsHintsReadOnly()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    ControlledAIService service;
    GameController controller(&service);
    controller.initialize({});
    emit service.initialized(true, {});
    controller.startGame();
    QVERIFY(controller.requestHint());
    QVERIFY(controller.hintPending());
    QVERIFY(!controller.requestHint());
    QCOMPARE(controller.phase(), Phase::HumanTurn);
    const auto hint = service.submissions.back();
    QCOMPARE(hint.request.current_player, Player::BLACK);
    QCOMPARE(hint.request.top_k, 3);
    auto hintResponse = legalResponse({7, 7}, nan);
    hintResponse.top_moves = {{7, 7, 0.2}, {6, 6, 0.3}, {7, 7, 0.6}, {0, 1, 0.25},
                             {0, 2, 0.1}, {-1, 0, 1.0}, {0, 3, nan}, {0, 4, 1.1}};
    emit service.responseReady(hint.id, hintResponse);
    QVERIFY(!controller.hintPending());
    QVERIFY(controller.state().history().empty());
    QVERIFY(controller.analysis());
    QVERIFY(!controller.analysis()->blackWinRate);
    QVERIFY(controller.analysis()->bestMove);
    QCOMPARE(controller.analysis()->bestMove->row, 7);
    QCOMPARE(controller.analysis()->candidates.size(), std::size_t{3});
    QCOMPARE(controller.analysis()->candidates[0].prob, 0.6);
    QCOMPARE(controller.analysis()->candidates[1].prob, 0.3);
    QCOMPARE(controller.analysis()->candidates[2].prob, 0.25);
    QCOMPARE(controller.analysis()->revision, controller.revision());
    QCOMPARE(controller.analysis()->moveCount, 0);

    QVERIFY(controller.requestHint());
    const auto staleHint = service.submissions.back().id;
    QVERIFY(controller.playHuman({7, 7}));
    QVERIFY(!controller.hintPending());
    emit service.responseReady(staleHint, hintResponse);
    QCOMPARE(controller.phase(), Phase::AIThinking);
    QVERIFY(!controller.analysis());

    auto aiMove = legalResponse({7, 8}, 0.4);
    aiMove.top_moves = {{7, 8, 0.5}, {8, 8, 0.4}};
    emit service.responseReady(service.submissions.back().id, aiMove);
    QVERIFY(controller.analysis());
    QVERIFY(controller.analysis()->candidates.empty());

    QVERIFY(controller.requestHint());
    const auto canceled = service.submissions.back().id;
    controller.cancelAnalysis();
    QVERIFY(!controller.hintPending());
    emit service.responseReady(canceled, legalResponse({6, 6}));
    QVERIFY(!controller.analysis());

    GameOptions options;
    options.showCandidates = false;
    controller.startGame(options);
    QVERIFY(controller.requestHint());
    QCOMPARE(service.submissions.back().request.top_k, 0);
    emit service.responseReady(service.submissions.back().id, hintResponse);
    QVERIFY(controller.analysis());
    QVERIFY(controller.analysis()->bestMove);
    QVERIFY(controller.analysis()->candidates.empty());
}

void GameTest::controllerSeparatesEstimatesAndRankings()
{
    ControlledAIService service;
    GameController controller(&service);
    controller.initialize({});
    emit service.initialized(true, {});
    controller.startGame();
    QVERIFY(controller.playHuman({7, 7}));

    auto reply = legalResponse({7, 8}, 0.25);
    reply.top_moves = {{7, 8, 0.1}, {8, 8, 0.4}};
    emit service.responseReady(service.submissions.back().id, reply);
    QVERIFY(controller.analysis());
    const auto& historical = *controller.analysis();
    QCOMPARE(historical.estimateSource, gomoku::EstimateSource::Model);
    QCOMPARE(historical.evaluatedPlayer, Player::WHITE);
    QCOMPARE(*historical.blackWinRate, 0.75);
    QCOMPARE(historical.moveCount, 1);
    QVERIFY(historical.revision < controller.revision());
    QVERIFY(historical.bestMove && historical.modelTopMove);
    QCOMPARE(RulesEngine::index(*historical.bestMove), RulesEngine::index({7, 8}));
    QCOMPARE(RulesEngine::index(*historical.modelTopMove), RulesEngine::index({8, 8}));
    QVERIFY(historical.candidates.empty());

    QVERIFY(controller.requestHint());
    auto hint = legalResponse({6, 6}, 0.9);
    hint.estimate_source = gomoku::EstimateSource::Unavailable;
    hint.candidate_source = gomoku::CandidateSource::AlphaBetaOrder;
    hint.search_trend = gomoku::SearchTrend::Disadvantage;
    hint.completed_depth = 2;
    hint.top_moves = {{6, 6, 0.1}, {6, 8, 0.7}};
    emit service.responseReady(service.submissions.back().id, hint);
    QVERIFY(controller.analysis());
    const auto& current = *controller.analysis();
    QVERIFY(!current.blackWinRate);
    QVERIFY(!current.modelTopMove);
    QCOMPARE(current.evaluatedPlayer, Player::BLACK);
    QCOMPARE(current.searchTrend, gomoku::SearchTrend::Disadvantage);
    QCOMPARE(current.completedDepth, 2);
    QCOMPARE(current.candidates.size(), std::size_t{2});
    QCOMPARE(current.candidates.front().col, 6);
    QCOMPARE(current.moveCount, 2);
    QCOMPARE(current.revision, controller.revision());
}

void GameTest::controllerRejectsStaleMoves()
{
    ControlledAIService service;
    GameController controller(&service);
    controller.initialize({});
    emit service.initialized(true, {});
    controller.startGame();
    QVERIFY(controller.playHuman({7, 7}));
    const auto undone = service.submissions.back().id;
    QVERIFY(controller.undo());
    emit service.responseReady(undone, legalResponse({0, 0}));
    QVERIFY(controller.state().history().empty());
    QCOMPARE(controller.phase(), Phase::HumanTurn);

    QVERIFY(controller.playHuman({7, 8}));
    const auto paused = service.submissions.back().id;
    controller.setReplayActive(true);
    QCOMPARE(controller.phase(), Phase::Replay);
    QVERIFY(!controller.playHuman({8, 8}));
    QVERIFY(!controller.undo());
    emit service.responseReady(paused, legalResponse({0, 0}));
    QCOMPARE(controller.state().history().size(), std::size_t{1});
    controller.setReplayActive(false);
    QCOMPARE(controller.phase(), Phase::AIThinking);
    const auto resigned = service.submissions.back().id;
    QVERIFY(paused != resigned);
    emit service.responseReady(paused, legalResponse({0, 0}));
    QVERIFY(controller.resign());
    emit service.responseReady(resigned, legalResponse({0, 0}));
    QCOMPARE(controller.phase(), Phase::Finished);
    QCOMPARE(controller.state().outcome().reason, EndReason::Resign);
    QCOMPARE(controller.state().outcome().winner, Player::WHITE);
    QCOMPARE(controller.state().history().size(), std::size_t{1});
    QVERIFY(controller.undo());
    QCOMPARE(controller.phase(), Phase::HumanTurn);
    QVERIFY(controller.state().history().empty());

    GameOptions white;
    white.human = Player::WHITE;
    controller.startGame(white);
    const auto restarted = service.submissions.back().id;
    controller.startGame();
    emit service.responseReady(restarted, legalResponse({0, 0}));
    QCOMPARE(controller.phase(), Phase::HumanTurn);
    QVERIFY(controller.state().history().empty());
    QVERIFY(service.invalidations >= 6);
}

QTEST_GUILESS_MAIN(GameTest)
#include "tst_game.moc"

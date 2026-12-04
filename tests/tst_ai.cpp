#include "ai/AIService.h"

#include <QSignalSpy>
#include <QtTest>

#include <cmath>
#include <set>

namespace {

int indexOf(gomoku::Move move)
{
    return gomoku::BOARD_SIZE * move.row + move.col;
}

bool legal(const gomoku::AIRequest& request, gomoku::Move move)
{
    return move.row >= 0 && move.row < gomoku::BOARD_SIZE &&
           move.col >= 0 && move.col < gomoku::BOARD_SIZE && request.board[indexOf(move)] == 0;
}

} // namespace

class AITest : public QObject {
    Q_OBJECT

private slots:
    void mockContract()
    {
        gomoku::GomokuAI engine;
        gomoku::AIRequest request;
        QVERIFY(!engine.think(request).ok);
        QVERIFY(engine.init({}));

        for (auto mode : {gomoku::Difficulty::EASY, gomoku::Difficulty::MEDIUM, gomoku::Difficulty::HARD}) {
            request.difficulty = mode;
            request.top_k = gomoku::BOARD_CELLS;
            const auto response = engine.think(request);
            QVERIFY(response.ok);
            QCOMPARE(response.best_move.row, 7);
            QCOMPARE(response.best_move.col, 7);
            QCOMPARE(response.search_nodes, 1);
            QCOMPARE(response.win_rate, 0.5);
            QCOMPARE(response.top_moves.size(), static_cast<std::size_t>(gomoku::BOARD_CELLS));
            std::set<int> coordinates;
            double previous = 1.0;
            double total = 0.0;
            for (const auto& move : response.top_moves) {
                const gomoku::Move point{move.row, move.col};
                QVERIFY(legal(request, point));
                QVERIFY(coordinates.insert(indexOf(point)).second);
                QVERIFY(move.prob >= 0.0 && move.prob <= previous);
                previous = move.prob;
                total += move.prob;
            }
            QVERIFY(std::abs(total - 1.0) < 1e-10);

            request.top_k = 3;
            const auto shortlist = engine.think(request).top_moves;
            QCOMPARE(shortlist.size(), std::size_t{3});
            QCOMPARE(shortlist.front().prob, response.top_moves.front().prob);
        }

        request.top_k = 0;
        QVERIFY(engine.think(request).top_moves.empty());
        request.current_player = gomoku::Player::EMPTY;
        QVERIFY(!engine.think(request).ok);
        request.current_player = gomoku::Player::BLACK;
        request.board[0] = -1;
        QVERIFY(!engine.think(request).ok);
        request.board.fill(1);
        QVERIFY(!engine.think(request).ok);
        request.board.fill(0);
        request.time_budget_ms = 0;
        QVERIFY(!engine.think(request).ok);
    }

    void winsBeforeBlockingAndRejectsEndedBoard()
    {
        gomoku::GomokuAI engine;
        QVERIFY(engine.init({}));
        gomoku::AIRequest request;
        for (int col = 0; col < 4; ++col) {
            request.board[indexOf({5, col})] = static_cast<int>(gomoku::Player::BLACK);
            request.board[indexOf({11, col})] = static_cast<int>(gomoku::Player::WHITE);
        }
        const auto win = engine.think(request);
        QVERIFY(win.ok);
        QCOMPARE(win.best_move.row, 5);
        QCOMPARE(win.best_move.col, 4);
        request.board[indexOf(win.best_move)] = static_cast<int>(gomoku::Player::BLACK);
        QVERIFY(!engine.think(request).ok);

        for (int col = 0; col < 5; ++col) {
            request.board[indexOf({5, col})] = 0;
        }
        const auto block = engine.think(request);
        QVERIFY(block.ok);
        QCOMPARE(block.best_move.row, 11);
        QCOMPARE(block.best_move.col, 4);
    }

    void keepsOnlyLatestQueuedRequest()
    {
        AIService service;
        QSignalSpy initialization(&service, &AIService::initialized);
        QSignalSpy replies(&service, &AIService::responseReady);
        service.initialize({});
        QTRY_COMPARE(initialization.count(), 1);
        QVERIFY(initialization.at(0).at(0).toBool());

        gomoku::AIRequest request;
        service.submit(1, request);
        service.submit(2, request);
        request.board[indexOf({7, 7})] = static_cast<int>(gomoku::Player::BLACK);
        request.current_player = gomoku::Player::WHITE;
        service.submit(3, request);

        QTRY_COMPARE(replies.count(), 2);
        QCOMPARE(replies.at(0).at(0).toULongLong(), quint64{1});
        QCOMPARE(replies.at(1).at(0).toULongLong(), quint64{3});
        const auto result = replies.at(1).at(1).value<gomoku::AIResponse>();
        QVERIFY(result.ok);
        QVERIFY(legal(request, result.best_move));
    }

    void suppressesInvalidatedRequestAndAcceptsNext()
    {
        AIService service;
        QSignalSpy initialization(&service, &AIService::initialized);
        QSignalSpy replies(&service, &AIService::responseReady);
        QSignalSpy timeouts(&service, &AIService::requestTimedOut);
        service.initialize({});
        QTRY_COMPARE(initialization.count(), 1);

        const gomoku::AIRequest request;
        service.submit(10, request);
        service.submit(11, request);
        service.invalidate();
        service.submit(12, request);
        QTRY_COMPARE(replies.count(), 1);
        QCOMPARE(replies.at(0).at(0).toULongLong(), quint64{12});
        QVERIFY(replies.at(0).at(1).value<gomoku::AIResponse>().ok);
        QVERIFY(timeouts.isEmpty());
    }
};

QTEST_GUILESS_MAIN(AITest)

#include "tst_ai.moc"

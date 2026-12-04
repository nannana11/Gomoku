#include "ai/AIService.h"

#include <QSignalSpy>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace {

std::atomic<int> activeCalls{0};
std::atomic<int> peakCalls{0};
std::atomic<bool> slowFinished{false};

struct CountCall {
    CountCall()
    {
        const int calls = ++activeCalls;
        int previous = peakCalls.load();
        while (calls > previous && !peakCalls.compare_exchange_weak(previous, calls)) {
        }
    }

    ~CountCall()
    {
        --activeCalls;
    }
};

} // namespace

namespace gomoku {

// This engine is linked exclusively into the asynchronous fault-injection test.
struct GomokuAI::Impl {
    std::string error;
};

GomokuAI::~GomokuAI()
{
    delete impl_;
}

bool GomokuAI::init(const std::string& path)
{
    if (!impl_) {
        impl_ = new Impl;
    }
    impl_->error = path == "available-model" ? "" : "test model missing";
    return impl_->error.empty();
}

std::string GomokuAI::last_error() const
{
    return impl_ ? impl_->error : "";
}

AIResponse GomokuAI::think(const AIRequest& request) const
{
    const CountCall track;
    if (request.time_budget_ms == 100) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        slowFinished = true;
    }
    if (request.board[0] == -1) {
        throw std::runtime_error("test inference fault");
    }
    AIResponse result;
    result.ok = true;
    result.best_move = {7, 7};
    result.search_nodes = 1;
    return result;
}

} // namespace gomoku

class AIServiceTimeoutTest : public QObject {
    Q_OBJECT

private slots:
    void slowInferenceTimesOutWithoutBlockingAndKeepsWorkerSerial()
    {
        AIService service;
        QSignalSpy initialization(&service, &AIService::initialized);
        QSignalSpy timeouts(&service, &AIService::requestTimedOut);
        QSignalSpy replies(&service, &AIService::responseReady);
        service.initialize(QStringLiteral("available-model"));
        QTRY_COMPARE(initialization.count(), 1);
        QVERIFY(initialization.at(0).at(0).toBool());

        int heartbeats = 0;
        QTimer timer;
        connect(&timer, &QTimer::timeout, this, [&heartbeats] { ++heartbeats; });
        timer.start(10);

        gomoku::AIRequest slow;
        slow.time_budget_ms = 100;
        service.submit(21, slow);
        service.submit(22, {});

        QTRY_COMPARE_WITH_TIMEOUT(timeouts.count(), 1, 800);
        QCOMPARE(timeouts.at(0).at(0).toULongLong(), quint64{21});
        QVERIFY(heartbeats > 0);
        QVERIFY(!slowFinished.load());
        QVERIFY(replies.isEmpty());

        QTRY_COMPARE_WITH_TIMEOUT(replies.count(), 1, 2500);
        QCOMPARE(replies.at(0).at(0).toULongLong(), quint64{22});
        QVERIFY(replies.at(0).at(1).value<gomoku::AIResponse>().ok);
        QCOMPARE(timeouts.count(), 1);
        QCOMPARE(peakCalls.load(), 1);
    }

    void recoversFromInitializationErrorAndCapturesEngineException()
    {
        AIService service;
        QSignalSpy initialization(&service, &AIService::initialized);
        QSignalSpy replies(&service, &AIService::responseReady);
        service.initialize(QStringLiteral("missing-model"));
        QTRY_COMPARE(initialization.count(), 1);
        QVERIFY(!initialization.at(0).at(0).toBool());
        QCOMPARE(initialization.at(0).at(1).toString(), QStringLiteral("test model missing"));

        service.initialize(QStringLiteral("available-model"));
        QTRY_COMPARE(initialization.count(), 2);
        QVERIFY(initialization.at(1).at(0).toBool());
        gomoku::AIRequest bad;
        bad.board[0] = -1;
        service.submit(11, bad);
        QTRY_COMPARE(replies.count(), 1);
        const auto error = replies.at(0).at(1).value<gomoku::AIResponse>();
        QVERIFY(!error.ok);
        QCOMPARE(error.error_msg, std::string("test inference fault"));

        service.submit(12, {});
        QTRY_COMPARE(replies.count(), 2);
        QVERIFY(replies.at(1).at(1).value<gomoku::AIResponse>().ok);
    }
};

QTEST_GUILESS_MAIN(AIServiceTimeoutTest)

#include "tst_ai_timeout.moc"

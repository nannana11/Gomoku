#include "AIService.h"

#include <QDebug>
#include <QElapsedTimer>

#include <algorithm>
#include <exception>
#include <limits>
#include <memory>
#include <utility>

class AIWorker final : public QObject {
    Q_OBJECT

public:
    void initialize(const QString& modelPath)
    {
        if (engine_) {
            emit initialized(true, {});
            return;
        }
        try {
            auto engine = std::make_unique<gomoku::GomokuAI>();
            if (!engine->init(modelPath.toUtf8().toStdString())) {
                const QString detail = QString::fromStdString(engine->last_error());
                emit initialized(false, detail.isEmpty() ? tr("无法加载 AI 引擎。") : detail);
                return;
            }
            engine_ = std::move(engine);
            emit initialized(true, {});
        } catch (const std::exception& exception) {
            emit initialized(false, QString::fromUtf8(exception.what()));
        } catch (...) {
            emit initialized(false, tr("AI 引擎初始化时发生未知错误。"));
        }
    }

    void think(quint64 requestId, const gomoku::AIRequest& request)
    {
        QElapsedTimer timer;
        timer.start();
        gomoku::AIResponse response;
        try {
            if (request.cancel && request.cancel->load(std::memory_order_relaxed)) {
                response.failure = gomoku::AIFailure::Cancelled;
                response.error_msg = tr("AI 请求已取消。").toStdString();
            } else if (engine_) {
                response = engine_->think(request);
            } else {
                response.failure = gomoku::AIFailure::Model;
                response.error_msg = tr("AI 引擎尚未初始化。").toStdString();
            }
        } catch (const std::exception& exception) {
            response.failure = gomoku::AIFailure::Model;
            response.error_msg = exception.what();
        } catch (...) {
            response.failure = gomoku::AIFailure::Model;
            response.error_msg = tr("AI 推理时发生未知错误。").toStdString();
        }
        emit finished(requestId, std::move(response), timer.elapsed());
    }

signals:
    void initialized(bool ok, QString error);
    void finished(quint64 requestId, gomoku::AIResponse response, qint64 durationMs);

private:
    std::unique_ptr<gomoku::GomokuAI> engine_;
};

AIService::AIService(QObject* parent)
    : QObject(parent), worker_(new AIWorker)
{
    qRegisterMetaType<gomoku::AIResponse>();
    worker_->moveToThread(&workerThread_);
    connect(&workerThread_, &QThread::finished, worker_, &QObject::deleteLater);
    connect(worker_, &AIWorker::initialized, this, &AIService::completeInitialization, Qt::QueuedConnection);
    connect(worker_, &AIWorker::finished, this, &AIService::completeRequest, Qt::QueuedConnection);
    watchdog_.setSingleShot(true);
    watchdog_.setTimerType(Qt::PreciseTimer);
    connect(&watchdog_, &QTimer::timeout, this, &AIService::expireRequest);
    workerThread_.start();
}

AIService::~AIService()
{
    invalidate();
    workerThread_.quit();
    if (!workerThread_.wait(3000)) {
        // Keep the worker and its engine alive if a runtime call has not returned.
        qWarning("AI worker is still exiting after the cancellation grace period.");
        workerThread_.wait();
    }
}

void AIService::initialize(const QString& modelPath)
{
    if (ready_) {
        QMetaObject::invokeMethod(this, [this] { emit initialized(true, {}); }, Qt::QueuedConnection);
        return;
    }
    if (initializing_) {
        return;
    }
    initializing_ = true;
    QMetaObject::invokeMethod(worker_, [worker = worker_, modelPath] { worker->initialize(modelPath); }, Qt::QueuedConnection);
}

void AIService::submit(quint64 requestId, gomoku::AIRequest request)
{
    pending_ = PendingRequest{requestId, std::move(request)};
    dispatchNext();
}

void AIService::invalidate()
{
    pending_.reset();
    cancelActive();
}

void AIService::cancelActive()
{
    watchdog_.stop();
    if (active_) {
        active_->deliverable = false;
        active_->cancel->store(true, std::memory_order_relaxed);
    }
}

void AIService::dispatchNext()
{
    if (!ready_ || active_ || !pending_) {
        return;
    }
    auto task = std::move(*pending_);
    pending_.reset();
    constexpr int schedulingAllowanceMs = 120;
    const int budget = std::clamp(task.request.time_budget_ms, 1, std::numeric_limits<int>::max() - schedulingAllowanceMs);
    auto cancel = std::make_shared<std::atomic_bool>(false);
    task.request.cancel = cancel;
    active_ = ActiveRequest{task.id, budget + schedulingAllowanceMs, std::move(cancel)};
    watchdog_.start(active_->timeoutMs);
    QMetaObject::invokeMethod(worker_, [worker = worker_, task = std::move(task)] {
        worker->think(task.id, task.request);
    }, Qt::QueuedConnection);
}

void AIService::completeInitialization(bool ok, const QString& error)
{
    initializing_ = false;
    ready_ = ok;
    if (!ok) {
        pending_.reset();
    }
    emit initialized(ok, error);
    dispatchNext();
}

void AIService::completeRequest(quint64 requestId, gomoku::AIResponse response, qint64 durationMs)
{
    if (!active_ || active_->id != requestId) {
        return;
    }
    auto completed = *active_;
    active_.reset();
    watchdog_.stop();
    if (completed.deliverable) {
        if (durationMs > completed.timeoutMs) {
            emit requestTimedOut(requestId);
        } else {
            emit responseReady(requestId, std::move(response));
        }
    }
    dispatchNext();
}

void AIService::expireRequest()
{
    if (!active_ || !active_->deliverable) {
        return;
    }
    const auto requestId = active_->id;
    cancelActive();
    emit requestTimedOut(requestId);
}

#include "AIService.moc"

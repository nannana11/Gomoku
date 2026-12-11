#pragma once

#include "gomoku_ai.h"

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <memory>
#include <optional>

Q_DECLARE_METATYPE(gomoku::AIResponse)

class AIWorker;

class AIService : public QObject {
    Q_OBJECT

public:
    explicit AIService(QObject* parent = nullptr);
    ~AIService() override;

    virtual void initialize(const QString& modelPath);
    virtual void submit(quint64 requestId, gomoku::AIRequest request);
    virtual void invalidate();

signals:
    void initialized(bool ok, QString error);
    void responseReady(quint64 requestId, gomoku::AIResponse response);
    void requestTimedOut(quint64 requestId);

private:
    struct PendingRequest {
        quint64 id;
        gomoku::AIRequest request;
    };

    struct ActiveRequest {
        quint64 id;
        int timeoutMs;
        std::shared_ptr<std::atomic_bool> cancel;
        bool deliverable = true;
    };

    void dispatchNext();
    void completeInitialization(bool ok, const QString& error);
    void completeRequest(quint64 requestId, gomoku::AIResponse response, qint64 durationMs);
    void cancelActive();
    void expireRequest();

    QThread workerThread_;
    AIWorker* worker_;
    QTimer watchdog_;
    std::optional<PendingRequest> pending_;
    std::optional<ActiveRequest> active_;
    bool initializing_ = false;
    bool ready_ = false;
};

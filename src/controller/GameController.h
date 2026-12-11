#pragma once

#include "core/GameState.h"

#include <QObject>
#include <QString>

class AIService;

namespace game {

enum class Phase { Ready, HumanTurn, AIThinking, Finished, Error, Replay };

struct Analysis {
    std::optional<double> blackWinRate;
    std::optional<gomoku::Move> bestMove;
    std::optional<gomoku::Move> modelTopMove;
    std::vector<gomoku::CandidateMove> candidates;
    gomoku::Player evaluatedPlayer = gomoku::Player::EMPTY;
    gomoku::EstimateSource estimateSource = gomoku::EstimateSource::Unavailable;
    gomoku::CandidateSource candidateSource = gomoku::CandidateSource::HeuristicOrder;
    gomoku::SearchTrend searchTrend = gomoku::SearchTrend::None;
    int elapsedMs = 0;
    int searchNodes = 0;
    int completedDepth = 0;
    int moveCount = 0;
    quint64 revision = 0;
};

class GameController : public QObject {
    Q_OBJECT

public:
    explicit GameController(AIService* service, QObject* parent = nullptr);

    void initialize(const QString& modelPath);
    void startGame(GameOptions options = {});
    bool playHuman(gomoku::Move move);
    bool undo();
    bool resign();
    bool requestHint();
    bool retry();
    void cancelAnalysis();
    void setReplayActive(bool active);

    const GameState& state() const { return state_; }
    const GameOptions& options() const { return options_; }
    Phase phase() const;
    const std::optional<Analysis>& analysis() const { return analysis_; }
    QString statusMessage() const;
    bool engineReady() const { return engineReady_; }
    bool isInitializing() const { return initializing_; }
    bool hintPending() const;
    bool canUndo() const;
    bool canHint() const;
    bool canResign() const;
    bool canRetry() const;
    quint64 gameId() const { return gameId_; }
    quint64 revision() const { return revision_; }

signals:
    void stateChanged();

private:
    enum class Purpose { Move, Hint };

    struct RequestContext {
        quint64 gameId;
        quint64 revision;
        quint64 requestId;
        Purpose purpose;
        gomoku::Player player;
        int topK;
    };

    void onInitialized(bool success, const QString& error);
    void onResponse(quint64 requestId, const gomoku::AIResponse& response);
    void onTimeout(quint64 requestId);
    void advanceTurn();
    void submit(Purpose purpose);
    void invalidatePending();
    void invalidatePosition();
    std::optional<RequestContext> takeCurrentRequest(quint64 requestId);
    Analysis readAnalysis(const RequestContext& context, const gomoku::AIResponse& response) const;

    AIService* service_;
    GameState state_;
    GameOptions options_;
    std::optional<Analysis> analysis_;
    std::optional<RequestContext> pending_;
    std::optional<QString> modelPath_;
    QString engineError_;
    QString actionError_;
    quint64 gameId_ = 0;
    quint64 revision_ = 0;
    quint64 lastRequestId_ = 0;
    bool gameActive_ = false;
    bool engineReady_ = false;
    bool initializing_ = false;
    bool replaying_ = false;
};

} // namespace game

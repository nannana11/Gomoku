#include "controller/GameController.h"

#include "ai/AIService.h"

#include <QDebug>

#include <algorithm>
#include <cmath>

namespace game {

namespace {

bool isUnitValue(double value)
{
    return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

} // namespace

GameController::GameController(AIService* service, QObject* parent)
    : QObject(parent), service_(service)
{
    Q_ASSERT(service_);
    connect(service_, &AIService::initialized, this, &GameController::onInitialized);
    connect(service_, &AIService::responseReady, this, &GameController::onResponse);
    connect(service_, &AIService::requestTimedOut, this, &GameController::onTimeout);
}

void GameController::initialize(const QString& modelPath)
{
    if (engineReady_ || initializing_) {
        return;
    }

    modelPath_ = modelPath;
    engineError_.clear();
    initializing_ = true;
    service_->initialize(modelPath);
    emit stateChanged();
}

void GameController::startGame(GameOptions options)
{
    const GameOptions defaults;
    if (RulesEngine::opponent(options.human) == gomoku::Player::EMPTY) {
        options.human = defaults.human;
    }
    switch (options.difficulty) {
    case gomoku::Difficulty::EASY:
    case gomoku::Difficulty::MEDIUM:
    case gomoku::Difficulty::HARD:
        break;
    default:
        options.difficulty = defaults.difficulty;
        break;
    }
    if (options.budgetMs <= 0) {
        options.budgetMs = defaults.budgetMs;
    }

    ++gameId_;
    state_.reset();
    options_ = options;
    gameActive_ = true;
    replaying_ = false;
    invalidatePosition();
    advanceTurn();
    emit stateChanged();
}

bool GameController::playHuman(gomoku::Move move)
{
    if (phase() != Phase::HumanTurn || !state_.place(move)) {
        return false;
    }

    invalidatePosition();
    advanceTurn();
    emit stateChanged();
    return true;
}

bool GameController::undo()
{
    if (!canUndo() || !state_.undoHuman(options_.human)) {
        return false;
    }

    invalidatePosition();
    advanceTurn();
    emit stateChanged();
    return true;
}

bool GameController::resign()
{
    if (!canResign() || !state_.resign(options_.human)) {
        return false;
    }

    invalidatePosition();
    emit stateChanged();
    return true;
}

bool GameController::requestHint()
{
    if (!canHint()) {
        return false;
    }

    actionError_.clear();
    analysis_.reset();
    submit(Purpose::Hint);
    emit stateChanged();
    return true;
}

bool GameController::retry()
{
    if (!canRetry()) {
        return false;
    }

    if (!engineReady_ && modelPath_) {
        initialize(*modelPath_);
    } else {
        actionError_.clear();
        advanceTurn();
        emit stateChanged();
    }
    return true;
}

void GameController::cancelAnalysis()
{
    if (!hintPending() && !analysis_) {
        return;
    }

    if (hintPending()) {
        invalidatePending();
    }
    analysis_.reset();
    emit stateChanged();
}

void GameController::setReplayActive(bool active)
{
    if (active == replaying_) {
        return;
    }

    replaying_ = active;
    invalidatePending();
    analysis_.reset();
    advanceTurn();
    emit stateChanged();
}

Phase GameController::phase() const
{
    if (replaying_) {
        return Phase::Replay;
    }
    if (!gameActive_) {
        return Phase::Ready;
    }
    if (state_.outcome().reason != EndReason::None) {
        return Phase::Finished;
    }
    if (state_.currentPlayer() == options_.human) {
        return Phase::HumanTurn;
    }
    if (pending_) {
        return Phase::AIThinking;
    }
    return initializing_ ? Phase::Ready : Phase::Error;
}

QString GameController::statusMessage() const
{
    const auto currentPhase = phase();
    if (currentPhase == Phase::Replay) {
        return tr("棋谱复盘中");
    }
    if (!actionError_.isEmpty()) {
        return actionError_;
    }
    if (!engineError_.isEmpty()) {
        return engineError_;
    }
    if (initializing_) {
        return tr("正在加载 AI 引擎…");
    }
    if (hintPending()) {
        return tr("AI 正在分析提示…");
    }

    switch (currentPhase) {
    case Phase::Ready:
        return tr("等待开始对局");
    case Phase::HumanTurn:
        return tr("轮到你落子");
    case Phase::AIThinking:
        return tr("AI 正在思考…");
    case Phase::Finished:
        return tr("对局已结束");
    case Phase::Error:
        return tr("AI 引擎尚未初始化");
    case Phase::Replay:
        break;
    }
    return {};
}

bool GameController::hintPending() const
{
    return pending_ && pending_->purpose == Purpose::Hint;
}

bool GameController::canUndo() const
{
    return gameActive_ && !replaying_ && state_.canUndoHuman(options_.human);
}

bool GameController::canHint() const
{
    return engineReady_ && !pending_ && phase() == Phase::HumanTurn;
}

bool GameController::canResign() const
{
    return gameActive_ && !replaying_ && state_.outcome().reason == EndReason::None;
}

bool GameController::canRetry() const
{
    if (replaying_ || initializing_ || phase() == Phase::Finished) {
        return false;
    }
    if (!engineReady_) {
        return modelPath_ && !engineError_.isEmpty();
    }
    return phase() == Phase::Error;
}

void GameController::onInitialized(bool success, const QString& error)
{
    if (!initializing_) {
        return;
    }

    initializing_ = false;
    engineReady_ = success;
    engineError_ = success ? QString{} : (error.isEmpty() ? tr("AI 引擎加载失败") : error);
    advanceTurn();
    emit stateChanged();
}

void GameController::onResponse(quint64 requestId, const gomoku::AIResponse& response)
{
    if (!response.ok && response.failure == gomoku::AIFailure::Timeout) {
        onTimeout(requestId);
        return;
    }
    const auto context = takeCurrentRequest(requestId);
    if (!context) {
        return;
    }

    if (!response.ok) {
        actionError_ = response.error_msg.empty()
            ? tr("AI 未能返回落子") : QString::fromStdString(response.error_msg);
    } else if (!RulesEngine::isLegal(state_.board(), response.best_move)) {
        actionError_ = tr("AI 返回了越界或已占用的落子");
    } else {
        analysis_ = readAnalysis(*context, response);
        if (context->purpose == Purpose::Move) {
            state_.place(response.best_move);
            ++revision_;
        }
    }
    emit stateChanged();
}

void GameController::onTimeout(quint64 requestId)
{
    const auto context = takeCurrentRequest(requestId);
    if (!context) {
        return;
    }
    actionError_ = context->purpose == Purpose::Hint ? tr("AI 提示超时，请重试") : tr("AI 思考超时，请重试");
    emit stateChanged();
}

void GameController::advanceTurn()
{
    if (canResign() && engineReady_ && !pending_ && actionError_.isEmpty()
        && state_.currentPlayer() != options_.human) {
        submit(Purpose::Move);
    }
}

void GameController::submit(Purpose purpose)
{
    gomoku::AIRequest request;
    request.board = state_.board();
    request.current_player = state_.currentPlayer();
    request.difficulty = options_.difficulty;
    request.time_budget_ms = options_.budgetMs;
    request.top_k = options_.showCandidates ? 3 : 0;
    const quint64 requestId = ++lastRequestId_;
    pending_ = RequestContext{gameId_, revision_, requestId, purpose, request.current_player, request.top_k};
    service_->submit(requestId, request);
}

void GameController::invalidatePending()
{
    pending_.reset();
    service_->invalidate();
}

void GameController::invalidatePosition()
{
    ++revision_;
    actionError_.clear();
    analysis_.reset();
    invalidatePending();
}

std::optional<GameController::RequestContext> GameController::takeCurrentRequest(quint64 requestId)
{
    if (!pending_ || pending_->requestId != requestId) {
        return std::nullopt;
    }

    const auto context = *pending_;
    pending_.reset();
    if (context.gameId != gameId_ || context.revision != revision_
        || context.player != state_.currentPlayer() || !canResign()) {
        return std::nullopt;
    }

    const auto expected = context.player == options_.human ? Purpose::Hint : Purpose::Move;
    if (context.purpose != expected) {
        return std::nullopt;
    }
    return context;
}

Analysis GameController::readAnalysis(const RequestContext& context, const gomoku::AIResponse& response) const
{
    Analysis analysis;
    analysis.moveCount = static_cast<int>(state_.history().size());
    analysis.revision = context.revision;
    analysis.elapsedMs = response.elapsed_ms;
    analysis.searchNodes = response.search_nodes;
    analysis.completedDepth = response.completed_depth;
    analysis.bestMove = response.best_move;
    analysis.evaluatedPlayer = context.player;
    analysis.estimateSource = response.estimate_source;
    analysis.candidateSource = response.candidate_source;
    analysis.searchTrend = response.search_trend;
    const bool hasEstimate = analysis.estimateSource == gomoku::EstimateSource::Model
        || analysis.estimateSource == gomoku::EstimateSource::Tactical;
    if (hasEstimate) {
        if (isUnitValue(response.win_rate)) {
            analysis.blackWinRate = context.player == gomoku::Player::BLACK ? response.win_rate : 1.0 - response.win_rate;
        } else {
            analysis.estimateSource = gomoku::EstimateSource::Unavailable;
            qWarning() << "Ignoring invalid AI win-rate estimate for request" << context.requestId;
        }
    }

    const bool modelPolicy = analysis.candidateSource == gomoku::CandidateSource::ModelPolicy;
    if (context.topK <= 0 || (context.purpose == Purpose::Move && !modelPolicy)) {
        return analysis;
    }

    auto& candidates = analysis.candidates;
    bool invalidCandidate = false;
    for (const auto& candidate : response.top_moves) {
        if (RulesEngine::isLegal(state_.board(), {candidate.row, candidate.col})
            && (!modelPolicy || isUnitValue(candidate.prob))) {
            candidates.push_back(candidate);
        } else {
            invalidCandidate = true;
        }
    }
    if (invalidCandidate) {
        qWarning() << "Ignoring invalid AI candidates for request" << context.requestId;
    }

    if (modelPolicy) {
        std::stable_sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
            return left.prob > right.prob;
        });
    }
    std::array<bool, gomoku::BOARD_CELLS> seen{};
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&seen](const auto& candidate) {
        const auto index = RulesEngine::index({candidate.row, candidate.col});
        const bool duplicate = seen[index];
        seen[index] = true;
        return duplicate;
    }), candidates.end());
    if (candidates.size() > static_cast<std::size_t>(context.topK)) {
        candidates.resize(static_cast<std::size_t>(context.topK));
    }
    if (modelPolicy && !candidates.empty()) {
        analysis.modelTopMove = gomoku::Move{candidates.front().row, candidates.front().col};
    }
    // The previous position's ranked points must not become markers on the new board.
    if (context.purpose == Purpose::Move) {
        candidates.clear();
    }
    return analysis;
}

} // namespace game

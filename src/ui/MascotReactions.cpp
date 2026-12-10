#include "ui/MascotReactions.h"

#include <algorithm>

namespace mascot {
namespace {

constexpr int thinkingDelayMs = 200;
constexpr int shortSceneMs = 750;
constexpr int terminalSceneMs = 3000;
constexpr int undoCooldownMs = 1000;
constexpr int streakLength = 3;

} // namespace

Reactions::Reactions(game::GameController* controller, QObject* parent)
    : QObject(parent), controller_(controller), thinkingTimer_(this), sceneTimer_(this)
{
    thinkingTimer_.setSingleShot(true);
    thinkingTimer_.setTimerType(Qt::PreciseTimer);
    sceneTimer_.setSingleShot(true);
    connect(&thinkingTimer_, &QTimer::timeout, this, &Reactions::showThinking);
    connect(&sceneTimer_, &QTimer::timeout, this, &Reactions::settleScene);
    if (!controller_) {
        return;
    }

    gameId_ = controller_->gameId();
    moveCount_ = controller_->state().history().size();
    phase_ = controller_->phase();
    if (controller_->state().outcome().reason != game::EndReason::None) {
        terminal_ = terminalResult();
        settleScene();
    } else if (phase_ == game::Phase::AIThinking) {
        thinkingTimer_.start(thinkingDelayMs);
    }

    connect(controller, &game::GameController::stateChanged, this, &Reactions::refresh);
    connect(controller, &QObject::destroyed, this, [this] {
        controller_.clear();
        clearPresentation();
    });
}

void Reactions::setEnabled(bool enabled)
{
    if (enabled_ == enabled) {
        return;
    }
    enabled_ = enabled;
    clearPresentation();
    if (!visible()) {
        return;
    }
    settleScene();
    if (phase_ == game::Phase::AIThinking) {
        thinkingTimer_.start(thinkingDelayMs);
    }
}

void Reactions::skip()
{
    if (!visible()) {
        return;
    }
    sceneTimer_.stop();
    if (reaction_ == Reaction::Thinking) {
        present(Reaction::Thinking, false);
    } else {
        settleScene();
    }
}

void Reactions::refresh()
{
    if (!controller_) {
        return;
    }
    const auto nextGame = controller_->gameId();
    const auto moves = controller_->state().history().size();
    const bool newGame = nextGame != gameId_;
    const bool undone = !newGame && moves < moveCount_;
    const auto previous = phase_;
    gameId_ = nextGame;
    moveCount_ = moves;
    phase_ = controller_->phase();

    if (newGame && terminal_) {
        completedStreak_ = terminal_->streak;
    }
    if (newGame || undone) {
        terminal_.reset();
    }
    const bool finished = !terminal_ && controller_->state().outcome().reason != game::EndReason::None;
    if (finished) {
        terminal_ = terminalResult();
    }

    if (!visible()) {
        clearPresentation();
        return;
    }
    const bool reset = newGame || undone || previous == game::Phase::Replay;
    if (reset) {
        clearPresentation();
    } else if (phase_ != previous) {
        thinkingTimer_.stop();
    }

    if (phase_ == game::Phase::Finished && terminal_) {
        if (finished) {
            startScene(terminal_->reaction, terminalSceneMs);
        } else if (previous == game::Phase::Replay) {
            settleScene();
        }
        return;
    }

    if (newGame) {
        startScene(Reaction::NewGame, shortSceneMs);
    } else if (undone && (!undoCooldown_.isValid() || undoCooldown_.elapsed() >= undoCooldownMs)) {
        undoCooldown_.start();
        startScene(Reaction::Undo, shortSceneMs);
    }
    if (phase_ == game::Phase::AIThinking) {
        if (reset || phase_ != previous) {
            thinkingTimer_.start(thinkingDelayMs);
        }
    } else if (!sceneTimer_.isActive()) {
        present(Reaction::Idle, false);
    }
}

void Reactions::showThinking()
{
    if (visible() && phase_ == game::Phase::AIThinking) {
        sceneTimer_.stop();
        present(Reaction::Thinking, true);
    }
}

void Reactions::settleScene()
{
    if (!visible()) {
        return;
    }
    if (phase_ == game::Phase::Finished && terminal_) {
        present(terminal_->reaction, false);
    } else {
        present(Reaction::Idle, false);
    }
}

void Reactions::clearPresentation()
{
    thinkingTimer_.stop();
    sceneTimer_.stop();
    present(Reaction::Idle, false);
}

void Reactions::present(Reaction reaction, bool animate)
{
    if (reaction_ == reaction && animated_ == animate) {
        return;
    }
    reaction_ = reaction;
    animated_ = animate;
    emit changed(reaction_, animated_);
}

void Reactions::startScene(Reaction reaction, int durationMs)
{
    sceneTimer_.start(durationMs);
    present(reaction, true);
}

bool Reactions::visible() const
{
    return enabled_ && controller_ && phase_ != game::Phase::Replay;
}

Reactions::Terminal Reactions::terminalResult() const
{
    const auto& outcome = controller_->state().outcome();
    if (outcome.reason == game::EndReason::Draw) {
        return {Reaction::Draw, 0};
    }

    const auto& options = controller_->options();
    if (outcome.winner == game::RulesEngine::opponent(options.human)) {
        const int count = std::min(streakLength, std::max(0, completedStreak_) + 1);
        return {count == streakLength ? Reaction::WinStreak : Reaction::Win, count};
    }

    const int count = std::max(-streakLength, std::min(0, completedStreak_) - 1);
    if (options.difficulty == gomoku::Difficulty::HARD) {
        return {Reaction::HardLoss, count};
    }
    return {count == -streakLength ? Reaction::LoseStreak : Reaction::Lose, count};
}

} // namespace mascot

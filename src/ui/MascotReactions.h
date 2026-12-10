#pragma once

#include "controller/GameController.h"

#include <QElapsedTimer>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <cstddef>
#include <optional>

namespace mascot {

enum class Reaction { Idle, NewGame, Thinking, Win, Lose, Draw, Undo, HardLoss, WinStreak, LoseStreak };

class Reactions : public QObject {
    Q_OBJECT

public:
    explicit Reactions(game::GameController* controller, QObject* parent = nullptr);

    Reaction reaction() const { return reaction_; }
    void setEnabled(bool enabled);
    void skip();

signals:
    void changed(mascot::Reaction reaction, bool animate);

private:
    struct Terminal {
        Reaction reaction;
        int streak;
    };

    void refresh();
    void showThinking();
    void settleScene();
    void clearPresentation();
    void present(Reaction reaction, bool animate);
    void startScene(Reaction reaction, int durationMs);
    bool visible() const;
    Terminal terminalResult() const;

    QPointer<game::GameController> controller_;
    QTimer thinkingTimer_;
    QTimer sceneTimer_;
    QElapsedTimer undoCooldown_;
    std::optional<Terminal> terminal_;
    quint64 gameId_ = 0;
    std::size_t moveCount_ = 0;
    game::Phase phase_ = game::Phase::Ready;
    Reaction reaction_ = Reaction::Idle;
    int completedStreak_ = 0;
    bool enabled_ = true;
    bool animated_ = false;
};

} // namespace mascot

Q_DECLARE_METATYPE(mascot::Reaction)

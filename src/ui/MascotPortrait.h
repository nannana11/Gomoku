#pragma once

#include "ui/MascotReactions.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

class QHideEvent;
class QPaintEvent;
class QShowEvent;

class MascotPortrait final : public QWidget {
public:
    explicit MascotPortrait(QWidget* parent = nullptr);

    void setReaction(mascot::Reaction reaction, bool animate);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void refreshAnimation();

    mascot::Reaction reaction_ = mascot::Reaction::Idle;
    bool animate_ = false;
    QTimer frames_;
    QElapsedTimer elapsed_;
};

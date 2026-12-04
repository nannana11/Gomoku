#pragma once

#include "core/GameState.h"

#include <QPointF>
#include <QWidget>

#include <optional>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QPaintEvent;

class BoardWidget final : public QWidget {
    Q_OBJECT

public:
    explicit BoardWidget(QWidget* parent = nullptr);

    void setPosition(const game::GameState& state,
                     const std::vector<gomoku::CandidateMove>& candidates = {},
                     std::optional<gomoku::Move> recommendation = std::nullopt);
    void setPlayable(bool enabled, gomoku::Player player);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void moveClicked(int row, int col);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct Geometry {
        QPointF origin;
        qreal step = 0;
        QPointF point(gomoku::Move move) const;
    };

    Geometry geometryForBoard() const;
    std::optional<gomoku::Move> pointAt(const QPointF& position) const;
    bool isEmpty(gomoku::Move move) const;

    game::Board board_{};
    std::optional<gomoku::Move> recent_;
    std::optional<gomoku::Move> hovered_;
    std::optional<gomoku::Move> recommendation_;
    std::vector<gomoku::Move> winningLine_;
    std::vector<gomoku::CandidateMove> candidates_;
    gomoku::Move keyboardMove_{7, 7};
    gomoku::Player player_ = gomoku::Player::BLACK;
    bool playable_ = false;
};

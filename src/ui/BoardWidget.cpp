#include "ui/BoardWidget.h"

#include <QKeyEvent>
#include <QLineF>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

namespace {

constexpr int boardSize = gomoku::BOARD_SIZE;
constexpr int intervals = boardSize - 1;

bool samePoint(gomoku::Move left, gomoku::Move right)
{
    return left.row == right.row && left.col == right.col;
}

void drawStone(QPainter& painter, const QPointF& center, qreal radius, gomoku::Player player,
               qreal opacity = 1.0)
{
    const bool black = player == gomoku::Player::BLACK;
    painter.save();
    painter.setOpacity(opacity);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(61, 39, 49, 45));
    painter.drawEllipse(center + QPointF(radius * 0.07, radius * 0.17), radius, radius);

    const QPointF highlight = center - QPointF(radius * 0.31, radius * 0.38);
    QRadialGradient surface(highlight, radius * 1.6);
    surface.setColorAt(0, black ? QColor("#657083") : QColor("#ffffff"));
    surface.setColorAt(0.46, black ? QColor("#303748") : QColor("#fbf5ee"));
    surface.setColorAt(1, black ? QColor("#131827") : QColor("#d2c6c4"));
    painter.setBrush(surface);
    painter.setPen(QPen(black ? QColor("#282b39") : QColor("#b9a7a3"), 0.8));
    painter.drawEllipse(center, radius, radius);
    painter.restore();
}

} // namespace

BoardWidget::BoardWidget(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("gomokuBoard"));
    setAccessibleName(QStringLiteral("十五乘十五五子棋盘"));
    setAccessibleDescription(QStringLiteral("按方向键选择交点，按回车落子"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
}

void BoardWidget::setPosition(const game::GameState& state,
                              const std::vector<gomoku::CandidateMove>& candidates,
                              std::optional<gomoku::Move> recommendation)
{
    board_ = state.board();
    const auto last = state.lastMove();
    recent_ = last ? std::optional<gomoku::Move>(last->move) : std::nullopt;
    winningLine_ = state.outcome().line;
    candidates_ = candidates;
    recommendation_ = recommendation;
    update();
}

void BoardWidget::setPlayable(bool enabled, gomoku::Player player)
{
    playable_ = enabled;
    player_ = player;
    if (!enabled)
        hovered_.reset();
    setCursor(enabled ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

QSize BoardWidget::sizeHint() const
{
    return {650, 650};
}

QSize BoardWidget::minimumSizeHint() const
{
    return {320, 320};
}

QPointF BoardWidget::Geometry::point(gomoku::Move move) const
{
    return origin + QPointF(move.col * step, move.row * step);
}

BoardWidget::Geometry BoardWidget::geometryForBoard() const
{
    const qreal side = std::min(width(), height()) * 0.86;
    return {{(width() - side) / 2.0, (height() - side) / 2.0}, side / intervals};
}

std::optional<gomoku::Move> BoardWidget::pointAt(const QPointF& position) const
{
    const auto geometry = geometryForBoard();
    if (geometry.step <= 0)
        return std::nullopt;

    const QPointF grid = (position - geometry.origin) / geometry.step;
    const gomoku::Move move{qRound(grid.y()), qRound(grid.x())};
    if (!game::RulesEngine::inBounds(move)
        || QLineF(position, geometry.point(move)).length() > geometry.step * 0.46)
        return std::nullopt;
    return move;
}

bool BoardWidget::isEmpty(gomoku::Move move) const
{
    return game::RulesEngine::isLegal(board_, move);
}

void BoardWidget::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const auto geometry = geometryForBoard();
    const qreal step = geometry.step;
    const QRectF grid(geometry.origin, geometry.point({intervals, intervals}));
    const qreal trim = step * 0.64;
    const QRectF frame = grid.adjusted(-trim, -trim, trim, trim);

    painter.setPen(Qt::NoPen);
    for (int blur = 7; blur >= 1; --blur) {
        painter.setBrush(QColor(78, 53, 101, 4));
        painter.drawRoundedRect(frame.adjusted(-blur, -blur + 4, blur, blur + 4), 13, 13);
    }

    QLinearGradient timber(frame.topLeft(), frame.bottomRight());
    timber.setColorAt(0, QColor("#fff1d2"));
    timber.setColorAt(0.48, QColor("#f6d9ad"));
    timber.setColorAt(1, QColor("#edc088"));
    painter.setBrush(timber);
    painter.setPen(QPen(QColor("#d9ad7d"), 1.4));
    painter.drawRoundedRect(frame, 11, 11);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 250, 233, 170), 1.4));
    painter.drawRoundedRect(frame.adjusted(2, 2, -2, -2), 9, 9);

    painter.save();
    painter.setClipRect(frame.adjusted(5, 5, -5, -5));
    for (int grain = 0; grain < 34; ++grain) {
        const qreal y = frame.top() + frame.height() * grain / 34.0;
        QPainterPath stroke(QPointF(frame.left(), y));
        const qreal wave = frame.height() * (grain % 5 - 2) / 425.0;
        stroke.cubicTo(frame.left() + frame.width() * 0.3, y + wave,
                       frame.right() - frame.width() * 0.3, y - wave * 1.4,
                       frame.right(), y + wave * 0.2);
        painter.setPen(QPen(QColor(120, 76, 44, grain % 3 == 0 ? 23 : 10), 0.7));
        painter.drawPath(stroke);
    }
    painter.restore();

    painter.setPen(QPen(QColor("#8a5e42"), 1));
    for (int i = 1; i < intervals; ++i) {
        painter.drawLine(geometry.point({i, 0}), geometry.point({i, intervals}));
        painter.drawLine(geometry.point({0, i}), geometry.point({intervals, i}));
    }
    painter.setPen(QPen(QColor("#75482e"), 1.7));
    painter.drawRect(grid);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#875b3d"));
    for (const int row : {3, 7, 11}) {
        for (const int col : {3, 7, 11})
            painter.drawEllipse(geometry.point({row, col}), step * 0.092, step * 0.092);
    }

    QFont label = font();
    label.setPixelSize(qBound(9, qRound(step * 0.35), 15));
    label.setWeight(QFont::DemiBold);
    painter.setFont(label);
    painter.setPen(QColor("#3f3145"));
    for (int i = 0; i < boardSize; ++i) {
        const QPointF col = geometry.point({0, i});
        const QPointF row = geometry.point({i, 0});
        const QString colLabel(QLatin1Char(static_cast<char>('A' + i)));
        const QString rowLabel = QString::number(i + 1);
        painter.drawText(QRectF(col.x() - step / 2, frame.top() - step * 0.48, step, step * 0.43),
                         Qt::AlignCenter, colLabel);
        painter.drawText(QRectF(col.x() - step / 2, frame.bottom() + step * 0.05, step, step * 0.43),
                         Qt::AlignCenter, colLabel);
        painter.drawText(QRectF(frame.left() - step * 0.48, row.y() - step / 2, step * 0.43, step),
                         Qt::AlignCenter, rowLabel);
        painter.drawText(QRectF(frame.right() + step * 0.05, row.y() - step / 2, step * 0.43, step),
                         Qt::AlignCenter, rowLabel);
    }

    const qreal stoneRadius = step * 0.415;
    for (int row = 0; row < boardSize; ++row) {
        for (int col = 0; col < boardSize; ++col) {
            const auto player = static_cast<gomoku::Player>(board_[row * boardSize + col]);
            if (player != gomoku::Player::EMPTY)
                drawStone(painter, geometry.point({row, col}), stoneRadius, player);
        }
    }

    painter.setPen(QPen(QColor("#7448b0"), 1.5));
    const qreal markerRadius = step * 0.23;
    for (std::size_t i = 0; i < candidates_.size(); ++i) {
        const auto& candidate = candidates_[i];
        const gomoku::Move move{candidate.row, candidate.col};
        if (!isEmpty(move))
            continue;
        const QPointF center = geometry.point(move);
        painter.setPen(QPen(QColor("#7448b0"), 1.4));
        painter.setBrush(QColor(219, 188, 247, 190));
        painter.drawEllipse(center, markerRadius, markerRadius);
        painter.setPen(QColor("#583180"));
        painter.drawText(QRectF(center.x() - markerRadius, center.y() - markerRadius,
                                markerRadius * 2, markerRadius * 2),
                         Qt::AlignCenter, QString::number(i + 1));
    }
    if (recommendation_ && isEmpty(*recommendation_)) {
        const bool ranked = std::any_of(candidates_.begin(), candidates_.end(), [this](const auto& candidate) {
            return samePoint(*recommendation_, {candidate.row, candidate.col});
        });
        if (!ranked) {
            painter.setPen(QPen(QColor("#7541aa"), 1.8));
            painter.setBrush(QColor(221, 191, 243, 190));
            painter.drawEllipse(geometry.point(*recommendation_), markerRadius, markerRadius);
        }
    }

    if (recent_) {
        const bool darkStone = board_[recent_->row * boardSize + recent_->col] == 1;
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(darkStone ? QColor("#eee0ff") : QColor("#69449d"), 1.9));
        painter.drawEllipse(geometry.point(*recent_), step * 0.14, step * 0.14);
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor("#a25826"), 2.3));
    for (const auto move : winningLine_)
        painter.drawEllipse(geometry.point(move), stoneRadius + 2.2, stoneRadius + 2.2);

    if (playable_ && hovered_ && isEmpty(*hovered_))
        drawStone(painter, geometry.point(*hovered_), stoneRadius, player_, 0.53);
    if (hasFocus() && playable_) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor("#6b43a4"), 1.7, Qt::DashLine));
        painter.drawEllipse(geometry.point(keyboardMove_), step * 0.47, step * 0.47);
    }
}

void BoardWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (playable_) {
        hovered_ = pointAt(event->position());
        update();
    }
}

void BoardWidget::mousePressEvent(QMouseEvent* event)
{
    if (playable_ && event->button() == Qt::LeftButton) {
        const auto move = pointAt(event->position());
        if (move && isEmpty(*move)) {
            keyboardMove_ = *move;
            emit moveClicked(move->row, move->col);
        }
    }
}

void BoardWidget::leaveEvent(QEvent* event)
{
    hovered_.reset();
    update();
    QWidget::leaveEvent(event);
}

void BoardWidget::keyPressEvent(QKeyEvent* event)
{
    if (!playable_) {
        QWidget::keyPressEvent(event);
        return;
    }
    switch (event->key()) {
    case Qt::Key_Up: --keyboardMove_.row; break;
    case Qt::Key_Down: ++keyboardMove_.row; break;
    case Qt::Key_Left: --keyboardMove_.col; break;
    case Qt::Key_Right: ++keyboardMove_.col; break;
    case Qt::Key_Space:
    case Qt::Key_Enter:
    case Qt::Key_Return:
        if (isEmpty(keyboardMove_))
            emit moveClicked(keyboardMove_.row, keyboardMove_.col);
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    keyboardMove_.row = qBound(0, keyboardMove_.row, intervals);
    keyboardMove_.col = qBound(0, keyboardMove_.col, intervals);
    update();
    event->accept();
}

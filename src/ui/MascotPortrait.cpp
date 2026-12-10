#include "ui/MascotPortrait.h"

#include <QHideEvent>
#include <QPainter>
#include <QPainterPath>
#include <QShowEvent>

#include <algorithm>
#include <cmath>

namespace {

using mascot::Reaction;

const QColor ink("#584771");
const QColor paper("#f6e8c9");
const QColor ivory("#fff5df");
const QColor lilac("#a185d2");
const QColor paleLilac("#d8c5eb");
const QColor jade("#6c938e");
const QColor paleJade("#a4c0ae");
const QColor persimmon("#d99a7d");
const QColor water("#638ba9");
constexpr qreal canvasWidth = 100.0;
constexpr qreal canvasHeight = 76.0;
constexpr qreal tau = 6.283185307179586;

void solid(QPainter& painter, const QPainterPath& path, const QColor& fill)
{
    painter.fillPath(path, fill);
}

void outline(QPainter& painter, const QPainterPath& path, const QColor& fill)
{
    painter.setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(fill);
    painter.drawPath(path);
}

void line(QPainter& painter, const QPainterPath& path, const QColor& color = ink, qreal width = 1.6)
{
    painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
}

void dot(QPainter& painter, const QPointF& point, qreal rx, qreal ry, const QColor& color)
{
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(point, rx, ry);
}

void glint(QPainter& painter, const QPointF& center, qreal radius, const QColor& color)
{
    const qreal notch = radius * 0.27;
    QPainterPath sparkle(center + QPointF(0, -radius));
    sparkle.lineTo(center + QPointF(notch, -notch));
    sparkle.lineTo(center + QPointF(radius, 0));
    sparkle.lineTo(center + QPointF(notch, notch));
    sparkle.lineTo(center + QPointF(0, radius));
    sparkle.lineTo(center + QPointF(-notch, notch));
    sparkle.lineTo(center + QPointF(-radius, 0));
    sparkle.lineTo(center + QPointF(-notch, -notch));
    sparkle.closeSubpath();
    solid(painter, sparkle, color);
}

void drop(QPainter& painter, const QPointF& center, qreal size)
{
    QPainterPath tear(center + QPointF(-0.2, -size));
    tear.cubicTo(center + QPointF(-1.6, -size * 0.5), center + QPointF(-size * 0.63, size * 0.18),
                 center + QPointF(-size * 0.4, size * 0.53));
    tear.cubicTo(center + QPointF(0.0, size), center + QPointF(size * 0.74, size * 0.55),
                 center + QPointF(size * 0.46, 0.0));
    tear.cubicTo(center + QPointF(size * 0.3, -size * 0.36), center + QPointF(size * 0.08, -size * 0.6),
                 center + QPointF(-0.2, -size));
    tear.closeSubpath();
    solid(painter, tear, water);
    dot(painter, center + QPointF(-0.8, 0.6), size * 0.12, size * 0.24, ivory);
}

void drawHare(QPainter& painter, bool laughing, bool thinking)
{
    QPainterPath ears(QPointF(28, 35));
    ears.cubicTo(24, 28, 21, 15, 25, 6);
    ears.cubicTo(29, 1, 39, 12, 41, 28);
    ears.cubicTo(45, 27, 48, 27, 52, 28);
    ears.cubicTo(54, 18, 61, 5, 69, 8);
    ears.cubicTo(74, 11, 67, 28, 63, 35);
    ears.closeSubpath();
    outline(painter, ears, paper);

    QPainterPath innerLeft(QPointF(31, 31));
    innerLeft.cubicTo(27, 23, 26, 14, 28, 9);
    innerLeft.cubicTo(33, 13, 37, 23, 37, 30);
    innerLeft.closeSubpath();
    solid(painter, innerLeft, lilac);
    QPainterPath innerRight(QPointF(54, 31));
    innerRight.cubicTo(59, 18, 64, 11, 68, 11);
    innerRight.cubicTo(67, 19, 63, 27, 60, 33);
    innerRight.closeSubpath();
    solid(painter, innerRight, paleLilac);

    QPainterPath bow(QPointF(37, 56));
    bow.cubicTo(43, 52, 57, 52, 64, 57);
    bow.lineTo(67, 64);
    bow.lineTo(56, 63);
    bow.lineTo(49, 70);
    bow.lineTo(45, 64);
    bow.lineTo(35, 66);
    bow.closeSubpath();
    outline(painter, bow, lilac);

    QPainterPath head(QPointF(20, 46));
    head.cubicTo(21, 33, 34, 26, 49, 27);
    head.cubicTo(66, 26, 78, 36, 78, 46);
    head.cubicTo(78, 57, 66, 63, 49, 63);
    head.cubicTo(31, 63, 19, 56, 20, 46);
    head.closeSubpath();
    outline(painter, head, ivory);

    QPainterPath fold(QPointF(24, 50));
    fold.lineTo(32, 57);
    fold.lineTo(46, 61);
    fold.lineTo(29, 58);
    fold.closeSubpath();
    solid(painter, fold, paper);
    dot(painter, {31, 49}, 3.8, 1.9, persimmon);
    dot(painter, {66, 49}, 3.8, 1.9, persimmon);
    dot(painter, {48, 46}, 1.7, 1.0, persimmon);

    if (laughing) {
        QPainterPath laughEyes(QPointF(34, 43));
        laughEyes.quadTo(38, 38, 42, 43);
        laughEyes.moveTo(55, 43);
        laughEyes.quadTo(59, 38, 63, 43);
        line(painter, laughEyes, ink, 2.0);
        QPainterPath mouth(QPointF(41, 50));
        mouth.quadTo(48, 55, 56, 50);
        mouth.cubicTo(55, 61, 43, 61, 41, 50);
        mouth.closeSubpath();
        solid(painter, mouth, ink);
        dot(painter, {49, 56.8}, 3.2, 1.25, persimmon);
        return;
    }

    if (thinking) {
        dot(painter, {40, 42}, 1.45, 2.0, ink);
        dot(painter, {60, 41}, 1.45, 2.0, ink);
        QPainterPath ponder(QPointF(45, 54));
        ponder.quadTo(49, 51, 53, 53);
        line(painter, ponder);
        return;
    }

    dot(painter, {38, 42}, 1.45, 2.0, ink);
    dot(painter, {59, 42}, 1.45, 2.0, ink);
    QPainterPath smile(QPointF(43, 51));
    smile.quadTo(48, 56, 54, 51);
    line(painter, smile);
}

void drawOtter(QPainter& painter, bool crying)
{
    QPainterPath tail(QPointF(65, 60));
    tail.cubicTo(77, 66, 80, 57, 85, 59);
    tail.cubicTo(89, 63, 79, 70, 70, 68);
    tail.lineTo(63, 65);
    tail.closeSubpath();
    outline(painter, tail, jade);

    QPainterPath body(QPointF(31, 61));
    body.cubicTo(34, 55, 44, 52, 55, 53);
    body.cubicTo(65, 55, 73, 60, 75, 65);
    body.cubicTo(71, 69, 38, 71, 31, 66);
    body.closeSubpath();
    outline(painter, body, paleJade);

    QPainterPath head(QPointF(24, 45));
    head.cubicTo(16, 29, 25, 21, 35, 27);
    head.cubicTo(42, 22, 58, 21, 66, 27);
    head.cubicTo(78, 22, 84, 32, 76, 45);
    head.cubicTo(78, 57, 66, 64, 50, 64);
    head.cubicTo(35, 64, 22, 58, 24, 45);
    head.closeSubpath();
    outline(painter, head, jade);
    dot(painter, {28, 32}, 3.7, 3.0, paleJade);
    dot(painter, {74, 32}, 3.7, 3.0, paleJade);

    QPainterPath cheeks(QPointF(26, 48));
    cheeks.cubicTo(30, 39, 43, 41, 50, 46);
    cheeks.cubicTo(57, 41, 71, 41, 75, 48);
    cheeks.cubicTo(74, 57, 64, 62, 50, 62);
    cheeks.cubicTo(36, 62, 26, 57, 26, 48);
    cheeks.closeSubpath();
    solid(painter, cheeks, paper);
    dot(painter, {50, 47}, 3.6, 2.15, ink);

    QPainterPath whiskers(QPointF(31, 51));
    whiskers.lineTo(37, 52);
    whiskers.moveTo(32, 55);
    whiskers.lineTo(37, 55);
    whiskers.moveTo(69, 51);
    whiskers.lineTo(63, 52);
    whiskers.moveTo(68, 55);
    whiskers.lineTo(63, 55);
    line(painter, whiskers, jade, 1.15);

    if (crying) {
        QPainterPath closedEyes(QPointF(35, 43));
        closedEyes.lineTo(41, 42);
        closedEyes.lineTo(37, 38);
        closedEyes.moveTo(65, 43);
        closedEyes.lineTo(59, 42);
        closedEyes.lineTo(63, 38);
        line(painter, closedEyes, ink, 2.1);
        QPainterPath mouth(QPointF(44, 56));
        mouth.cubicTo(45, 50, 55, 50, 56, 56);
        mouth.quadTo(51, 59, 44, 56);
        mouth.closeSubpath();
        solid(painter, mouth, ink);
        dot(painter, {50, 55.8}, 2.75, 1.25, persimmon);
        return;
    }

    dot(painter, {39, 42}, 1.6, 2.1, ink);
    dot(painter, {62, 42}, 1.6, 2.1, ink);
    QPainterPath mouth(QPointF(44.5, 54.5));
    mouth.quadTo(48, 56.4, 50, 52.7);
    mouth.quadTo(52, 56.4, 55.7, 54.5);
    line(painter, mouth);
}

void drawAccents(QPainter& painter, Reaction reaction, qreal phase)
{
    switch (reaction) {
    case Reaction::Win:
    case Reaction::WinStreak:
        glint(painter, {82, 24 - phase * 1.8}, 7.5, persimmon);
        glint(painter, {16, 30 + phase}, 4.9, lilac);
        if (reaction == Reaction::WinStreak) {
            glint(painter, {90, 13 + phase}, 4.8, lilac);
            glint(painter, {11, 19 - phase}, 3.5, persimmon);
        }
        break;
    case Reaction::Lose:
    case Reaction::HardLoss:
    case Reaction::LoseStreak:
        drop(painter, {23, 51 + phase * 2.5}, 6.1);
        drop(painter, {77, 51 - phase * 2.5}, 6.1);
        drop(painter, {84, 62 + phase * 2.0}, 4.2);
        if (reaction != Reaction::Lose) {
            drop(painter, {17, 61 - phase * 1.6}, 4.6);
            drop(painter, {88, 54 - phase * 1.4}, 3.8);
        }
        break;
    case Reaction::Thinking:
        for (int i = 0; i < 3; ++i) {
            const qreal radius = 2.1 + 0.4 * std::sin(i * 2.1 + phase * 1.7);
            dot(painter, {79.0 + i * 6.4, 22.0 - i * 2.1}, radius, radius, lilac);
        }
        break;
    case Reaction::NewGame:
    case Reaction::Draw:
        dot(painter, {16, 37 + phase * 1.1}, 4, 4, ink);
        dot(painter, {82, 39 - phase * 1.1}, 4.5, 4.5, ink);
        dot(painter, {82, 39 - phase * 1.1}, 3.6, 3.6, ivory);
        if (reaction == Reaction::NewGame) {
            glint(painter, {81, 26 + phase}, 5.5, persimmon);
        }
        break;
    case Reaction::Undo: {
        const qreal y = 27 + phase * 2;
        QPainterPath arrow(QPointF(78, y));
        arrow.cubicTo(81, y - 5, 90, y - 3, 89, y + 2);
        arrow.quadTo(88, y + 7, 81, y + 6);
        arrow.moveTo(80.5, y - 4.0);
        arrow.lineTo(77, y + 0.5);
        arrow.lineTo(82.5, y + 1.8);
        line(painter, arrow, lilac, 1.7);
        break;
    }
    case Reaction::Idle:
        break;
    }
}

} // namespace

MascotPortrait::MascotPortrait(QWidget* parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    frames_.setInterval(33);
    connect(&frames_, &QTimer::timeout, this, [this] { update(); });
}

void MascotPortrait::setReaction(Reaction reaction, bool animate)
{
    if (reaction_ == reaction && animate_ == animate) {
        return;
    }
    reaction_ = reaction;
    animate_ = animate;
    elapsed_.invalidate();
    refreshAnimation();
    update();
}

QSize MascotPortrait::sizeHint() const
{
    return {94, 70};
}

QSize MascotPortrait::minimumSizeHint() const
{
    return {64, 58};
}

void MascotPortrait::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    refreshAnimation();
}

void MascotPortrait::hideEvent(QHideEvent* event)
{
    frames_.stop();
    elapsed_.invalidate();
    QWidget::hideEvent(event);
}

void MascotPortrait::refreshAnimation()
{
    if (!animate_ || reaction_ == Reaction::Idle || !isVisible()) {
        frames_.stop();
        return;
    }
    if (!elapsed_.isValid()) {
        elapsed_.start();
    }
    if (!frames_.isActive()) {
        frames_.start();
    }
}

void MascotPortrait::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal scale = std::min(width() / canvasWidth, height() / canvasHeight);
    painter.translate((width() - canvasWidth * scale) / 2, (height() - canvasHeight * scale) / 2);
    painter.scale(scale, scale);

    const bool laughing = reaction_ == Reaction::Win || reaction_ == Reaction::WinStreak;
    const bool crying = reaction_ == Reaction::Lose || reaction_ == Reaction::HardLoss
        || reaction_ == Reaction::LoseStreak;
    const bool otter = crying || reaction_ == Reaction::Draw;
    const qreal frequency = laughing ? 3.4 : crying ? 2.5 : 1.7;
    const qreal phase = elapsed_.isValid() ? std::sin(elapsed_.elapsed() * 0.001 * frequency * tau) : 0.0;
    dot(painter, {50, 68.5}, 34, 4.0, QColor(88, 71, 113, 17));
    painter.save();
    painter.translate(50 + (crying ? phase * 0.8 : 0.0), 61 - phase * (laughing ? 2.3 : 1.1));
    painter.rotate(phase * (laughing ? 4.2 : 1.8));
    painter.translate(-50, -61);
    if (otter) {
        drawOtter(painter, crying);
    } else {
        drawHare(painter, laughing, reaction_ == Reaction::Thinking);
    }
    painter.restore();
    drawAccents(painter, reaction_, phase);
}

#pragma once

#include "ui/MascotReactions.h"

#include <QDialog>
#include <QPixmap>

class QCloseEvent;
class QHideEvent;
class QKeyEvent;
class QLabel;
class QMouseEvent;
class QMovie;
class QPaintEvent;
class QPushButton;
class QResizeEvent;
class QStackedLayout;
class MascotPortrait;

class MascotFinale final : public QDialog {
    Q_OBJECT

public:
    explicit MascotFinale(QWidget* parent = nullptr);
    void showReaction(mascot::Reaction reaction, const QString& title, const QString& imagePath);

signals:
    void skipRequested();

protected:
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void loadArtwork(const QString& imagePath);
    void fitArtwork();
    void dismiss();

    enum class Artwork { Portrait, Still, Animation };
    Artwork kind_ = Artwork::Portrait;
    mascot::Reaction reaction_ = mascot::Reaction::Idle;
    QSize nativeSize_;
    QSize displayedSize_;
    QPixmap still_;
    QWidget* stage_;
    QStackedLayout* artwork_;
    QWidget* fallback_;
    MascotPortrait* portrait_;
    QLabel* media_;
    QMovie* movie_;
    QLabel* title_;
    QPushButton* skip_;
};

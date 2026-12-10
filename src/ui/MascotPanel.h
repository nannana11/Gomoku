#pragma once

#include "services/SettingsService.h"
#include "ui/MascotAssets.h"

#include <QByteArray>
#include <QFrame>
#include <QTimer>

class QLabel;
class QMovie;
class QPushButton;
class QStackedLayout;
class MascotFinale;
class MascotPortrait;

class MascotPanel final : public QFrame {
    Q_OBJECT

public:
    explicit MascotPanel(QWidget* parent = nullptr);
    ~MascotPanel() override;

    void setPreferences(const game::MascotSettings& options);
    void present(mascot::Reaction reaction, bool animate);
    static bool supportsSound();

signals:
    void skipRequested();

protected:
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void refreshPresentation();
    void refreshArtwork();
    void startSound();
    void stopSound();

    mascot::Assets assets_;
    game::MascotSettings options_;
    std::optional<mascot::Clip> clip_;
    mascot::Reaction reaction_ = mascot::Reaction::Idle;
    bool playing_ = false;
    QByteArray pcm_;
    QTimer clipTimer_;
    QStackedLayout* artwork_ = nullptr;
    MascotFinale* finale_ = nullptr;
    MascotPortrait* portrait_ = nullptr;
    QLabel* media_ = nullptr;
    QMovie* movie_ = nullptr;
    QLabel* stateLabel_ = nullptr;
    QLabel* roleLabel_ = nullptr;
    QLabel* subtitle_ = nullptr;
    QPushButton* skip_ = nullptr;
};

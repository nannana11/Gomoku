#pragma once

#include "services/RecordService.h"
#include "services/SettingsService.h"

#include <QMainWindow>

#include <array>
#include <optional>

class BoardWidget;
class CandidateMap;
class MascotPanel;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QResizeEvent;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class WinRateBar;

namespace game {
class GameController;
}

namespace mascot {
class Reactions;
}

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(game::GameController* controller, QString engineMode, QWidget* parent = nullptr);

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    QWidget* buildNavigation();
    QWidget* buildGamePage();
    QWidget* buildGameControls();
    QWidget* buildAnalysis();
    QWidget* buildReplayPage();
    QWidget* buildSettingsPage();
    QWidget* buildAboutPage();
    QWidget* buildStatus();

    void showPage(int index);
    void refreshGame();
    void refreshAnalysis();
    void refreshReplay();
    void restartGame();
    void importReplay();
    void saveReplay();
    void useLiveRecord();
    void saveSettings();
    void applyMascotSettings();
    game::GameOptions nextOptions() const;

    game::GameController* controller_;
    QString engineMode_;
    game::AppSettings settings_;
    std::optional<game::GameRecord> replay_;
    QStackedWidget* pages_ = nullptr;
    QWidget* navigation_ = nullptr;
    QWidget* controls_ = nullptr;
    QWidget* analysisPanel_ = nullptr;
    MascotPanel* mascotPanel_ = nullptr;
    mascot::Reactions* mascotReactions_ = nullptr;
    std::array<QPushButton*, 4> navButtons_{};

    BoardWidget* board_ = nullptr;
    QButtonGroup* nextSide_ = nullptr;
    QComboBox* nextDifficulty_ = nullptr;
    QComboBox* nextBudget_ = nullptr;
    QLabel* nextGameNotice_ = nullptr;
    QLabel* liveTitle_ = nullptr;
    QLabel* liveStatus_ = nullptr;
    QLabel* humanRole_ = nullptr;
    QLabel* aiRole_ = nullptr;
    QPushButton* undo_ = nullptr;
    QPushButton* hint_ = nullptr;
    QPushButton* resign_ = nullptr;
    QPushButton* retry_ = nullptr;
    QLabel* evaluationCaption_ = nullptr;
    QLabel* evaluation_ = nullptr;
    QLabel* evaluationScope_ = nullptr;
    QLabel* searchTrend_ = nullptr;
    WinRateBar* winRate_ = nullptr;
    QLabel* candidateText_ = nullptr;
    CandidateMap* candidateMap_ = nullptr;
    QTableWidget* history_ = nullptr;
    QLabel* historyCount_ = nullptr;
    QLabel* statusMessage_ = nullptr;
    QLabel* statusTiming_ = nullptr;
    QLabel* statusNodes_ = nullptr;

    BoardWidget* replayBoard_ = nullptr;
    QSlider* replaySlider_ = nullptr;
    QSpinBox* replayIndex_ = nullptr;
    QLabel* replayMessage_ = nullptr;
    QTableWidget* replayHistory_ = nullptr;
    std::array<QPushButton*, 4> replaySteps_{};
    QComboBox* defaultDifficulty_ = nullptr;
    QComboBox* defaultBudget_ = nullptr;
    QCheckBox* showCandidates_ = nullptr;
    QLabel* settingsMessage_ = nullptr;
    QCheckBox* mascotEnabled_ = nullptr;
    QCheckBox* mascotAnimated_ = nullptr;
    QCheckBox* mascotSubtitles_ = nullptr;
    QCheckBox* mascotSound_ = nullptr;
    QCheckBox* mascotTeasing_ = nullptr;
    QSlider* mascotVolume_ = nullptr;
    QLabel* mascotSettingsMessage_ = nullptr;
};

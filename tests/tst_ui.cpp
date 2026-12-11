#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <algorithm>
#include <array>
#include <utility>

#include "ai/AIService.h"
#include "controller/GameController.h"
#include "services/RecordService.h"
#include "ui/BoardWidget.h"
#include "ui/MainWindow.h"
#include "ui/MascotAssets.h"
#include "ui/MascotPanel.h"

namespace {

QString testModel()
{
    return GOMOKU_USE_MOCK ? QStringLiteral("mock") : qEnvironmentVariable("GOMOKU_UI_TEST_MODEL");
}

QString engineMode()
{
    return GOMOKU_USE_MOCK ? QStringLiteral("模拟") : QStringLiteral("正式");
}

QPushButton* buttonWithText(QWidget& window, const QString& text)
{
    for (auto* button : window.findChildren<QPushButton*>()) {
        if (button->isVisible() && button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

template<class Dialog, class Action>
bool useDialog(QPushButton* trigger, Action action)
{
    bool handled = false;
    QTimer response;
    QObject::connect(&response, &QTimer::timeout, &response, [&] {
        if (auto* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget())) {
            response.stop();
            handled = action(*dialog);
        }
    });

    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &timeout, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            dialog->reject();
        }
    });

    response.start(0);
    timeout.start(3000);
    QTest::mouseClick(trigger, Qt::LeftButton);
    return handled && timeout.isActive();
}

bool respondToConfirmation(QPushButton* trigger, QMessageBox::StandardButton response)
{
    return useDialog<QMessageBox>(trigger, [response](QMessageBox& dialog) {
        auto* choice = dialog.button(response);
        if (!choice) {
            return false;
        }
        QTest::mouseClick(choice, Qt::LeftButton);
        return true;
    });
}

bool chooseFile(QPushButton* trigger, const QString& file)
{
    return useDialog<QFileDialog>(trigger, [&file](QFileDialog& dialog) {
        const QFileInfo info(file);
        dialog.setDirectory(info.absolutePath());
        dialog.selectFile(info.fileName());
        return QMetaObject::invokeMethod(&dialog, "accept", Qt::DirectConnection);
    });
}

class ScenarioAI final : public AIService {
public:
    void initialize(const QString&) override { emit initialized(true, {}); }
    void submit(quint64 id, gomoku::AIRequest) override { pending_ = id; }
    void invalidate() override { pending_.reset(); }

    bool reply(gomoku::Move move)
    {
        gomoku::AIResponse response;
        response.ok = true;
        response.best_move = move;
        return publish(std::move(response));
    }

    bool publish(gomoku::AIResponse response)
    {
        if (!pending_) {
            return false;
        }
        const auto id = *pending_;
        pending_.reset();
        emit responseReady(id, std::move(response));
        return true;
    }

private:
    std::optional<quint64> pending_;
};

} // namespace

class UiTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void mapsMouseAndKeyboardToIntersections();
    void rendersAcrossWindowSizes();
    void labelsAnalysisSourcesAndTheChosenMove();
    void playsRestartsAndResignsThroughControls();
    void replaysAndRoundTripsJsonWithoutChangingLiveGame();
    void persistsDefaultsThroughSettings();
    void loadsMascotAssetsAndFallsBack();
    void presentsMascotThroughGameAndSettings();
    void comparesReplyLatencyWithMascot();

private:
    QTemporaryDir config_;
};

void UiTest::initTestCase()
{
    QVERIFY(config_.isValid());
    QCoreApplication::setOrganizationName(QStringLiteral("GomokuTests"));
    QCoreApplication::setApplicationName(QStringLiteral("UI"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config_.path());
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setStyle(QStringLiteral("Fusion"));
    QFont font = QApplication::font();
    QStringList families{QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Noto Sans CJK SC"), font.family()};
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        const QDir windows(qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows")));
        for (const QString& file : {QStringLiteral("fonts/msyh.ttc"), QStringLiteral("fonts/msyhbd.ttc")}) {
            const int fontId = QFontDatabase::addApplicationFont(windows.filePath(file));
            if (fontId >= 0) {
                families = QFontDatabase::applicationFontFamilies(fontId) + families;
            }
        }
    }
#endif
    font.setFamilies(families);
    QApplication::setFont(font);
    if (qEnvironmentVariableIsSet("GOMOKU_SCREENSHOT_DIR")) {
        QVERIFY2(QFontMetrics(font).inFontUcs4(U'棋'), "The render environment needs a Chinese system font.");
    }
}

void UiTest::init()
{
    QSettings settings;
    settings.clear();
    settings.sync();
}

void UiTest::mapsMouseAndKeyboardToIntersections()
{
    BoardWidget board;
    board.resize(600, 500);
    board.show();
    board.setPlayable(true, gomoku::Player::BLACK);
    QSignalSpy clicks(&board, &BoardWidget::moveClicked);
    QTest::mouseClick(&board, Qt::LeftButton, {}, {300, 250});
    QCOMPARE(clicks.takeFirst(), QList<QVariant>({7, 7}));
    QTest::mouseClick(&board, Qt::LeftButton, {}, {85, 35});
    QCOMPARE(clicks.takeFirst(), QList<QVariant>({0, 0}));
    QTest::mouseClick(&board, Qt::LeftButton, {}, {515, 465});
    QCOMPARE(clicks.takeFirst(), QList<QVariant>({14, 14}));
    QTest::mouseClick(&board, Qt::LeftButton, {}, {15, 10});
    QCOMPARE(clicks.size(), 0);

    game::GameState state;
    QVERIFY(state.place({7, 7}));
    board.setPosition(state);
    QTest::mouseClick(&board, Qt::LeftButton, {}, {300, 250});
    QCOMPARE(clicks.size(), 0);

    BoardWidget keyboardBoard;
    keyboardBoard.setPlayable(true, gomoku::Player::WHITE);
    QSignalSpy keyboard(&keyboardBoard, &BoardWidget::moveClicked);
    QTest::keyClick(&keyboardBoard, Qt::Key_Right);
    QTest::keyClick(&keyboardBoard, Qt::Key_Return);
    QCOMPARE(keyboard.takeFirst(), QList<QVariant>({7, 8}));
}

void UiTest::rendersAcrossWindowSizes()
{
    AIService engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, engineMode());
    window.show();
    auto* board = window.findChild<BoardWidget*>(QStringLiteral("gomokuBoard"));
    QVERIFY(board);
    const QString model = testModel();
    if (!model.isEmpty()) {
        controller.initialize(model);
        QTRY_VERIFY(controller.engineReady());
        QTRY_COMPARE(controller.phase(), game::Phase::HumanTurn);
        QTest::keyClick(board, Qt::Key_Return);
        QCOMPARE(controller.state().board()[7 * gomoku::BOARD_SIZE + 7], 1);
        for (int row = 8; row < 10; ++row) {
            QTRY_COMPARE(controller.phase(), game::Phase::HumanTurn);
            int col = 7;
            while (controller.state().board()[row * gomoku::BOARD_SIZE + col] != 0) {
                ++col;
            }
            QVERIFY(controller.playHuman({row, col}));
        }
        QTRY_COMPARE(controller.state().history().size(), size_t(6));
        QVERIFY(controller.requestHint());
        QTRY_VERIFY(controller.analysis().has_value() && !controller.analysis()->candidates.empty());
    }

    const QString output = qEnvironmentVariable("GOMOKU_SCREENSHOT_DIR");
    for (const QSize& size : {QSize(1100, 700), QSize(1600, 900)}) {
        window.resize(size);
        QApplication::processEvents();
        QCOMPARE(window.size(), size);
        QVERIFY(board->isVisible());
        QVERIFY(board->width() >= 320 && board->height() >= 320);
        const QPixmap image = window.grab();
        QVERIFY(!image.isNull());
        if (!output.isEmpty()) {
            QVERIFY(QDir().mkpath(output));
            const QString name = QStringLiteral("gomoku-%1x%2.png").arg(size.width()).arg(size.height());
            QVERIFY(image.save(QDir(output).filePath(name)));
        }
    }

}

void UiTest::labelsAnalysisSourcesAndTheChosenMove()
{
    ScenarioAI engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, QStringLiteral("确定性测试"));
    window.resize(1100, 700);
    window.show();
    controller.initialize({});

    auto* caption = window.findChild<QLabel*>(QStringLiteral("evaluationCaption"));
    auto* estimate = window.findChild<QLabel*>(QStringLiteral("evaluation"));
    auto* scope = window.findChild<QLabel*>(QStringLiteral("evaluationScope"));
    auto* trend = window.findChild<QLabel*>(QStringLiteral("searchTrend"));
    auto* candidates = window.findChild<QLabel*>(QStringLiteral("candidateText"));
    auto* hint = window.findChild<QPushButton*>(QStringLiteral("requestHint"));
    auto* history = window.findChild<QTableWidget*>(QStringLiteral("liveHistory"));
    QVERIFY(caption && estimate && scope && trend && candidates && hint && history);
    QCOMPARE(estimate->text(), QStringLiteral("暂无估计"));
    QVERIFY(!trend->isVisible());

    QVERIFY(controller.playHuman({7, 7}));
    gomoku::AIResponse reply;
    reply.ok = true;
    reply.best_move = {6, 7};
    reply.win_rate = 0.24;
    reply.estimate_source = gomoku::EstimateSource::Model;
    reply.candidate_source = gomoku::CandidateSource::ModelPolicy;
    reply.top_moves = {{8, 8, 0.43}, {6, 7, 0.15}};
    QVERIFY(engine.publish(reply));
    QCOMPARE(caption->text(), QStringLiteral("电脑落子前 · 模型胜率估计"));
    QCOMPARE(estimate->text(), QStringLiteral("白棋  24.0%"));
    QCOMPARE(scope->text(), QStringLiteral("第 1 手后分析  黑 76.0%  白 24.0%"));
    QCOMPARE(candidates->text(), QStringLiteral("实际落子 H7\n模型首选 I9"));

    QTest::mouseClick(hint, Qt::LeftButton);
    QVERIFY(controller.hintPending());
    reply.best_move = {6, 6};
    reply.win_rate = 0.99;
    reply.estimate_source = gomoku::EstimateSource::Unavailable;
    reply.candidate_source = gomoku::CandidateSource::AlphaBetaOrder;
    reply.search_trend = gomoku::SearchTrend::Advantage;
    reply.completed_depth = 2;
    reply.top_moves = {{6, 6, 0.10}, {6, 8, 0.75}};
    QVERIFY(engine.publish(reply));
    QCOMPARE(estimate->text(), QStringLiteral("暂无估计"));
    QCOMPARE(scope->text(), QStringLiteral("第 2 手后分析"));
    QCOMPARE(trend->text(), QStringLiteral("搜索倾向  黑棋占优"));
    QVERIFY(trend->isVisible());
    QCOMPARE(candidates->text(), QStringLiteral("首项经搜索，余项按启发式排序\n1.  G7\n2.  I7"));

    QTest::mouseClick(hint, Qt::LeftButton);
    QVERIFY(controller.hintPending());
    reply.estimate_source = gomoku::EstimateSource::Heuristic;
    reply.candidate_source = gomoku::CandidateSource::HeuristicOrder;
    reply.search_trend = gomoku::SearchTrend::None;
    reply.completed_depth = 0;
    QVERIFY(engine.publish(reply));
    QCOMPARE(estimate->text(), QStringLiteral("暂无估计"));
    QCOMPARE(candidates->text(), QStringLiteral("1.  G7\n2.  I7"));
    QVERIFY(!trend->isVisible());

    QTest::mouseClick(hint, Qt::LeftButton);
    QVERIFY(controller.hintPending());
    reply.estimate_source = gomoku::EstimateSource::Model;
    reply.candidate_source = gomoku::CandidateSource::ModelPolicy;
    QVERIFY(engine.publish(reply));
    QCOMPARE(scope->text(), QStringLiteral("第 2 手后分析  黑 99.0%  白 1.0%"));
    QVERIFY(!trend->isVisible());
    QCOMPARE(candidates->text(), QStringLiteral("建议落点 G7\n策略推荐度\n1.  I7    75.0%\n2.  G7    10.0%"));
    QApplication::processEvents();
    QVERIFY(history->viewport()->height() >= 55);

    QTest::mouseClick(hint, Qt::LeftButton);
    QVERIFY(controller.hintPending());
    auto* settings = buttonWithText(window, QStringLiteral("设置"));
    QVERIFY(settings);
    QTest::mouseClick(settings, Qt::LeftButton);
    QVERIFY(!controller.hintPending());
    QVERIFY(!engine.publish(reply));
    QVERIFY(!controller.analysis());
}

void UiTest::playsRestartsAndResignsThroughControls()
{
    using gomoku::Difficulty;
    using gomoku::Player;

    const QString model = testModel();
    if (model.isEmpty()) {
        QSKIP("Set GOMOKU_UI_TEST_MODEL to exercise the formal computer turn.");
    }
    AIService engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, engineMode());
    window.show();
    auto* board = window.findChild<BoardWidget*>(QStringLiteral("gomokuBoard"));
    auto* white = buttonWithText(window, QStringLiteral("○ 白棋后手"));
    auto* difficulty = window.findChild<QComboBox*>(QStringLiteral("gameDifficulty"));
    auto* restart = buttonWithText(window, QStringLiteral("重新开始"));
    auto* undo = window.findChild<QPushButton*>(QStringLiteral("undoMove"));
    auto* resign = window.findChild<QPushButton*>(QStringLiteral("resignGame"));
    QVERIFY(board && white && difficulty && restart && undo && resign);
    controller.initialize(model);
    QTRY_VERIFY(controller.engineReady());

    QTest::keyClick(board, Qt::Key_Return);
    QTRY_COMPARE(controller.state().history().size(), size_t(2));
    QCOMPARE(controller.state().history().front().player, Player::BLACK);
    QCOMPARE(controller.state().history().back().player, Player::WHITE);
    const auto oldBoard = controller.state().board();
    QTest::mouseClick(white, Qt::LeftButton);
    QTest::keyClick(difficulty, Qt::Key_End);
    QVERIFY(white->isChecked());
    QCOMPARE(difficulty->currentData().toInt(), static_cast<int>(Difficulty::HARD));
    QCOMPARE(controller.options().human, Player::BLACK);
    QCOMPARE(controller.options().difficulty, Difficulty::MEDIUM);

    QVERIFY(respondToConfirmation(restart, QMessageBox::No));
    QCOMPARE(controller.state().board(), oldBoard);
    QCOMPARE(controller.options().human, Player::BLACK);
    QVERIFY(respondToConfirmation(restart, QMessageBox::Yes));
    QCOMPARE(controller.options().human, Player::WHITE);
    QCOMPARE(controller.options().difficulty, Difficulty::HARD);
    QTRY_COMPARE(controller.state().history().size(), size_t(1));
    QCOMPARE(controller.state().history().front().player, Player::BLACK);
    QCOMPARE(controller.phase(), game::Phase::HumanTurn);
    QVERIFY(!undo->isEnabled());
    const auto openingBoard = controller.state().board();

    for (int i = 0; i < gomoku::BOARD_SIZE; ++i) {
        QTest::keyClick(board, Qt::Key_Left);
        QTest::keyClick(board, Qt::Key_Up);
    }
    if (openingBoard[0] != 0) {
        QTest::keyClick(board, Qt::Key_Right);
    }
    QTest::keyClick(board, Qt::Key_Space);
    QTRY_COMPARE(controller.state().history().size(), size_t(3));
    QCOMPARE(controller.state().history()[1].player, Player::WHITE);
    QCOMPARE(controller.state().history()[2].player, Player::BLACK);
    QTest::mouseClick(undo, Qt::LeftButton);
    QCOMPARE(controller.state().history().size(), size_t(1));
    QCOMPARE(controller.state().board(), openingBoard);
    QCOMPARE(controller.phase(), game::Phase::HumanTurn);
    QVERIFY(!undo->isEnabled());

    QTest::keyClick(board, Qt::Key_Space);
    QTRY_COMPARE(controller.state().history().size(), size_t(3));
    const auto playedBoard = controller.state().board();
    QVERIFY(respondToConfirmation(resign, QMessageBox::No));
    QCOMPARE(controller.state().outcome().reason, game::EndReason::None);
    QVERIFY(respondToConfirmation(resign, QMessageBox::Yes));
    QCOMPARE(controller.state().outcome().reason, game::EndReason::Resign);
    QCOMPARE(controller.state().outcome().winner, Player::BLACK);
    QCOMPARE(controller.phase(), game::Phase::Finished);
    QCOMPARE(controller.state().board(), playedBoard);
    QTest::mouseClick(undo, Qt::LeftButton);
    QCOMPARE(controller.state().outcome().reason, game::EndReason::None);
    QCOMPARE(controller.state().board(), openingBoard);
    QCOMPARE(controller.phase(), game::Phase::HumanTurn);
}

void UiTest::replaysAndRoundTripsJsonWithoutChangingLiveGame()
{
    const QTemporaryDir files;
    QVERIFY(files.isValid());
    const QString sourceFile = files.filePath(QStringLiteral("读取棋谱.json"));
    const QString outputFile = files.filePath(QStringLiteral("保存棋谱.json"));
    game::GameState importedState;
    QVERIFY(importedState.place({7, 7}));
    QVERIFY(importedState.place({7, 8}));
    QVERIFY(importedState.place({8, 7}));
    QString error;
    QVERIFY2(game::RecordService::save(sourceFile, game::RecordService::fromState(importedState, {}), &error),
             qPrintable(error));

    AIService engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, engineMode());
    window.show();
    auto* board = window.findChild<BoardWidget*>(QStringLiteral("gomokuBoard"));
    auto* replayBoard = window.findChild<BoardWidget*>(QStringLiteral("replayBoard"));
    auto* replayNavigation = buttonWithText(window, QStringLiteral("棋谱复盘"));
    auto* step = window.findChild<QSlider*>(QStringLiteral("replaySlider"));
    auto* index = window.findChild<QSpinBox*>(QStringLiteral("replayMoveIndex"));
    QVERIFY(board && replayBoard && replayNavigation && step && index);
    QTest::keyClick(board, Qt::Key_Return);
    QCOMPARE(controller.state().history().size(), size_t(1));
    const auto liveBoard = controller.state().board();
    QTest::mouseClick(replayNavigation, Qt::LeftButton);
    QCOMPARE(controller.phase(), game::Phase::Replay);
    QVERIFY(!board->isVisible());
    QCOMPARE(step->maximum(), 1);

    auto* loadRecord = buttonWithText(window, QStringLiteral("导入棋谱"));
    auto* save = buttonWithText(window, QStringLiteral("保存棋谱"));
    auto* returnToGame = buttonWithText(window, QStringLiteral("返回对弈"));
    QVERIFY(loadRecord && save && returnToGame);
    QVERIFY(chooseFile(loadRecord, sourceFile));
    QCOMPARE(step->maximum(), 3);
    QCOMPARE(step->value(), 0);
    const auto initialImage = replayBoard->grab().toImage();
    QTest::keyClick(step, Qt::Key_Right);
    QCOMPARE(index->value(), 1);
    QVERIFY(replayBoard->grab().toImage() != initialImage);
    QTest::keyClick(step, Qt::Key_End);
    QCOMPARE(index->value(), 3);
    QCOMPARE(controller.state().board(), liveBoard);

    QVERIFY(chooseFile(save, outputFile));
    const auto saved = game::RecordService::load(outputFile, &error);
    QVERIFY2(saved.has_value(), qPrintable(error));
    QCOMPARE(saved->moves.size(), size_t(3));
    QCOMPARE(game::RecordService::replayTo(*saved, 3).board(), importedState.board());
    QCOMPARE(controller.state().board(), liveBoard);
    QTest::mouseClick(returnToGame, Qt::LeftButton);
    QVERIFY(board->isVisible());
    QVERIFY(!replayBoard->isVisible());
    QCOMPARE(controller.state().board(), liveBoard);
}

void UiTest::persistsDefaultsThroughSettings()
{
    using gomoku::Difficulty;
    AIService engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, engineMode());
    window.show();
    auto* settings = buttonWithText(window, QStringLiteral("设置"));
    QVERIFY(settings);
    QTest::mouseClick(settings, Qt::LeftButton);

    QComboBox* defaultDifficulty = nullptr;
    QComboBox* defaultBudget = nullptr;
    for (auto* box : window.findChildren<QComboBox*>()) {
        if (!box->isVisible()) {
            continue;
        }
        if (box->findData(1500) >= 0) {
            defaultBudget = box;
        } else if (box->findData(static_cast<int>(Difficulty::HARD)) >= 0) {
            defaultDifficulty = box;
        }
    }
    auto* candidates = window.findChild<QCheckBox*>();
    auto* save = buttonWithText(window, QStringLiteral("保存设置"));
    QVERIFY(defaultDifficulty && defaultBudget && candidates && save);
    QVERIFY(candidates->isChecked());
    QTest::keyClick(defaultDifficulty, Qt::Key_End);
    QTest::keyClick(defaultBudget, Qt::Key_Down);
    QTest::keyClick(candidates, Qt::Key_Space);
    QCOMPARE(defaultDifficulty->currentData().toInt(), static_cast<int>(Difficulty::HARD));
    QCOMPARE(defaultBudget->currentData().toInt(), 1500);
    QVERIFY(!candidates->isChecked());
    QTest::mouseClick(save, Qt::LeftButton);
    QCOMPARE(controller.options().difficulty, Difficulty::MEDIUM);
    QCOMPARE(controller.options().budgetMs, 1000);
    QVERIFY(controller.options().showCandidates);

    AIService restoredEngine;
    game::GameController restoredController(&restoredEngine);
    MainWindow restored(&restoredController, engineMode());
    QCOMPARE(restoredController.options().difficulty, Difficulty::HARD);
    QCOMPARE(restoredController.options().budgetMs, 1500);
    QVERIFY(!restoredController.options().showCandidates);
}

void UiTest::loadsMascotAssetsAndFallsBack()
{
    using mascot::Reaction;
    mascot::Assets builtIn(QStringLiteral(":/gomoku/mascot"), 77);
    const auto first = builtIn.pick(Reaction::Win, false);
    const auto second = builtIn.pick(Reaction::Win, false);
    QVERIFY(first && second);
    QVERIFY(first->id != second->id);
    QCOMPARE(first->role, QStringLiteral("纸兔"));
    QVERIFY(first->subtitle.isEmpty());
    QFile audio(first->audio);
    QVERIFY(audio.open(QIODevice::ReadOnly));
    QCOMPARE(audio.read(4), QByteArray("RIFF"));

    QTemporaryDir missing;
    QVERIFY(missing.isValid());
    QVERIFY(!mascot::Assets(missing.path(), 1).pick(Reaction::Win, false));
    QFile manifest(missing.filePath(QStringLiteral("manifest.json")));
    QVERIFY(manifest.open(QIODevice::WriteOnly));
    const QByteArray data = R"({"version":1,"clips":[
      {"id":"unverified","state":"win","role":"placeholder","source":"candidate",
       "license":"unknown","redistributable":false},
      {"id":"broken","state":"lose","role":"fallback","source":"example","license":"example",
       "redistributable":true,"image":"missing.gif","audio":"../outside.wav","subtitle":"missing line"},
      {"id":"tease","state":"undo","role":"fallback","source":"example","license":"example",
       "redistributable":true,"teasing":true}
    ]})";
    QCOMPARE(manifest.write(data), data.size());
    manifest.close();
    mascot::Assets fallback(missing.path(), 1);
    QVERIFY(!fallback.pick(Reaction::Win, true));
    QVERIFY(!fallback.pick(Reaction::Undo, false));
    QVERIFY(fallback.pick(Reaction::Undo, true));
    QVERIFY(!fallback.pick(Reaction::Lose, false));

    QTemporaryDir personalFiles;
    QVERIFY(personalFiles.isValid());
    QPixmap photo(16, 16);
    photo.fill(Qt::magenta);
    QVERIFY(photo.save(personalFiles.filePath(QStringLiteral("photo.png"))));
    QFile localManifest(personalFiles.filePath(QStringLiteral("manifest.json")));
    QVERIFY(localManifest.open(QIODevice::WriteOnly));
    const QByteArray personalData = R"({"version":1,"clips":[
      {"id":"local-photo","state":"win","role":"personal","source":"local test",
       "personalOnly":true,"redistributable":false,"image":"photo.png"},
      {"id":"packaged-photo","state":"lose","role":"regular","source":"test","license":"test",
       "redistributable":true,"image":"photo.png"}
    ]})";
    QCOMPARE(localManifest.write(personalData), personalData.size());
    localManifest.close();
    mascot::Assets packaged(personalFiles.path(), 1);
    QVERIFY(!packaged.pick(Reaction::Win, true));
    QVERIFY(packaged.pick(Reaction::Lose, true));
    builtIn.loadPersonal(personalFiles.path());
    const auto personalWin = builtIn.pick(Reaction::WinStreak, false);
    QVERIFY(personalWin);
    QCOMPARE(personalWin->id, QStringLiteral("local-photo"));
    QCOMPARE(personalWin->image, personalFiles.filePath(QStringLiteral("photo.png")));
    const auto originalLoss = builtIn.pick(Reaction::Lose, false);
    QVERIFY(originalLoss);
    QCOMPARE(originalLoss->role, QStringLiteral("溪獭"));
}

void UiTest::presentsMascotThroughGameAndSettings()
{
    using gomoku::Player;
    ScenarioAI engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, QStringLiteral("确定性测试"));
    window.resize(1100, 700);
    window.show();
    controller.initialize(QStringLiteral("scenario"));
    auto* mascot = window.findChild<MascotPanel*>();
    auto* state = window.findChild<QLabel*>(QStringLiteral("mascotStatus"));
    auto* portrait = window.findChild<QWidget*>(QStringLiteral("mascotArtwork"));
    auto* history = window.findChild<QTableWidget*>(QStringLiteral("liveHistory"));
    auto* board = window.findChild<BoardWidget*>(QStringLiteral("gomokuBoard"));
    QVERIFY(mascot && state && portrait && history && board);
    const QRect companionBounds(mascot->mapTo(&window, QPoint()), mascot->size());
    const QRect boardBounds(board->mapTo(&window, QPoint()), board->size());
    QVERIFY(window.rect().contains(companionBounds));
    QVERIFY(companionBounds.left() > boardBounds.right());
    QVERIFY(portrait->height() >= 125);
    QVERIFY(history->viewport()->height() >= 55);

    const QString screenshotDir = qEnvironmentVariable("GOMOKU_SCREENSHOT_DIR");
    const auto capture = [&screenshotDir](QWidget& subject, const char* name) {
        if (screenshotDir.isEmpty()) {
            return true;
        }
        QTest::qWait(285);
        return QDir().mkpath(screenshotDir) &&
            subject.grab().save(QDir(screenshotDir).filePath(QString::fromLatin1(name)));
    };
    const QString frameDir = qEnvironmentVariable("GOMOKU_MASCOT_FRAME_DIR");
    const auto captureMotion = [&frameDir](QWidget& subject, const QString& name) {
        if (frameDir.isEmpty()) {
            return true;
        }
        const auto scene = QDir(frameDir).filePath(name);
        if (!QDir().mkpath(scene)) {
            return false;
        }
        for (int frame = 0; frame < 14; ++frame) {
            const auto image = subject.grab().scaledToWidth(720, Qt::SmoothTransformation);
            const auto filename = QStringLiteral("%1.png").arg(frame, 2, 10, QLatin1Char('0'));
            if (!image.save(QDir(scene).filePath(filename))) {
                return false;
            }
            QTest::qWait(70);
        }
        return true;
    };

    game::GameOptions options;
    options.human = Player::WHITE;
    auto* whiteSide = buttonWithText(window, QStringLiteral("○ 白棋后手"));
    auto* blackSide = buttonWithText(window, QStringLiteral("● 黑棋先手"));
    QVERIFY(whiteSide && blackSide);
    QTest::mouseClick(whiteSide, Qt::LeftButton);
    controller.startGame(options);
    QTRY_COMPARE(state->text(), QStringLiteral("AI 思考中"));
    const QRect gameGeometry = window.geometry();
    QVERIFY(capture(window, "mascot-thinking.png"));
    for (int index = 0; index < 4; ++index) {
        QVERIFY(engine.reply({7, 5 + index}));
        QVERIFY(controller.playHuman({9, 2 * index}));
    }
    QVERIFY(engine.reply({7, 9}));
    QCOMPARE(state->text(), QStringLiteral("AI 获胜"));
    QApplication::processEvents();
    auto* finale = window.findChild<QDialog*>(QStringLiteral("mascotFinale"));
    QVERIFY(finale && finale->isVisible() && finale->isFullScreen() && !finale->isModal());
    const QRect portraitBounds(portrait->mapTo(mascot, QPoint()), portrait->size());
    QVERIFY2(mascot->rect().adjusted(0, 0, 0, -4).contains(portraitBounds),
             qPrintable(QStringLiteral("Portrait ends at %1, card ends at %2")
                 .arg(portraitBounds.bottom()).arg(mascot->rect().bottom())));
    QVERIFY(history->viewport()->height() >= 55);
    QVERIFY(capture(window, "mascot-win.png"));
    QVERIFY(capture(*finale, "mascot-fullscreen-win.png"));
    QVERIFY(captureMotion(*finale, QStringLiteral("win")));
    auto* skip = window.findChild<QPushButton*>(QStringLiteral("mascotSkip"));
    QVERIFY(skip && skip->isVisible() && finale->isVisible());
    QTest::keyClick(finale, Qt::Key_Escape);
    QTRY_VERIFY(!finale->isVisible());
    QVERIFY(!skip->isVisible());
    QCOMPARE(state->text(), QStringLiteral("AI 获胜"));
    QCOMPARE(window.geometry(), gameGeometry);
    QCOMPARE(controller.state().history().size(), std::size_t{9});

    options.human = Player::BLACK;
    QTest::mouseClick(blackSide, Qt::LeftButton);
    controller.startGame(options);
    for (int index = 0; index < 4; ++index) {
        QVERIFY(controller.playHuman({7, 5 + index}));
        QVERIFY(engine.reply({9, 2 * index}));
    }
    QVERIFY(controller.playHuman({7, 9}));
    QCOMPARE(state->text(), QStringLiteral("玩家获胜"));
    QVERIFY(finale->isVisible() && finale->isFullScreen());
    QVERIFY(capture(window, "mascot-lose.png"));
    QVERIFY(capture(*finale, "mascot-fullscreen-lose.png"));
    QVERIFY(captureMotion(*finale, QStringLiteral("lose")));
    QTRY_VERIFY_WITH_TIMEOUT(!finale->isVisible(), 3500);
    QCOMPARE(state->text(), QStringLiteral("玩家获胜"));
    QCOMPARE(window.geometry(), gameGeometry);
    QVERIFY(controller.undo());
    QCOMPARE(state->text(), QStringLiteral("悔棋成功"));
    QVERIFY(capture(window, "mascot-undo.png"));

    auto* settings = buttonWithText(window, QStringLiteral("设置"));
    QVERIFY(settings);
    QTest::mouseClick(settings, Qt::LeftButton);
    QVERIFY(!mascot->isVisible());
    QVERIFY(capture(window, "mascot-settings.png"));
    auto* enabled = window.findChild<QCheckBox*>(QStringLiteral("mascotEnabled"));
    auto* animated = window.findChild<QCheckBox*>(QStringLiteral("mascotAnimated"));
    auto* subtitles = window.findChild<QCheckBox*>(QStringLiteral("mascotSubtitles"));
    auto* teasing = window.findChild<QCheckBox*>(QStringLiteral("mascotTeasing"));
    auto* sound = window.findChild<QCheckBox*>(QStringLiteral("mascotSound"));
    auto* volume = window.findChild<QSlider*>(QStringLiteral("mascotVolume"));
    QVERIFY(enabled && animated && subtitles && teasing && sound && volume);
    QTest::keyClick(enabled, Qt::Key_Space);
    QTest::keyClick(animated, Qt::Key_Space);
    QTest::keyClick(subtitles, Qt::Key_Space);
    QTest::keyClick(teasing, Qt::Key_Space);
    if (MascotPanel::supportsSound()) {
        volume->setValue(13);
        QTest::keyClick(sound, Qt::Key_Space);
        QVERIFY(!volume->isEnabled());
    }
    const auto saved = game::SettingsService::load().mascot;
    QVERIFY(!saved.enabled && !saved.animated && !saved.subtitles && saved.teasing);
    if (MascotPanel::supportsSound()) {
        QVERIFY(!saved.sound);
        QCOMPARE(saved.volume, 13);
    }
    auto* gamePage = buttonWithText(window, QStringLiteral("对弈"));
    QVERIFY(gamePage);
    QTest::mouseClick(gamePage, Qt::LeftButton);
    QVERIFY(!mascot->isVisible());
    QVERIFY(board->isVisible());

    QTest::mouseClick(settings, Qt::LeftButton);
    QTest::keyClick(enabled, Qt::Key_Space);
    QTest::mouseClick(gamePage, Qt::LeftButton);
    controller.startGame(options);
    QVERIFY(controller.resign());
    QVERIFY(mascot->isVisible());
    QCOMPARE(state->text(), QStringLiteral("AI 获胜"));
    QVERIFY(!finale->isVisible());
}

void UiTest::comparesReplyLatencyWithMascot()
{
    const auto model = testModel();
    if (GOMOKU_USE_MOCK || model.isEmpty()) {
        QSKIP("The latency comparison uses the trained ONNX model.");
    }

    AIService engine;
    game::GameController controller(&engine);
    MainWindow window(&controller, engineMode());
    window.show();
    controller.initialize(model);
    QTRY_VERIFY(controller.engineReady());
    QVERIFY(controller.playHuman({7, 7}));
    QTRY_COMPARE(controller.state().history().size(), std::size_t{2});

    std::array<QList<qint64>, 2> inference;
    std::array<QList<qint64>, 2> roundTrip;
    QElapsedTimer timer;
    int condition = 0;
    connect(&controller, &game::GameController::stateChanged, &window, [&] {
        if (timer.isValid() && controller.state().history().size() == 2 && controller.analysis()) {
            roundTrip[condition].append(timer.nsecsElapsed());
            inference[condition].append(controller.analysis()->elapsedMs);
            timer.invalidate();
        }
    });
    auto* settings = buttonWithText(window, QStringLiteral("设置"));
    auto* gamePage = buttonWithText(window, QStringLiteral("对弈"));
    auto* enabled = window.findChild<QCheckBox*>(QStringLiteral("mascotEnabled"));
    QVERIFY(settings && gamePage && enabled);
    for (int sample = 0; sample < 12; ++sample) {
        condition = sample % 2;
        QTest::mouseClick(settings, Qt::LeftButton);
        enabled->setChecked(condition == 0);
        QTest::mouseClick(gamePage, Qt::LeftButton);
        controller.startGame();
        timer.start();
        QVERIFY(controller.playHuman({7, 7}));
        QTRY_COMPARE(controller.state().history().size(), std::size_t{2});
        QCOMPARE(controller.phase(), game::Phase::HumanTurn);
    }
    for (std::size_t index = 0; index < roundTrip.size(); ++index) {
        auto& wall = roundTrip[index];
        auto& engineMs = inference[index];
        QCOMPARE(wall.size(), 6);
        std::sort(wall.begin(), wall.end());
        std::sort(engineMs.begin(), engineMs.end());
        qInfo("Mascot %s: median end-to-end %.2f ms; median engine %.2f ms, 6 opening replies",
              index == 0 ? "on" : "off",
              static_cast<double>(wall[2] + wall[3]) / 2e6, static_cast<double>(engineMs[2] + engineMs[3]) / 2.0);
    }
}

QTEST_MAIN(UiTest)
#include "tst_ui.moc"

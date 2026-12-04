#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include "ai/AIService.h"
#include "controller/GameController.h"
#include "services/RecordService.h"
#include "ui/BoardWidget.h"
#include "ui/MainWindow.h"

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

} // namespace

class UiTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void mapsMouseAndKeyboardToIntersections();
    void rendersAcrossWindowSizes();
    void playsRestartsAndResignsThroughControls();
    void replaysAndRoundTripsJsonWithoutChangingLiveGame();
    void persistsDefaultsThroughSettings();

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

QTEST_MAIN(UiTest)
#include "tst_ui.moc"

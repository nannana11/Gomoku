#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFont>
#include <QKeyEvent>
#include <QLibraryInfo>
#include <QPixmap>
#include <QTextStream>
#include <QTimer>
#include <QTranslator>

#include "ai/AIService.h"
#include "controller/GameController.h"
#include "ui/BoardWidget.h"
#include "ui/MainWindow.h"

namespace {

int verifyStartup(QApplication& app, MainWindow& window, game::GameController& controller,
                  const QString& modelPath)
{
    const auto fail = [&app](const QString& message) {
        QTextStream(stderr) << "Gomoku smoke failed. " << message << Qt::endl;
        app.exit(1);
    };
    auto* board = window.findChild<BoardWidget*>(QStringLiteral("gomokuBoard"));
    if (!board) {
        QTextStream(stderr) << "Gomoku smoke failed. Board widget unavailable." << Qt::endl;
        return 1;
    }

    controller.startGame();
    QObject probe;
    bool moveSent = false;
    QObject::connect(&controller, &game::GameController::stateChanged, &probe, [&] {
        if (controller.phase() == game::Phase::Error) {
            fail(controller.statusMessage());
            return;
        }
        if (!controller.engineReady() || controller.phase() != game::Phase::HumanTurn) {
            return;
        }
        if (!moveSent) {
            moveSent = true;
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(board, &enter);
            const auto& history = controller.state().history();
            if (history.size() != 1 || history.front().player != gomoku::Player::BLACK
                || history.front().move.row != 7 || history.front().move.col != 7) {
                fail(QStringLiteral("The board did not accept the opening move at H8."));
            }
            return;
        }

        const auto& history = controller.state().history();
        if (history.size() != 2 || history.back().player != gomoku::Player::WHITE
            || window.grab().isNull()) {
            fail(QStringLiteral("The computer reply or window render was unavailable."));
            return;
        }
        QTextStream(stdout) << "Gomoku smoke OK (" << (GOMOKU_USE_MOCK ? "mock" : "onnx") << ")" << Qt::endl;
        app.exit(0);
    });
    QTimer::singleShot(15000, &probe, [&] { fail(QStringLiteral("Startup timed out.")); });
    QTimer::singleShot(0, &probe, [&] { controller.initialize(modelPath); });
    return app.exec();
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Gomoku"));
    QCoreApplication::setApplicationName(QStringLiteral("Gomoku"));
    QCoreApplication::setApplicationVersion(QStringLiteral(GOMOKU_VERSION));
    app.setApplicationDisplayName(QStringLiteral("智能五子棋"));
    app.setStyle(QStringLiteral("Fusion"));

    QFont font = app.font();
    font.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("PingFang SC"), QStringLiteral("Noto Sans CJK SC"), font.family()});
    app.setFont(font);

    QTranslator translations;
    const auto translationFolder = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (translations.load(QStringLiteral("qt_zh_CN"), translationFolder)
        || translations.load(QStringLiteral("qtbase_zh_CN"), translationFolder)) {
        app.installTranslator(&translations);
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("离线五子棋人机对弈与棋谱复盘"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption modelOption(QStringLiteral("model"), QStringLiteral("ONNX 模型文件路径"), QStringLiteral("文件"),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("models/gomoku_model.onnx")));
    const QCommandLineOption smokeOption(QStringLiteral("smoke-test"), QStringLiteral("验证引擎初始化、电脑应手和窗口绘制"));
    parser.addOption(modelOption);
    parser.addOption(smokeOption);
    parser.process(app);

    AIService engine;
    game::GameController controller(&engine);
#if GOMOKU_USE_MOCK
    const auto engineMode = QStringLiteral("模拟");
#elif GOMOKU_DIAGNOSTIC_BUILD
    const auto engineMode = QStringLiteral("合成诊断");
#else
    const auto engineMode = QStringLiteral("正式");
#endif
    MainWindow window(&controller, engineMode);
    if (parser.isSet(smokeOption)) {
        return verifyStartup(app, window, controller, parser.value(modelOption));
    }
    window.show();
    controller.initialize(parser.value(modelOption));
    return app.exec();
}

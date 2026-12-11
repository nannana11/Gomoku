#include "ui/MainWindow.h"

#include "controller/GameController.h"
#include "ui/BoardWidget.h"
#include "ui/MascotPanel.h"
#include "ui/MascotReactions.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <utility>

namespace {

using gomoku::Difficulty;
using gomoku::Player;

constexpr int GamePage = 0;
constexpr int ReplayPage = 1;
constexpr std::array<int, 5> commonBudgets{250, 500, 1000, 1500, 3000};

const char windowStyle[] = R"(
QMainWindow { color: #29253b; background: #f3edf7; }
QLabel { color: #29253b; }
QLabel#brand { color: #fff9ed; font-size: 33px; font-weight: 700; }
QLabel#pageTitle { font-size: 24px; font-weight: 700; color: #302b45; }
QLabel#matchTitle { font-size: 17px; font-weight: 700; color: #3a3056;
    padding: 6px 18px; border-radius: 12px; background: rgba(247,240,255,213); }
QLabel#cardTitle { font-size: 16px; font-weight: 700; color: #33284c; }
QLabel#subtle, QLabel#evaluationCaption, QLabel#evaluationScope, QLabel#searchTrend, QLabel#candidateText { color: #665e76; }
QLabel#evaluation { color: #6345a5; font-size: 22px; font-weight: 700; }
QLabel#turn { color: #5b3d91; font-weight: 700; }
QLabel#engineStatus { color: #483963; font-weight: 650; }
QLabel#player { color: #352849; background: #f5f0fb; border-radius: 7px; padding: 7px 9px; }
QLabel#mascotStatus { color: #584771; font-size: 16px; font-weight: 700; }
QFrame#mascotPanel { background: rgba(253,249,244,238); border: 1px solid #e3d8ea; border-radius: 13px; }
QFrame#card { background: rgba(255,253,255,231); border: 1px solid #e2d5ec; border-radius: 13px; }
QFrame#statusBar { background: rgba(255,253,255,220); border: 1px solid #e3d8eb; border-radius: 10px; }
QPushButton {
    color: #362b50; background: #fcf9ff; border: 1px solid #dcd1e9;
    border-radius: 8px; min-height: 26px; padding: 3px 9px;
}
QPushButton:hover { background: #f2e9ff; border-color: #b8a1d5; }
QPushButton:focus { border: 2px solid #9a78d1; padding: 2px 8px; }
QPushButton:pressed, QPushButton:checked { background: #eee2fb; border-color: #9b79cb; color: #492b80; }
QPushButton:disabled { color: #8b8198; background: #f3eef5; border-color: #e8dfec; }
QPushButton#mascotSkip { min-height: 16px; padding: 0 6px; color: #584771; }
QPushButton#primary {
    color: white; font-weight: 650; border: 1px solid #694bb5;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #9265d1, stop:1 #6544aa);
}
QPushButton#primary:hover { background: #7552bf; }
QPushButton#nav {
    color: #f5effa; text-align: left; background: transparent;
    border: 1px solid transparent; border-radius: 10px; min-height: 37px;
    padding-left: 12px; font-weight: 650;
}
QPushButton#nav:hover { background: rgba(124,109,172,90); }
QPushButton#nav:focus { border-color: #c09fe9; }
QPushButton#nav:checked {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #6454a7, stop:1 #8470c3);
    border-color: #a39ad0;
}
QComboBox, QSpinBox {
    color: #372b52; border: 1px solid #dfd2ea; border-radius: 7px;
    padding: 4px 7px; min-height: 22px; background: #fffaff;
}
QComboBox:focus, QSpinBox:focus { border-color: #8b6abd; }
QComboBox QAbstractItemView { background: #fffaff; selection-background-color: #8c68c6;
    selection-color: white; color: #332b45; outline: 0; }
QCheckBox { color: #38304b; spacing: 7px; }
QTableWidget {
    color: #3f3554; border: 0; background: transparent; alternate-background-color: #f8f1fd;
    gridline-color: transparent; outline: 0;
}
QTableWidget::item { padding-left: 8px; }
QTableWidget::item:selected { background: #e7daf8; color: #34244e; }
QSlider::groove:horizontal { height: 5px; background: #e4d9ef; border-radius: 2px; }
QSlider::sub-page:horizontal { background: #9673cd; border-radius: 2px; }
QSlider::handle:horizontal { background: #7652af; width: 14px; margin-top: -5px;
    margin-bottom: -5px; border-radius: 7px; }
)";

class Scenery final : public QWidget {
public:
    explicit Scenery(bool sidebar, QWidget* parent = nullptr)
        : QWidget(parent), sidebar_(sidebar)
    {
        const QString path = sidebar ? QStringLiteral(":/gomoku/scenery-nav.png")
                                     : QStringLiteral(":/gomoku/scenery-paper.png");
        image_.load(path);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QLinearGradient wash(QPointF(0, 0), QPointF(width(), height()));
        wash.setColorAt(0, sidebar_ ? QColor("#222b48") : QColor("#f9f4fc"));
        wash.setColorAt(1, sidebar_ ? QColor("#3d365c") : QColor("#eee1f3"));
        painter.fillRect(rect(), wash);
        if (image_.isNull())
            return;
        if (sidebar_) {
            const qreal imageRatio = qreal(image_.height()) / image_.width();
            const qreal paintedHeight = std::max(height() * 0.92, width() * imageRatio);
            const qreal paintedWidth = paintedHeight / imageRatio;
            painter.drawPixmap(QRectF(width() - paintedWidth, height() - paintedHeight,
                                      paintedWidth, paintedHeight),
                               image_, image_.rect());
            QLinearGradient veil(0, 0, 0, height() * 0.85);
            veil.setColorAt(0, QColor(34, 43, 72, 248));
            veil.setColorAt(0.57, QColor(34, 43, 72, 222));
            veil.setColorAt(1, QColor(34, 43, 72, 0));
            painter.fillRect(rect(), veil);
        } else {
            const QSize cover = image_.size().scaled(size(), Qt::KeepAspectRatioByExpanding);
            const QRect target((width() - cover.width()) / 2, (height() - cover.height()) / 2,
                               cover.width(), cover.height());
            painter.drawPixmap(target, image_);
            painter.fillRect(rect(), QColor(252, 246, 253, 38));
        }
    }

private:
    bool sidebar_;
    QPixmap image_;
};

QString sideName(Player side)
{
    return side == Player::BLACK ? QStringLiteral("黑棋") : QStringLiteral("白棋");
}

QString difficultyName(Difficulty difficulty)
{
    switch (difficulty) {
    case Difficulty::EASY: return QStringLiteral("简单");
    case Difficulty::MEDIUM: return QStringLiteral("中等");
    case Difficulty::HARD: return QStringLiteral("困难");
    }
    return QStringLiteral("中等");
}

QString coordinate(gomoku::Move move)
{
    return QString(QLatin1Char(static_cast<char>('A' + move.col))) + QString::number(move.row + 1);
}

QLabel* label(const QString& text = {}, const QString& name = {})
{
    auto* item = new QLabel(text);
    item->setObjectName(name);
    return item;
}

QPushButton* button(const QString& text, const QString& name = {})
{
    auto* item = new QPushButton(text);
    item->setObjectName(name);
    item->setCursor(Qt::PointingHandCursor);
    return item;
}

QVBoxLayout* column(QWidget* parent, int margin = 0, int spacing = 9)
{
    auto* layout = new QVBoxLayout(parent);
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(spacing);
    return layout;
}

QFrame* card(QBoxLayout* parent, const QString& title = {}, int stretch = 0)
{
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    auto* contents = column(frame, 12, 8);
    if (!title.isEmpty())
        contents->addWidget(label(title, QStringLiteral("cardTitle")));
    parent->addWidget(frame, stretch);
    return frame;
}

QVBoxLayout* contents(QFrame* frame)
{
    return static_cast<QVBoxLayout*>(frame->layout());
}

QHBoxLayout* row()
{
    auto* layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    return layout;
}

QComboBox* difficultyBox()
{
    auto* box = new QComboBox;
    for (const auto difficulty : {Difficulty::EASY, Difficulty::MEDIUM, Difficulty::HARD})
        box->addItem(difficultyName(difficulty), static_cast<int>(difficulty));
    return box;
}

QString budgetName(int milliseconds)
{
    return QStringLiteral("%1 毫秒").arg(milliseconds);
}

QComboBox* budgetBox()
{
    auto* box = new QComboBox;
    for (const int budget : commonBudgets)
        box->addItem(budgetName(budget), budget);
    return box;
}

void selectValue(QComboBox* box, int value, bool allowOther = false)
{
    int index = box->findData(value);
    if (index < 0 && allowOther) {
        box->addItem(budgetName(value), value);
        index = box->count() - 1;
    }
    if (index >= 0)
        box->setCurrentIndex(index);
}

QFormLayout* form()
{
    auto* result = new QFormLayout;
    result->setContentsMargins(0, 0, 0, 0);
    result->setHorizontalSpacing(8);
    result->setVerticalSpacing(8);
    result->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return result;
}

class BoardColumn final : public QWidget {
public:
    BoardColumn(QLabel* title, BoardWidget* board)
        : title_(title), board_(board)
    {
        auto* layout = column(this, 0, 5);
        layout->addStretch();
        layout->addWidget(title, 0, Qt::AlignHCenter);
        layout->addWidget(board, 1);
        layout->addStretch();
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        QWidget::resizeEvent(event);
        const int available = event->size().height() - title_->sizeHint().height() - 5;
        const int square = qMin(event->size().width(), available);
        board_->setMaximumHeight(qMax(board_->minimumSizeHint().height(), square));
    }

private:
    QLabel* title_;
    BoardWidget* board_;
};

QIcon navIcon(int index)
{
    QPixmap image(40, 40);
    image.fill(Qt::transparent);
    image.setDevicePixelRatio(2);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#f4eafa"), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    switch (index) {
    case 0:
        painter.drawRoundedRect(QRectF(2.2, 5, 15.6, 10), 3.4, 3.4);
        painter.drawLine(QPointF(5.8, 10), QPointF(9.3, 10));
        painter.drawLine(QPointF(7.55, 8.2), QPointF(7.55, 11.8));
        painter.drawPoint(QPointF(13.5, 9));
        painter.drawPoint(QPointF(15, 11));
        break;
    case 1:
        painter.drawRoundedRect(QRectF(4.4, 2.8, 11.2, 14.4), 1.6, 1.6);
        painter.drawLine(QPointF(7.1, 7), QPointF(12.9, 7));
        painter.drawLine(QPointF(7.1, 10), QPointF(12.9, 10));
        painter.drawLine(QPointF(7.1, 13), QPointF(11.3, 13));
        break;
    case 2:
        painter.drawEllipse(QPointF(10, 10), 5.2, 5.2);
        painter.drawEllipse(QPointF(10, 10), 1.7, 1.7);
        for (int arm = 0; arm < 8; ++arm) {
            painter.save();
            painter.translate(10, 10);
            painter.rotate(arm * 45);
            painter.drawLine(QPointF(0, -5.2), QPointF(0, -7.4));
            painter.restore();
        }
        break;
    default:
        painter.drawEllipse(QPointF(10, 10), 7.1, 7.1);
        painter.drawPoint(QPointF(10, 6.6));
        painter.drawLine(QPointF(10, 9), QPointF(10, 13.7));
        break;
    }
    return QIcon(image);
}

QTableWidget* moveTable(int columns)
{
    auto* table = new QTableWidget(0, columns);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->hide();
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(25);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->setMinimumHeight(80);
    table->setAccessibleName(QStringLiteral("按手数排列的落子记录"));
    return table;
}

void showMoves(QTableWidget* table, const std::vector<game::PlacedMove>& moves, int shown = -1)
{
    const int total = static_cast<int>(moves.size());
    const int count = shown < 0 ? total : qBound(0, shown, total);
    const int columns = table->columnCount();
    table->setRowCount((count + columns - 1) / columns);
    table->clearContents();
    for (int index = 0; index < count; ++index) {
        const auto& move = moves[static_cast<std::size_t>(index)];
        const QString piece = move.player == Player::BLACK ? QStringLiteral("●") : QStringLiteral("○");
        auto* item = new QTableWidgetItem(QStringLiteral("%1.  %2  %3")
                                              .arg(index + 1).arg(coordinate(move.move), piece));
        item->setData(Qt::AccessibleTextRole,
                      QStringLiteral("第 %1 手 %2 %3").arg(index + 1).arg(sideName(move.player),
                                                                          coordinate(move.move)));
        table->setItem(index / columns, index % columns, item);
    }
    table->scrollToBottom();
}

QString resultText(const game::Outcome& outcome)
{
    switch (outcome.reason) {
    case game::EndReason::Five:
        return QStringLiteral("%1连成五子并获胜").arg(sideName(outcome.winner));
    case game::EndReason::Draw:
        return QStringLiteral("平局");
    case game::EndReason::Resign:
        return QStringLiteral("%1认输，%2获胜").arg(sideName(game::RulesEngine::opponent(outcome.winner)),
                                                          sideName(outcome.winner));
    case game::EndReason::None:
        return {};
    }
    return {};
}

} // namespace

class WinRateBar final : public QWidget {
public:
    WinRateBar()
    {
        setMinimumHeight(21);
        setMaximumHeight(21);
        setAccessibleName(QStringLiteral("黑白双方的估计胜率"));
    }

    void setValue(std::optional<double> black)
    {
        black_ = black;
        setAccessibleDescription(black ? QStringLiteral("黑棋 %1%，白棋 %2%")
                                             .arg(*black * 100, 0, 'f', 1)
                                             .arg((1 - *black) * 100, 0, 'f', 1)
                                       : QStringLiteral("暂无估计"));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF bar = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
        QPainterPath path;
        path.addRoundedRect(bar, 8, 8);
        painter.fillPath(path, QColor("#eae0f3"));
        if (black_) {
            painter.setClipPath(path);
            const qreal darkWidth = bar.width() * *black_;
            QLinearGradient whiteBar(bar.topLeft(), bar.topRight());
            whiteBar.setColorAt(0, QColor("#e8c6f7"));
            whiteBar.setColorAt(1, QColor("#a57ad8"));
            painter.fillRect(bar, whiteBar);
            painter.fillRect(QRectF(bar.left(), bar.top(), darkWidth, bar.height()), QColor("#34364f"));
            painter.setClipping(false);
        }
        painter.setPen(QPen(QColor("#d7c8e7"), 1));
        painter.drawPath(path);
    }

private:
    std::optional<double> black_;
};

class CandidateMap final : public QWidget {
public:
    CandidateMap()
    {
        setFixedSize(75, 75);
        setAccessibleName(QStringLiteral("候选落点在棋盘上的分布"));
    }

    void setCandidates(const std::vector<gomoku::CandidateMove>& candidates, bool showPolicyStrength)
    {
        candidates_ = candidates;
        showPolicyStrength_ = showPolicyStrength;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF area = QRectF(rect()).adjusted(8, 8, -8, -8);
        painter.setPen(QColor("#e2d7ed"));
        painter.setBrush(QColor("#fbf8ff"));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
        const qreal spacing = area.width() / (gomoku::BOARD_SIZE - 1);
        for (int i = 0; i < gomoku::BOARD_SIZE; ++i) {
            const qreal x = area.left() + spacing * i;
            const qreal y = area.top() + spacing * i;
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        }
        for (const auto& move : candidates_) {
            const QPointF center(area.left() + spacing * move.col, area.top() + spacing * move.row);
            painter.setPen(Qt::NoPen);
            const int alpha = showPolicyStrength_ ? 105 + qRound(move.prob * 150) : 160;
            painter.setBrush(QColor(140, 83, 198, alpha));
            painter.drawEllipse(center, 3.5, 3.5);
        }
    }

private:
    std::vector<gomoku::CandidateMove> candidates_;
    bool showPolicyStrength_ = false;
};

MainWindow::MainWindow(game::GameController* controller, QString engineMode, QWidget* parent)
    : QMainWindow(parent), controller_(controller), engineMode_(std::move(engineMode)),
      settings_(game::SettingsService::load())
{
    setWindowTitle(QStringLiteral("智能五子棋"));
    setMinimumSize(1100, 700);
    setStyleSheet(QString::fromUtf8(windowStyle));
    auto* shell = new QWidget;
    auto* layout = new QHBoxLayout(shell);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    navigation_ = buildNavigation();
    layout->addWidget(navigation_);
    auto* workspace = new Scenery(false);
    auto* body = column(workspace, 13, 11);
    pages_ = new QStackedWidget;
    pages_->addWidget(buildGamePage());
    pages_->addWidget(buildReplayPage());
    pages_->addWidget(buildSettingsPage());
    pages_->addWidget(buildAboutPage());
    body->addWidget(pages_, 1);
    body->addWidget(buildStatus());
    layout->addWidget(workspace, 1);
    setCentralWidget(shell);
    resize(1440, 850);

    connect(controller_, &game::GameController::stateChanged, this, &MainWindow::refreshGame);
    mascotReactions_ = new mascot::Reactions(controller_, this);
    mascotPanel_->setPreferences(settings_.mascot);
    connect(mascotReactions_, &mascot::Reactions::changed, mascotPanel_, &MascotPanel::present);
    connect(mascotPanel_, &MascotPanel::skipRequested, mascotReactions_, &mascot::Reactions::skip);
    mascotReactions_->setEnabled(settings_.mascot.enabled);
    controller_->startGame(settings_.defaults);
    refreshGame();
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    if (!navigation_ || !controls_ || !analysisPanel_)
        return;
    const int available = event->size().width();
    navigation_->setFixedWidth(qBound(127, qRound(available * 0.105), 172));
    controls_->setFixedWidth(qBound(205, qRound(available * 0.169), 274));
    analysisPanel_->setFixedWidth(qBound(234, qRound(available * 0.204), 332));
}

QWidget* MainWindow::buildNavigation()
{
    auto* navigation = new Scenery(true);
    navigation->setMinimumWidth(127);
    auto* layout = column(navigation, 11, 8);
    layout->setContentsMargins(10, 31, 10, 18);
    auto* brand = label(QStringLiteral("智能\n五子棋"), QStringLiteral("brand"));
    brand->setAlignment(Qt::AlignHCenter);
    const QStringList brandFonts{QStringLiteral("STKaiti"), QStringLiteral("KaiTi"),
                                  QStringLiteral("Noto Serif CJK SC")};
    const auto installedFonts = QFontDatabase::families();
    for (const auto& family : brandFonts) {
        if (installedFonts.contains(family)) {
            QFont font = brand->font();
            font.setFamily(family);
            brand->setFont(font);
            break;
        }
    }
    layout->addWidget(brand);
    layout->addSpacing(34);
    const std::array<QString, 4> names{QStringLiteral("对弈"), QStringLiteral("棋谱复盘"),
                                       QStringLiteral("设置"), QStringLiteral("关于")};
    for (int index = 0; index < static_cast<int>(names.size()); ++index) {
        auto* nav = button(names[static_cast<std::size_t>(index)], QStringLiteral("nav"));
        navButtons_[static_cast<std::size_t>(index)] = nav;
        nav->setCheckable(true);
        nav->setAutoExclusive(true);
        nav->setIcon(navIcon(index));
        nav->setIconSize(QSize(20, 20));
        nav->setChecked(index == GamePage);
        layout->addWidget(nav);
        connect(nav, &QPushButton::clicked, this, [this, index] { showPage(index); });
    }
    layout->addStretch();
    return navigation;
}

QWidget* MainWindow::buildGamePage()
{
    auto* page = new QWidget;
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    controls_ = buildGameControls();
    layout->addWidget(controls_);

    liveTitle_ = label({}, QStringLiteral("matchTitle"));
    liveTitle_->setAlignment(Qt::AlignCenter);
    board_ = new BoardWidget;
    layout->addWidget(new BoardColumn(liveTitle_, board_), 1);

    analysisPanel_ = buildAnalysis();
    layout->addWidget(analysisPanel_);
    connect(board_, &BoardWidget::moveClicked, this, [this](int row, int col) {
        controller_->playHuman({row, col});
    });
    return page;
}

QWidget* MainWindow::buildGameControls()
{
    auto* panel = new QWidget;
    auto* layout = column(panel, 0, 11);
    auto* setup = contents(card(layout, QStringLiteral("对弈设置")));
    setup->addWidget(label(QStringLiteral("我方执子"), QStringLiteral("subtle")));
    nextSide_ = new QButtonGroup(this);
    auto* sideRow = row();
    for (const auto side : {Player::BLACK, Player::WHITE}) {
        const bool black = side == Player::BLACK;
        auto* selector = button(black ? QStringLiteral("● 黑棋先手") : QStringLiteral("○ 白棋后手"));
        selector->setCheckable(true);
        nextSide_->addButton(selector, static_cast<int>(side));
        sideRow->addWidget(selector, 1);
    }
    nextSide_->button(static_cast<int>(settings_.defaults.human))->setChecked(true);
    setup->addLayout(sideRow);
    auto* controls = form();
    nextDifficulty_ = difficultyBox();
    nextDifficulty_->setObjectName(QStringLiteral("gameDifficulty"));
    selectValue(nextDifficulty_, static_cast<int>(settings_.defaults.difficulty));
    nextBudget_ = budgetBox();
    nextBudget_->setObjectName(QStringLiteral("gameBudget"));
    selectValue(nextBudget_, settings_.defaults.budgetMs, true);
    controls->addRow(QStringLiteral("AI 难度"), nextDifficulty_);
    controls->addRow(QStringLiteral("单步预算"), nextBudget_);
    setup->addLayout(controls);
    nextGameNotice_ = label(QStringLiteral("修改将在下一局生效"), QStringLiteral("subtle"));
    setup->addWidget(nextGameNotice_);

    auto* participants = contents(card(layout));
    liveStatus_ = label({}, QStringLiteral("turn"));
    liveStatus_->setWordWrap(true);
    humanRole_ = label({}, QStringLiteral("player"));
    aiRole_ = label({}, QStringLiteral("player"));
    participants->addWidget(liveStatus_);
    participants->addWidget(humanRole_);
    participants->addWidget(aiRole_);

    auto* actions = contents(card(layout));
    auto* restart = button(QStringLiteral("重新开始"), QStringLiteral("primary"));
    restart->setAccessibleName(QStringLiteral("重新开始"));
    undo_ = button(QStringLiteral("悔棋"), QStringLiteral("undoMove"));
    hint_ = button(QStringLiteral("提示"), QStringLiteral("requestHint"));
    resign_ = button(QStringLiteral("认输"), QStringLiteral("resignGame"));
    retry_ = button(QStringLiteral("重试 AI"), QStringLiteral("retryAi"));
    for (auto* action : {restart, undo_, hint_, resign_, retry_})
        actions->addWidget(action);

    layout->addStretch();
    connect(restart, &QPushButton::clicked, this, &MainWindow::restartGame);
    connect(undo_, &QPushButton::clicked, this, [this] { controller_->undo(); });
    connect(hint_, &QPushButton::clicked, this, [this] { controller_->requestHint(); });
    connect(retry_, &QPushButton::clicked, this, [this] { controller_->retry(); });
    connect(resign_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("确认认输"), QStringLiteral("认输后，本局判电脑获胜。"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            controller_->resign();
    });
    connect(nextSide_, &QButtonGroup::idClicked, this, [this] { refreshGame(); });
    connect(nextDifficulty_, &QComboBox::currentIndexChanged, this, [this] { refreshGame(); });
    connect(nextBudget_, &QComboBox::currentIndexChanged, this, [this] { refreshGame(); });
    return panel;
}

QWidget* MainWindow::buildAnalysis()
{
    auto* panel = new QWidget;
    auto* layout = column(panel, 0, 9);
    auto* evaluation = contents(card(layout, QStringLiteral("局面评估")));
    evaluationCaption_ = label({}, QStringLiteral("evaluationCaption"));
    evaluation->addWidget(evaluationCaption_);
    evaluation_ = label({}, QStringLiteral("evaluation"));
    evaluation->addWidget(evaluation_);
    winRate_ = new WinRateBar;
    evaluation->addWidget(winRate_);
    evaluationScope_ = label({}, QStringLiteral("evaluationScope"));
    evaluationScope_->setWordWrap(true);
    evaluation->addWidget(evaluationScope_);
    searchTrend_ = label({}, QStringLiteral("searchTrend"));
    evaluation->addWidget(searchTrend_);

    mascotPanel_ = new MascotPanel;
    layout->addWidget(mascotPanel_);

    auto* recommendations = contents(card(layout, QStringLiteral("AI 推荐落点")));
    auto* grid = row();
    candidateText_ = label({}, QStringLiteral("candidateText"));
    candidateText_->setWordWrap(true);
    candidateText_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    grid->addWidget(candidateText_, 1);
    candidateMap_ = new CandidateMap;
    grid->addWidget(candidateMap_);
    recommendations->addLayout(grid);

    auto* historyCard = card(layout, QStringLiteral("对局记录"), 1);
    historyCard->setMaximumHeight(310);
    auto* historyPanel = contents(historyCard);
    historyCount_ = label({}, QStringLiteral("subtle"));
    historyPanel->addWidget(historyCount_);
    history_ = moveTable(2);
    history_->setObjectName(QStringLiteral("liveHistory"));
    history_->setMinimumHeight(62);
    historyPanel->addWidget(history_, 1);
    layout->addStretch();
    return panel;
}

QWidget* MainWindow::buildReplayPage()
{
    auto* page = new QWidget;
    auto* layout = column(page, 0, 11);
    auto* toolbar = row();
    toolbar->addWidget(label(QStringLiteral("棋谱复盘"), QStringLiteral("pageTitle")));
    toolbar->addStretch();
    auto* open = button(QStringLiteral("导入棋谱"), QStringLiteral("primary"));
    auto* save = button(QStringLiteral("保存棋谱"));
    auto* capture = button(QStringLiteral("读取当前对局"));
    auto* back = button(QStringLiteral("返回对弈"));
    for (auto* tool : {open, save, capture, back})
        toolbar->addWidget(tool);
    layout->addLayout(toolbar);
    auto* replayBody = row();
    replayBoard_ = new BoardWidget;
    replayBoard_->setObjectName(QStringLiteral("replayBoard"));
    replayBoard_->setFocusPolicy(Qt::NoFocus);
    replayBody->addWidget(replayBoard_, 1);
    auto* manifest = card(replayBody, QStringLiteral("落子顺序"));
    manifest->setMinimumWidth(218);
    manifest->setMaximumWidth(285);
    replayMessage_ = label({}, QStringLiteral("subtle"));
    replayMessage_->setWordWrap(true);
    contents(manifest)->addWidget(replayMessage_);
    replayHistory_ = moveTable(2);
    contents(manifest)->addWidget(replayHistory_, 1);
    layout->addLayout(replayBody, 1);

    auto* navigation = row();
    const std::array<QString, 4> operations{QStringLiteral("首步"), QStringLiteral("上一手"),
                                            QStringLiteral("下一手"), QStringLiteral("末步")};
    for (std::size_t index = 0; index < operations.size(); ++index) {
        replaySteps_[index] = button(operations[index]);
        navigation->addWidget(replaySteps_[index]);
    }
    replaySlider_ = new QSlider(Qt::Horizontal);
    replaySlider_->setObjectName(QStringLiteral("replaySlider"));
    replaySlider_->setAccessibleName(QStringLiteral("复盘手数"));
    navigation->addWidget(replaySlider_, 1);
    auto* stepLabel = label(QStringLiteral("手数"));
    navigation->addWidget(stepLabel);
    replayIndex_ = new QSpinBox;
    replayIndex_->setObjectName(QStringLiteral("replayMoveIndex"));
    replayIndex_->setAccessibleName(QStringLiteral("跳转至指定手数"));
    stepLabel->setBuddy(replayIndex_);
    navigation->addWidget(replayIndex_);
    layout->addLayout(navigation);

    connect(open, &QPushButton::clicked, this, &MainWindow::importReplay);
    connect(save, &QPushButton::clicked, this, &MainWindow::saveReplay);
    connect(capture, &QPushButton::clicked, this, &MainWindow::useLiveRecord);
    connect(back, &QPushButton::clicked, this, [this] { showPage(GamePage); });
    connect(replaySlider_, &QSlider::valueChanged, this, [this](int step) {
        const QSignalBlocker lock(replayIndex_);
        replayIndex_->setValue(step);
        refreshReplay();
    });
    connect(replayIndex_, &QSpinBox::valueChanged, this, [this](int step) { replaySlider_->setValue(step); });
    connect(replaySteps_[0], &QPushButton::clicked, this, [this] { replaySlider_->setValue(0); });
    connect(replaySteps_[1], &QPushButton::clicked, this, [this] {
        replaySlider_->setValue(replaySlider_->value() - 1);
    });
    connect(replaySteps_[2], &QPushButton::clicked, this, [this] {
        replaySlider_->setValue(replaySlider_->value() + 1);
    });
    connect(replaySteps_[3], &QPushButton::clicked, this, [this] {
        replaySlider_->setValue(replaySlider_->maximum());
    });
    return page;
}

QWidget* MainWindow::buildSettingsPage()
{
    auto* page = new QWidget;
    auto* layout = column(page, 9, 13);
    layout->addWidget(label(QStringLiteral("设置"), QStringLiteral("pageTitle")));
    auto* panel = card(layout, QStringLiteral("默认对弈设置"));
    panel->setMaximumWidth(520);
    auto* fields = form();
    defaultDifficulty_ = difficultyBox();
    defaultBudget_ = budgetBox();
    selectValue(defaultDifficulty_, static_cast<int>(settings_.defaults.difficulty));
    selectValue(defaultBudget_, settings_.defaults.budgetMs, true);
    fields->addRow(QStringLiteral("默认难度"), defaultDifficulty_);
    fields->addRow(QStringLiteral("默认单步预算"), defaultBudget_);
    contents(panel)->addLayout(fields);
    showCandidates_ = new QCheckBox(QStringLiteral("显示候选落点与分布"));
    showCandidates_->setChecked(settings_.defaults.showCandidates);
    contents(panel)->addWidget(showCandidates_);
    settingsMessage_ = label(QStringLiteral("设置在下一局生效。"), QStringLiteral("subtle"));
    contents(panel)->addWidget(settingsMessage_);
    auto* save = button(QStringLiteral("保存设置"), QStringLiteral("primary"));
    contents(panel)->addWidget(save, 0, Qt::AlignLeft);
    connect(save, &QPushButton::clicked, this, &MainWindow::saveSettings);

    auto* companions = card(layout, QStringLiteral("角色互动"));
    companions->setMaximumWidth(520);
    auto* toggles = new QGridLayout;
    toggles->setHorizontalSpacing(18);
    toggles->setVerticalSpacing(7);
    const auto checkbox = [](const QString& caption, const QString& name, bool checked) {
        auto* item = new QCheckBox(caption);
        item->setObjectName(name);
        item->setChecked(checked);
        return item;
    };
    const auto& preferences = settings_.mascot;
    mascotEnabled_ = checkbox(QStringLiteral("启用棋盘伙伴"), QStringLiteral("mascotEnabled"), preferences.enabled);
    mascotAnimated_ = checkbox(QStringLiteral("播放动作"), QStringLiteral("mascotAnimated"), preferences.animated);
    mascotSubtitles_ = checkbox(QStringLiteral("显示原版字幕"), QStringLiteral("mascotSubtitles"), preferences.subtitles);
    mascotSound_ = checkbox(QStringLiteral("播放语音与音效"), QStringLiteral("mascotSound"), preferences.sound);
    mascotTeasing_ = checkbox(QStringLiteral("允许调侃素材"), QStringLiteral("mascotTeasing"), preferences.teasing);
    toggles->addWidget(mascotEnabled_, 0, 0, 1, 2);
    toggles->addWidget(mascotAnimated_, 1, 0);
    toggles->addWidget(mascotSubtitles_, 1, 1);
    toggles->addWidget(mascotSound_, 2, 0);
    toggles->addWidget(mascotTeasing_, 2, 1);
    contents(companions)->addLayout(toggles);

    auto* volume = row();
    auto* volumeLabel = label(QStringLiteral("音量"));
    mascotVolume_ = new QSlider(Qt::Horizontal);
    mascotVolume_->setObjectName(QStringLiteral("mascotVolume"));
    mascotVolume_->setAccessibleName(QStringLiteral("角色互动音量"));
    mascotVolume_->setRange(0, 100);
    mascotVolume_->setTracking(false);
    mascotVolume_->setValue(preferences.volume);
    volumeLabel->setBuddy(mascotVolume_);
    volume->addWidget(volumeLabel);
    volume->addWidget(mascotVolume_, 1);
    auto* level = label(QStringLiteral("%1%").arg(preferences.volume), QStringLiteral("subtle"));
    volume->addWidget(level);
    contents(companions)->addLayout(volume);
    mascotSettingsMessage_ = label(MascotPanel::supportsSound()
        ? QStringLiteral("纸兔与溪獭为原创角色，当前配备原创提示音。")
        : QStringLiteral("纸兔与溪獭为原创角色，当前平台以无声方式展示。"), QStringLiteral("subtle"));
    mascotSettingsMessage_->setWordWrap(true);
    contents(companions)->addWidget(mascotSettingsMessage_);
    for (auto* option : {mascotEnabled_, mascotAnimated_, mascotSubtitles_, mascotSound_, mascotTeasing_}) {
        connect(option, &QCheckBox::toggled, this, &MainWindow::applyMascotSettings);
    }
    connect(mascotVolume_, &QSlider::valueChanged, this, [this, level](int value) {
        level->setText(QStringLiteral("%1%").arg(value));
        applyMascotSettings();
    });
    mascotSound_->setEnabled(MascotPanel::supportsSound());
    mascotVolume_->setEnabled(MascotPanel::supportsSound() && preferences.sound);
    layout->addStretch();
    return page;
}

QWidget* MainWindow::buildAboutPage()
{
    auto* page = new QWidget;
    auto* layout = column(page, 9, 13);
    layout->addWidget(label(QStringLiteral("关于"), QStringLiteral("pageTitle")));
    auto* panel = card(layout, QStringLiteral("智能五子棋"));
    panel->setMaximumWidth(570);
    const auto version = QApplication::applicationVersion();
    contents(panel)->addWidget(label(QStringLiteral("版本 %1").arg(version.isEmpty()
                                                                   ? QStringLiteral("1.0") : version)));
    contents(panel)->addWidget(label(QStringLiteral("AI 引擎  %1").arg(engineMode_)));
    auto* team = label(QStringLiteral("团队分工  Qt 界面与 C++ 对弈集成、五子棋模型训练"));
    team->setWordWrap(true);
    contents(panel)->addWidget(team);
    auto* rules = label(QStringLiteral("采用 15×15 无禁手规则。黑棋先行，横、竖或斜向五连及以上获胜。满盘无胜者则为平局。"),
                        QStringLiteral("subtle"));
    rules->setWordWrap(true);
    contents(panel)->addWidget(rules);
    layout->addStretch();
    return page;
}

QWidget* MainWindow::buildStatus()
{
    auto* bar = new QFrame;
    bar->setObjectName(QStringLiteral("statusBar"));
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(12, 7, 12, 7);
    layout->setSpacing(13);
    statusMessage_ = label({}, QStringLiteral("engineStatus"));
    statusMessage_->setWordWrap(true);
    statusTiming_ = label({}, QStringLiteral("subtle"));
    statusNodes_ = label({}, QStringLiteral("subtle"));
    layout->addWidget(statusMessage_, 1);
    layout->addWidget(statusTiming_);
    layout->addWidget(statusNodes_);
    layout->addWidget(label(engineMode_, QStringLiteral("subtle")));
    return bar;
}

void MainWindow::showPage(int index)
{
    if (pages_->currentIndex() == index)
        return;
    const bool replayActive = index == ReplayPage;
    if (index != GamePage) {
        mascotReactions_->setEnabled(false);
    }
    if (pages_->currentIndex() == GamePage && !replayActive && controller_->hintPending()) {
        controller_->cancelAnalysis();
    }
    controller_->setReplayActive(replayActive);
    pages_->setCurrentIndex(index);
    navButtons_[static_cast<std::size_t>(index)]->setChecked(true);
    if (replayActive && !replay_)
        useLiveRecord();
    else if (replayActive)
        refreshReplay();
    if (index == GamePage) {
        mascotReactions_->setEnabled(settings_.mascot.enabled);
    }
    refreshGame();
}

game::GameOptions MainWindow::nextOptions() const
{
    return {static_cast<Player>(nextSide_->checkedId()),
            static_cast<Difficulty>(nextDifficulty_->currentData().toInt()),
            nextBudget_->currentData().toInt(), settings_.defaults.showCandidates};
}

void MainWindow::refreshGame()
{
    const auto& state = controller_->state();
    const auto& options = controller_->options();
    const auto& analysis = controller_->analysis();
    const auto next = nextOptions();
    liveTitle_->setText(QStringLiteral("人机对弈  %1").arg(difficultyName(options.difficulty)));
    const QString result = resultText(state.outcome());
    liveStatus_->setText(result.isEmpty() ? controller_->statusMessage() : result);
    humanRole_->setText(QStringLiteral("%1  玩家（%2）")
                            .arg(options.human == Player::BLACK ? QStringLiteral("●") : QStringLiteral("○"),
                                 sideName(options.human)));
    aiRole_->setText(QStringLiteral("%1  电脑（%2）")
                         .arg(options.human == Player::BLACK ? QStringLiteral("○") : QStringLiteral("●"),
                              sideName(game::RulesEngine::opponent(options.human))));
    nextGameNotice_->setVisible(options.human != next.human || options.difficulty != next.difficulty
                                || options.budgetMs != next.budgetMs || options.showCandidates != next.showCandidates);
    undo_->setEnabled(controller_->canUndo());
    hint_->setEnabled(controller_->canHint());
    hint_->setText(controller_->hintPending() ? QStringLiteral("分析中…") : QStringLiteral("提示"));
    resign_->setEnabled(controller_->canResign());
    retry_->setVisible(controller_->canRetry());
    const bool hasCurrentAnalysis = analysis && analysis->revision == controller_->revision();
    if (hasCurrentAnalysis && options.showCandidates)
        board_->setPosition(state, analysis->candidates, analysis->bestMove);
    else
        board_->setPosition(state);
    board_->setPlayable(controller_->phase() == game::Phase::HumanTurn, options.human);
    if (history_->property("played").toULongLong() != state.history().size()
        || history_->property("revision").toULongLong() != controller_->revision()) {
        showMoves(history_, state.history());
        history_->setProperty("played", QVariant::fromValue(static_cast<qulonglong>(state.history().size())));
        history_->setProperty("revision", QVariant::fromValue(controller_->revision()));
    }
    historyCount_->setText(state.history().empty() ? QStringLiteral("暂无落子")
                                                  : QStringLiteral("共 %1 手").arg(state.history().size()));
    statusMessage_->setText(controller_->statusMessage());
    refreshAnalysis();
}

void MainWindow::refreshAnalysis()
{
    const auto& analysis = controller_->analysis();
    const auto aiSide = game::RulesEngine::opponent(controller_->options().human);
    const bool hasCurrentAnalysis = analysis && analysis->revision == controller_->revision();
    const bool hasEstimate = analysis && analysis->blackWinRate;
    const bool tacticalEstimate = hasEstimate && analysis->estimateSource == gomoku::EstimateSource::Tactical;
    const QString estimateKind = tacticalEstimate ? QStringLiteral("战术判定") : QStringLiteral("模型胜率估计");
    evaluationCaption_->setText(analysis && !hasCurrentAnalysis
        ? QStringLiteral("电脑落子前 · %1").arg(estimateKind) : estimateKind);
    const QString scope = analysis ? QStringLiteral("第 %1 手后分析").arg(analysis->moveCount) : QString();
    if (hasEstimate) {
        const double black = *analysis->blackWinRate;
        const double ai = aiSide == Player::BLACK ? black : 1.0 - black;
        evaluation_->setText(QStringLiteral("%1  %2%").arg(sideName(aiSide)).arg(ai * 100, 0, 'f', 1));
        evaluationScope_->setText(QStringLiteral("%1  黑 %2%  白 %3%")
                                       .arg(scope).arg(black * 100, 0, 'f', 1)
                                       .arg((1 - black) * 100, 0, 'f', 1));
        winRate_->setValue(black);
    } else {
        evaluation_->setText(QStringLiteral("暂无估计"));
        evaluationScope_->setText(scope.isEmpty() ? QStringLiteral("落子或请求提示后查看估计值") : scope);
        winRate_->setValue(std::nullopt);
    }

    QString trend;
    if (analysis && analysis->searchTrend != gomoku::SearchTrend::None) {
        trend = QStringLiteral("搜索倾向  %1%2").arg(sideName(analysis->evaluatedPlayer),
            analysis->searchTrend == gomoku::SearchTrend::Advantage ? QStringLiteral("占优") : QStringLiteral("受压"));
    }
    searchTrend_->setText(trend);
    searchTrend_->setVisible(!trend.isEmpty());

    const bool modelPolicy = analysis && analysis->candidateSource == gomoku::CandidateSource::ModelPolicy;
    std::vector<gomoku::CandidateMove> candidates;
    QStringList suggestions;
    const bool chosenDiffersFromModel = analysis && analysis->bestMove && analysis->modelTopMove
        && game::RulesEngine::index(*analysis->bestMove) != game::RulesEngine::index(*analysis->modelTopMove);
    if (chosenDiffersFromModel) {
        suggestions << QStringLiteral("%1 %2").arg(hasCurrentAnalysis ? QStringLiteral("建议落点") : QStringLiteral("实际落子"),
                                                    coordinate(*analysis->bestMove));
        if (!hasCurrentAnalysis) {
            suggestions << QStringLiteral("模型首选 %1").arg(coordinate(*analysis->modelTopMove));
        }
    }
    if (hasCurrentAnalysis && controller_->options().showCandidates) {
        candidates = analysis->candidates;
        if (!candidates.empty()) {
            if (modelPolicy) {
                suggestions << QStringLiteral("策略推荐度");
            } else if (analysis->candidateSource == gomoku::CandidateSource::AlphaBetaOrder) {
                suggestions << QStringLiteral("首项经搜索，余项按启发式排序");
            }
        }
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const auto& move = candidates[i];
            QString entry = QStringLiteral("%1.  %2").arg(i + 1).arg(coordinate({move.row, move.col}));
            if (modelPolicy) {
                entry += QStringLiteral("    %1%").arg(move.prob * 100, 0, 'f', 1);
            }
            suggestions << entry;
        }
    }
    if (suggestions.isEmpty() && hasCurrentAnalysis && analysis->bestMove) {
        suggestions << QStringLiteral("建议落点 %1").arg(coordinate(*analysis->bestMove));
    }
    if (suggestions.isEmpty()) {
        candidateText_->setText(controller_->options().showCandidates ? QStringLiteral("点击提示，查看本手推荐")
                                                                     : QStringLiteral("候选落点已在设置中关闭"));
    } else {
        candidateText_->setText(suggestions.join(QLatin1Char('\n')));
    }
    candidateMap_->setCandidates(candidates, modelPolicy);
    statusTiming_->setText(analysis ? QStringLiteral("耗时 %1 ms").arg(analysis->elapsedMs) : QString());
    QString nodes = analysis ? QStringLiteral("搜索节点 %1").arg(analysis->searchNodes) : QString();
    if (analysis && analysis->completedDepth > 0) {
        nodes += QStringLiteral(" · 深度 %1").arg(analysis->completedDepth);
    }
    statusNodes_->setText(nodes);
}

void MainWindow::restartGame()
{
    const auto& state = controller_->state();
    if (!state.history().empty()) {
        const auto confirmed = QMessageBox::question(this, QStringLiteral("重新开始"),
            QStringLiteral("结束当前对局并开始新局？"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (confirmed != QMessageBox::Yes)
            return;
    }
    controller_->startGame(nextOptions());
}

void MainWindow::importReplay()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("导入棋谱"), {},
                                                       QStringLiteral("五子棋棋谱 (*.json)"));
    if (file.isEmpty())
        return;
    QString error;
    auto imported = game::RecordService::load(file, &error);
    if (!imported) {
        QMessageBox::warning(this, QStringLiteral("棋谱导入失败"), error);
        return;
    }
    replay_ = std::move(imported);
    const QSignalBlocker sliderLock(replaySlider_);
    replaySlider_->setValue(0);
    refreshReplay();
}

void MainWindow::saveReplay()
{
    if (!replay_)
        return;
    QString file = QFileDialog::getSaveFileName(this, QStringLiteral("保存棋谱"), QStringLiteral("五子棋棋谱.json"),
                                                QStringLiteral("五子棋棋谱 (*.json)"));
    if (file.isEmpty())
        return;
    if (!file.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
        file += QStringLiteral(".json");
    QString error;
    if (!game::RecordService::save(file, *replay_, &error))
        QMessageBox::warning(this, QStringLiteral("棋谱保存失败"), error);
}

void MainWindow::useLiveRecord()
{
    replay_ = game::RecordService::fromState(controller_->state(), controller_->options());
    const QSignalBlocker sliderLock(replaySlider_);
    replaySlider_->setMaximum(static_cast<int>(replay_->moves.size()));
    replaySlider_->setValue(replaySlider_->maximum());
    refreshReplay();
}

void MainWindow::refreshReplay()
{
    if (!replay_)
        return;
    const QSignalBlocker sliderLock(replaySlider_);
    const QSignalBlocker indexLock(replayIndex_);
    const int total = static_cast<int>(replay_->moves.size());
    replaySlider_->setMaximum(total);
    const int step = replaySlider_->value();
    replayIndex_->setMaximum(total);
    replayIndex_->setValue(step);
    replaySteps_[0]->setEnabled(step > 0);
    replaySteps_[1]->setEnabled(step > 0);
    replaySteps_[2]->setEnabled(step < total);
    replaySteps_[3]->setEnabled(step < total);
    const auto state = game::RecordService::replayTo(*replay_, step);
    replayBoard_->setPosition(state);
    QString summary = QStringLiteral("第 %1 手，共 %2 手").arg(step).arg(total);
    const QString result = resultText(state.outcome());
    if (!result.isEmpty())
        summary += QStringLiteral("\n") + result;
    replayMessage_->setText(summary);
    showMoves(replayHistory_, replay_->moves, step);
}

void MainWindow::saveSettings()
{
    auto updated = settings_;
    updated.defaults.difficulty = static_cast<Difficulty>(defaultDifficulty_->currentData().toInt());
    updated.defaults.budgetMs = defaultBudget_->currentData().toInt();
    updated.defaults.showCandidates = showCandidates_->isChecked();
    if (!game::SettingsService::save(updated)) {
        settingsMessage_->setText(QStringLiteral("设置写入失败。请检查本地配置目录后重试。"));
        return;
    }
    settings_ = updated;
    const QSignalBlocker difficultyLock(nextDifficulty_);
    const QSignalBlocker budgetLock(nextBudget_);
    selectValue(nextDifficulty_, static_cast<int>(settings_.defaults.difficulty));
    selectValue(nextBudget_, settings_.defaults.budgetMs, true);
    settingsMessage_->setText(QStringLiteral("已保存，下局生效。"));
    refreshGame();
}

void MainWindow::applyMascotSettings()
{
    auto& preferences = settings_.mascot;
    preferences.enabled = mascotEnabled_->isChecked();
    preferences.animated = mascotAnimated_->isChecked();
    preferences.subtitles = mascotSubtitles_->isChecked();
    preferences.sound = mascotSound_->isChecked();
    preferences.teasing = mascotTeasing_->isChecked();
    preferences.volume = mascotVolume_->value();
    mascotVolume_->setEnabled(MascotPanel::supportsSound() && preferences.sound);
    mascotReactions_->setEnabled(preferences.enabled && pages_->currentIndex() == GamePage);
    mascotPanel_->setPreferences(preferences);
    if (!game::SettingsService::save(settings_)) {
        mascotSettingsMessage_->setText(QStringLiteral("角色设置已生效，本地保存失败。"));
    }
}

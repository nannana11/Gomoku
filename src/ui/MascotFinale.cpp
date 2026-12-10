#include "ui/MascotFinale.h"

#include "ui/MascotPortrait.h"

#include <QCloseEvent>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHideEvent>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QRadialGradient>
#include <QScreen>
#include <QStackedLayout>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>

namespace {

constexpr char finaleStyle[] = R"(
QLabel#mascotFinaleTitle {
    color: #fff2df;
    background: transparent;
    font-weight: 700;
}
QPushButton#mascotFinaleSkip {
    color: #fff0df;
    background: #393047;
    border: 1px solid #9782af;
    border-radius: 10px;
    padding: 9px 16px;
    font-size: 15px;
}
QPushButton#mascotFinaleSkip:hover, QPushButton#mascotFinaleSkip:focus {
    background: #534467;
    border-color: #d9c5ee;
}
)";

} // namespace

class MascotFinale::Media final : public QWidget {
public:
    void setFrame(const QPixmap& frame)
    {
        frame_ = frame;
        update();
    }

    void setArtworkSize(const QSize& size)
    {
        artworkSize_ = size;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (frame_.isNull() || artworkSize_.isEmpty()) {
            return;
        }
        QRect target(QPoint(), artworkSize_);
        target.moveCenter(rect().center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(target, frame_);
    }

private:
    QPixmap frame_;
    QSize artworkSize_;
};

MascotFinale::MascotFinale(QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint),
      stage_(new QWidget(this)), artwork_(new QStackedLayout(stage_)),
      fallback_(new QWidget), portrait_(new MascotPortrait),
      media_(new Media), movie_(new QMovie(this)),
      title_(new QLabel(this)), skip_(new QPushButton(tr("跳过 (Esc)"), this))
{
    setObjectName(QStringLiteral("mascotFinale"));
    setWindowModality(Qt::NonModal);
    setStyleSheet(QString::fromUtf8(finaleStyle));

    stage_->setObjectName(QStringLiteral("mascotFinaleArtwork"));
    stage_->setAttribute(Qt::WA_TransparentForMouseEvents);
    artwork_->setContentsMargins(0, 0, 0, 0);
    auto* center = new QVBoxLayout(fallback_);
    center->setContentsMargins(0, 0, 0, 0);
    center->addWidget(portrait_, 0, Qt::AlignCenter);
    media_->setObjectName(QStringLiteral("mascotFinaleMedia"));
    media_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    movie_->setObjectName(QStringLiteral("mascotFinaleMovie"));
    // Paint native frames into the backing store at the screen's actual pixel density.
    connect(movie_, &QMovie::frameChanged, this, [this] {
        media_->setFrame(movie_->currentPixmap());
    });
    artwork_->addWidget(fallback_);
    artwork_->addWidget(media_);

    title_->setObjectName(QStringLiteral("mascotFinaleTitle"));
    title_->setTextFormat(Qt::PlainText);
    title_->setAlignment(Qt::AlignCenter);
    skip_->setObjectName(QStringLiteral("mascotFinaleSkip"));
    skip_->setCursor(Qt::PointingHandCursor);
    connect(skip_, &QPushButton::clicked, this, &MascotFinale::dismiss);

    auto* header = new QGridLayout;
    header->setColumnMinimumWidth(0, skip_->sizeHint().width());
    header->setColumnStretch(1, 1);
    header->addWidget(title_, 0, 1);
    header->addWidget(skip_, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(32, 24, 32, 24);
    layout->setSpacing(10);
    layout->addLayout(header);
    layout->addWidget(stage_, 1);
}

void MascotFinale::showReaction(mascot::Reaction reaction, const QString& title, const QString& imagePath)
{
    reaction_ = reaction;
    const QString heading = title.isEmpty() ? tr("对弈结果") : title;
    title_->setText(heading);
    setWindowTitle(heading);

    const auto* owner = parentWidget() ? parentWidget()->window() : nullptr;
    QScreen* screen = owner ? owner->screen() : QGuiApplication::primaryScreen();
    if (screen) {
        winId();
        windowHandle()->setScreen(screen);
        setGeometry(screen->geometry());
    }
    loadArtwork(imagePath);
    showFullScreen();
    if (kind_ == Artwork::Animation) {
        movie_->start();
    }
    skip_->setFocus(Qt::OtherFocusReason);
    raise();
    activateWindow();
}

void MascotFinale::loadArtwork(const QString& imagePath)
{
    movie_->stop();
    media_->setFrame({});
    kind_ = Artwork::Portrait;
    nativeSize_ = QSize(100, 76);

    if (!imagePath.isEmpty()) {
        QImageReader reader(imagePath);
        reader.setAutoTransform(true);
        if (reader.canRead() && reader.supportsAnimation() && reader.size().isValid()) {
            kind_ = Artwork::Animation;
            nativeSize_ = reader.size();
            movie_->setFileName(imagePath);
            fitArtwork();
            if (movie_->jumpToFrame(0)) {
                media_->setFrame(movie_->currentPixmap());
                artwork_->setCurrentWidget(media_);
                return;
            }
            kind_ = Artwork::Portrait;
            nativeSize_ = QSize(100, 76);
        }
        if (reader.canRead()) {
            const auto still = QPixmap::fromImage(reader.read());
            if (!still.isNull()) {
                kind_ = Artwork::Still;
                nativeSize_ = still.size();
                media_->setFrame(still);
                fitArtwork();
                artwork_->setCurrentWidget(media_);
                return;
            }
        }
    }

    artwork_->setCurrentWidget(fallback_);
    portrait_->setReaction(reaction_, true);
    fitArtwork();
}

void MascotFinale::fitArtwork()
{
    QFont heading = title_->font();
    heading.setPixelSize(qBound(26, height() / 22, 52));
    title_->setFont(heading);

    if (!nativeSize_.isValid()) {
        return;
    }
    const QSize budget(qMax(1, qRound(width() * 0.82)), qMax(1, qRound(height() * 0.75)));
    displayedSize_ = nativeSize_.scaled(budget, Qt::KeepAspectRatio);
    switch (kind_) {
    case Artwork::Portrait:
        portrait_->setFixedSize(displayedSize_);
        break;
    case Artwork::Still:
    case Artwork::Animation:
        media_->setArtworkSize(displayedSize_);
        break;
    }
}

void MascotFinale::dismiss()
{
    if (isVisible()) {
        hide();
        emit skipRequested();
    }
}

void MascotFinale::closeEvent(QCloseEvent* event)
{
    event->accept();
    dismiss();
}

void MascotFinale::hideEvent(QHideEvent* event)
{
    movie_->stop();
    portrait_->setReaction(reaction_, false);
    QDialog::hideEvent(event);
}

void MascotFinale::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        event->accept();
        dismiss();
        return;
    }
    QDialog::keyPressEvent(event);
}

void MascotFinale::mousePressEvent(QMouseEvent* event)
{
    QRect artworkRect(QPoint(), displayedSize_);
    artworkRect.moveCenter(stage_->mapTo(this, stage_->rect().center()));
    if (event->button() == Qt::LeftButton && !artworkRect.contains(event->position().toPoint())) {
        event->accept();
        dismiss();
        return;
    }
    QDialog::mousePressEvent(event);
}

void MascotFinale::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    QLinearGradient stage(QPointF(0, 0), QPointF(width(), height()));
    stage.setColorAt(0, QColor("#21182c"));
    stage.setColorAt(1, QColor("#130e1a"));
    painter.fillRect(rect(), stage);
    QRadialGradient wash(QPointF(width() * 0.5, height() * 0.56),
                         std::max(width(), height()) * 0.5);
    wash.setColorAt(0, QColor(77, 56, 95, 142));
    wash.setColorAt(1, QColor(77, 56, 95, 0));
    painter.fillRect(rect(), wash);
}

void MascotFinale::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    fitArtwork();
}

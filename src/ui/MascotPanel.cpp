#include "ui/MascotPanel.h"

#include "ui/MascotFinale.h"
#include "ui/MascotPortrait.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMovie>
#include <QPixmap>
#include <QPushButton>
#include <QStackedLayout>
#include <QVBoxLayout>
#include <QtEndian>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {

using mascot::Reaction;
const QSize portraitSize(204, 132);

bool isDecisiveResult(Reaction reaction)
{
    return reaction == Reaction::Win || reaction == Reaction::Lose
        || reaction == Reaction::WinStreak || reaction == Reaction::LoseStreak || reaction == Reaction::HardLoss;
}

QString originalRole(Reaction reaction)
{
    switch (reaction) {
    case Reaction::Lose:
    case Reaction::HardLoss:
    case Reaction::LoseStreak:
    case Reaction::Draw:
        return QStringLiteral("溪獭");
    default:
        return QStringLiteral("纸兔");
    }
}

QString status(Reaction reaction)
{
    switch (reaction) {
    case Reaction::Idle: return QStringLiteral("对弈伙伴");
    case Reaction::NewGame: return QStringLiteral("新的一局");
    case Reaction::Thinking: return QStringLiteral("AI 思考中");
    case Reaction::Win: return QStringLiteral("AI 获胜");
    case Reaction::Lose: return QStringLiteral("玩家获胜");
    case Reaction::Draw: return QStringLiteral("平局");
    case Reaction::Undo: return QStringLiteral("悔棋成功");
    case Reaction::HardLoss: return QStringLiteral("战胜困难 AI");
    case Reaction::WinStreak: return QStringLiteral("AI 连胜");
    case Reaction::LoseStreak: return QStringLiteral("玩家连胜");
    }
    return {};
}

#ifdef Q_OS_WIN
// PlaySound uses the memory buffer asynchronously. Scale the PCM samples so the
// individual cue's volume can change without changing the Windows mixer.
bool scaleWave(QByteArray& wave, int volume)
{
    if (wave.size() < 12 || wave.first(4) != "RIFF" || wave.sliced(8, 4) != "WAVE") {
        return false;
    }
    bool pcm16 = false;
    for (qsizetype offset = 12; offset + 8 <= wave.size();) {
        const char* header = wave.constData() + offset;
        const auto chunkLength = static_cast<qsizetype>(qFromLittleEndian<quint32>(header + 4));
        const auto start = offset + 8;
        if (chunkLength > wave.size() - start) {
            return false;
        }
        if (wave.sliced(offset, 4) == "fmt " && chunkLength >= 16) {
            pcm16 = qFromLittleEndian<quint16>(wave.constData() + start) == 1
                && qFromLittleEndian<quint16>(wave.constData() + start + 14) == 16;
        } else if (wave.sliced(offset, 4) == "data" && pcm16 && chunkLength > 0 && chunkLength % 2 == 0) {
            auto* samples = wave.data() + start;
            for (qsizetype index = 0; index < chunkLength; index += 2) {
                const auto sample = qFromLittleEndian<qint16>(samples + index);
                qToLittleEndian<qint16>(static_cast<qint16>(sample * volume / 100), samples + index);
            }
            return true;
        }
        offset = start + chunkLength + (chunkLength % 2);
    }
    return false;
}
#endif

} // namespace

MascotPanel::MascotPanel(QWidget* parent)
    : QFrame(parent), assets_(QStringLiteral(":/gomoku/mascot")), movie_(new QMovie(this))
{
    setObjectName(QStringLiteral("mascotPanel"));
    setAccessibleName(QStringLiteral("角色互动"));
    assets_.loadPersonal(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("mascot-local")));

    auto* portraitSlot = new QWidget;
    portraitSlot->setObjectName(QStringLiteral("mascotArtwork"));
    portraitSlot->setFixedHeight(portraitSize.height());
    artwork_ = new QStackedLayout(portraitSlot);
    artwork_->setContentsMargins(0, 0, 0, 0);
    portrait_ = new MascotPortrait;
    portrait_->setMinimumSize(0, 0);
    media_ = new QLabel;
    media_->setAlignment(Qt::AlignCenter);
    artwork_->addWidget(portrait_);
    artwork_->addWidget(media_);

    stateLabel_ = new QLabel;
    stateLabel_->setObjectName(QStringLiteral("mascotStatus"));
    stateLabel_->setWordWrap(true);
    roleLabel_ = new QLabel;
    roleLabel_->setObjectName(QStringLiteral("subtle"));
    subtitle_ = new QLabel;
    subtitle_->setTextFormat(Qt::PlainText);
    subtitle_->setWordWrap(true);
    skip_ = new QPushButton(QStringLiteral("跳过"));
    skip_->setObjectName(QStringLiteral("mascotSkip"));
    skip_->setAccessibleName(QStringLiteral("跳过角色反馈"));
    connect(skip_, &QPushButton::clicked, this, &MascotPanel::skipRequested);
    clipTimer_.setSingleShot(true);
    connect(&clipTimer_, &QTimer::timeout, this, [this] {
        movie_->setPaused(true);
        stopSound();
    });

    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    header->addWidget(stateLabel_);
    header->addWidget(roleLabel_);
    header->addStretch();
    header->addWidget(skip_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(11, 7, 11, 5);
    layout->setSpacing(2);
    layout->addLayout(header);
    layout->addWidget(portraitSlot);
    layout->addWidget(subtitle_);
    clip_ = assets_.pick(reaction_, options_.teasing);
    refreshPresentation();
}

MascotPanel::~MascotPanel()
{
    stopSound();
}

bool MascotPanel::supportsSound()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

void MascotPanel::setPreferences(const game::MascotSettings& options)
{
    if (!options.enabled || !options.sound || options.volume != options_.volume) {
        stopSound();
    }
    if (options.teasing != options_.teasing) {
        clip_ = assets_.pick(reaction_, options.teasing);
    }
    options_ = options;
    if (finale_ && (!options_.animated || !options_.enabled)) {
        finale_->hide();
    }
    setVisible(options_.enabled);
    refreshPresentation();
}

void MascotPanel::present(mascot::Reaction reaction, bool animate)
{
    const bool newPresentation = reaction != reaction_ || (animate && !playing_);
    if (newPresentation) {
        clip_ = assets_.pick(reaction, options_.teasing);
    }
    stopSound();
    reaction_ = reaction;
    playing_ = animate;
    const bool fullScreen = isVisible() && options_.enabled && options_.animated && playing_ && isDecisiveResult(reaction_);
    if (fullScreen && newPresentation) {
        if (!finale_) {
            finale_ = new MascotFinale(this);
            connect(finale_, &MascotFinale::skipRequested, this, &MascotPanel::skipRequested);
        }
        finale_->showReaction(reaction_, status(reaction_), clip_ ? clip_->image : QString{});
    } else if (!fullScreen && finale_) {
        finale_->hide();
    }
    refreshPresentation();
    if (newPresentation && animate && isVisible()) {
        startSound();
    }
}

void MascotPanel::hideEvent(QHideEvent* event)
{
    if (finale_) {
        finale_->hide();
    }
    clipTimer_.stop();
    movie_->stop();
    portrait_->setReaction(reaction_, false);
    stopSound();
    QFrame::hideEvent(event);
}

void MascotPanel::showEvent(QShowEvent* event)
{
    QFrame::showEvent(event);
    refreshPresentation();
}

void MascotPanel::refreshPresentation()
{
    stateLabel_->setText(status(reaction_));
    roleLabel_->setText(originalRole(reaction_));
    subtitle_->clear();
    skip_->setVisible(playing_ && reaction_ != Reaction::Thinking);
    refreshArtwork();
    subtitle_->setVisible(!subtitle_->text().isEmpty());
}

void MascotPanel::refreshArtwork()
{
    clipTimer_.stop();
    movie_->stop();
    const bool motion = isVisible() && playing_ && options_.animated && (!finale_ || !finale_->isVisible());
    portrait_->setReaction(reaction_, false);
    if (clip_ && !clip_->image.isEmpty()) {
        QImageReader image(clip_->image);
        const auto size = image.size().scaled(portraitSize, Qt::KeepAspectRatio);
        if (image.supportsAnimation()) {
            movie_->setFileName(clip_->image);
            movie_->setScaledSize(size);
            if (movie_->jumpToFrame(0)) {
                media_->setMovie(movie_);
                artwork_->setCurrentWidget(media_);
                roleLabel_->setText(clip_->role);
                if (motion) {
                    movie_->start();
                    if (reaction_ != Reaction::Thinking) {
                        clipTimer_.start(clip_->durationMs);
                    }
                }
                if (options_.subtitles) {
                    subtitle_->setText(clip_->subtitle);
                }
                return;
            }
        } else {
            image.setScaledSize(size);
            const auto pixmap = QPixmap::fromImage(image.read());
            if (!pixmap.isNull()) {
                media_->setPixmap(pixmap);
                artwork_->setCurrentWidget(media_);
                roleLabel_->setText(clip_->role);
                if (options_.subtitles) {
                    subtitle_->setText(clip_->subtitle);
                }
                return;
            }
        }
    }
    artwork_->setCurrentWidget(portrait_);
    portrait_->setReaction(reaction_, motion);
}

void MascotPanel::startSound()
{
#ifdef Q_OS_WIN
    if (!options_.sound || options_.volume == 0 || !clip_ || clip_->audio.isEmpty()
        || QGuiApplication::platformName() == QStringLiteral("offscreen")) {
        return;
    }
    QFile file(clip_->audio);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 2 * 1024 * 1024) {
        return;
    }
    pcm_ = file.readAll();
    if (scaleWave(pcm_, options_.volume)
        && PlaySoundW(reinterpret_cast<LPCWSTR>(pcm_.constData()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) {
        if (options_.subtitles && !clip_->subtitle.isEmpty()) {
            subtitle_->setText(clip_->subtitle);
            subtitle_->show();
        }
    } else {
        pcm_.clear();
    }
#endif
}

void MascotPanel::stopSound()
{
#ifdef Q_OS_WIN
    if (!pcm_.isEmpty()) {
        PlaySoundW(nullptr, nullptr, 0);
        pcm_.clear();
    }
#endif
}

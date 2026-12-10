#include "services/SettingsService.h"

#include <QMetaType>
#include <QSettings>
#include <limits>

namespace game {
namespace {

int intSetting(const QSettings& settings, const QString& key, int minimum, int maximum, int fallback)
{
    bool valid = false;
    const int value = settings.value(key).toInt(&valid);
    return valid && value >= minimum && value <= maximum ? value : fallback;
}

bool boolSetting(const QSettings& settings, const QString& key, bool fallback)
{
    const QVariant value = settings.value(key);
    if (value.metaType().id() == QMetaType::Bool) {
        return value.toBool();
    }
    const QString text = value.toString().toLower();
    if (text == QStringLiteral("true") || text == QStringLiteral("1")) {
        return true;
    }
    if (text == QStringLiteral("false") || text == QStringLiteral("0")) {
        return false;
    }
    return fallback;
}

} // namespace

AppSettings SettingsService::load()
{
    QSettings settings;
    AppSettings result;
    result.defaults.human = static_cast<gomoku::Player>(intSetting(settings, QStringLiteral("game/human"),
        1, 2, static_cast<int>(result.defaults.human)));
    result.defaults.difficulty = static_cast<gomoku::Difficulty>(intSetting(settings, QStringLiteral("game/difficulty"),
        0, 2, static_cast<int>(result.defaults.difficulty)));
    result.defaults.budgetMs = intSetting(settings, QStringLiteral("game/budgetMs"),
        1, std::numeric_limits<int>::max(), result.defaults.budgetMs);
    result.defaults.showCandidates = boolSetting(settings, QStringLiteral("game/showCandidates"), result.defaults.showCandidates);
    result.soundEnabled = boolSetting(settings, QStringLiteral("game/soundEnabled"), result.soundEnabled);
    result.mascot.enabled = boolSetting(settings, QStringLiteral("mascot/enabled"), result.mascot.enabled);
    result.mascot.animated = boolSetting(settings, QStringLiteral("mascot/animated"), result.mascot.animated);
    result.mascot.subtitles = boolSetting(settings, QStringLiteral("mascot/subtitles"), result.mascot.subtitles);
    result.mascot.sound = boolSetting(settings, QStringLiteral("mascot/sound"), result.mascot.sound);
    result.mascot.teasing = boolSetting(settings, QStringLiteral("mascot/teasing"), result.mascot.teasing);
    result.mascot.volume = intSetting(settings, QStringLiteral("mascot/volume"), 0, 100, result.mascot.volume);
    return result;
}

bool SettingsService::save(const AppSettings& app)
{
    QSettings settings;
    settings.setValue(QStringLiteral("game/human"), static_cast<int>(app.defaults.human));
    settings.setValue(QStringLiteral("game/difficulty"), static_cast<int>(app.defaults.difficulty));
    settings.setValue(QStringLiteral("game/budgetMs"), app.defaults.budgetMs);
    settings.setValue(QStringLiteral("game/showCandidates"), app.defaults.showCandidates);
    settings.setValue(QStringLiteral("game/soundEnabled"), app.soundEnabled);
    settings.setValue(QStringLiteral("mascot/enabled"), app.mascot.enabled);
    settings.setValue(QStringLiteral("mascot/animated"), app.mascot.animated);
    settings.setValue(QStringLiteral("mascot/subtitles"), app.mascot.subtitles);
    settings.setValue(QStringLiteral("mascot/sound"), app.mascot.sound);
    settings.setValue(QStringLiteral("mascot/teasing"), app.mascot.teasing);
    settings.setValue(QStringLiteral("mascot/volume"), app.mascot.volume);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

} // namespace game

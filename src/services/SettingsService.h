#pragma once

#include "core/GameState.h"

namespace game {

struct MascotSettings {
    bool enabled = true;
    bool animated = true;
    bool subtitles = true;
    bool sound = true;
    bool teasing = false;
    int volume = 22;
};

struct AppSettings {
    GameOptions defaults;
    bool soundEnabled = false;
    MascotSettings mascot;
};

class SettingsService {
public:
    static AppSettings load();
    static bool save(const AppSettings& settings);
};

} // namespace game

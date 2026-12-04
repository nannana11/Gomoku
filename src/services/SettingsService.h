#pragma once

#include "core/GameState.h"

namespace game {

struct AppSettings {
    GameOptions defaults;
    bool soundEnabled = false;
};

class SettingsService {
public:
    static AppSettings load();
    static bool save(const AppSettings& settings);
};

} // namespace game

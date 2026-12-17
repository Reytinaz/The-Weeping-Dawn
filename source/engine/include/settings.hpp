#ifndef SETTINGS_HPP
#define SETTINGS_HPP

#include <string>

struct GameSettings {
    float mouse_sensivity = 0.4f;
    float view_distance = 0.75f;
    float fov = 65.0f;
    float gamma = 1.0f;
    float texuresSize = 0.4f;
    bool invert_y = false;
    bool shadowsEnabled = true;
    bool vsync = true;
    int fpsLimit = 60; // 0 = unlimited
    bool showHieararchy = false;
    bool freeCameraEnabled = false;

    void clamp();
    void resetDefaults();
    bool load(const std::string& path = "assets/data/settings.json");
    bool save(const std::string& path = "assets/data/settings.json") const;
};

using userSettings = GameSettings;

#endif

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
    int shadowsQuality = 2; // 0 = off, 1 = low, 2 = medium, 3 = high
    int cloudsQuality = 2; // 0 = off, 1 = low, 2 = medium, 3 = high
    int giQuality = 1; // 0 = off, 1 = low, 2 = medium, 3 = high
    int antiAliasingLevel = 2; // 1 - 3
    bool vsync = true;
    int fpsLimit = 60; // 0 = unlimited
    bool showHieararchy = false;
    bool freeCameraEnabled = false;
    bool wireframeRendering = false;

    void clamp();
    void resetDefaults();
    bool load(const std::string& path = "assets/data/settings.json");
    bool save(const std::string& path = "assets/data/settings.json") const;
};

using userSettings = GameSettings;

#endif

#include "settings.hpp"
#include "nlohmann/json.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>

using json = nlohmann::json;

void GameSettings::clamp() {
    mouse_sensivity = std::clamp(mouse_sensivity, 0.05f, 2.0f);
    view_distance = std::clamp(view_distance, 0.25f, 1.5f);
    fov = std::clamp(fov, 45.0f, 100.0f);
    gamma = std::clamp(gamma, 0.6f, 2.2f);
    texuresSize = std::clamp(texuresSize, 0.1f, 2.0f);
    shadowsQuality = std::clamp(shadowsQuality, 0, 3);
    cloudsQuality = std::clamp(cloudsQuality, 0, 3);
    giQuality = std::clamp(giQuality, 0, 3);
    antiAliasingLevel = std::clamp(antiAliasingLevel, 1, 3);
    if (fpsLimit < 0) fpsLimit = 0;
    if (fpsLimit > 360) fpsLimit = 360;
}

void GameSettings::resetDefaults() {
    *this = GameSettings();
}

bool GameSettings::load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        clamp();
        return false;
    }

    try {
        json j;
        file >> j;
        if (!j.is_object()) {
            clamp();
            return false;
        }
        mouse_sensivity = j.value("mouse_sensivity", mouse_sensivity);
        view_distance = j.value("view_distance", view_distance);
        fov = j.value("fov", fov);
        gamma = j.value("gamma", gamma);
        texuresSize = j.value("texuresSize", texuresSize);
        invert_y = j.value("invert_y", invert_y);
        if (j.contains("shadowsQuality")) {
            shadowsQuality = j.value("shadowsQuality", shadowsQuality);
        }
        else if (j.contains("shadowsEnabled")) {
            shadowsQuality = j.value("shadowsEnabled", true) ? 2 : 0;
        }
        cloudsQuality = j.value("cloudsQuality", cloudsQuality);
        giQuality = j.value("giQuality", giQuality);
        antiAliasingLevel = j.value("antiAliasingLevel", antiAliasingLevel);
        vsync = j.value("vsync", vsync);
        fpsLimit = j.value("fpsLimit", fpsLimit);
        showHieararchy = j.value("showHieararchy", showHieararchy);
        freeCameraEnabled = j.value("freeCameraEnabled", freeCameraEnabled);
        wireframeRendering = j.value("wireframeRendering", wireframeRendering);
        clamp();
        return true;
    }
    catch (...) {
        clamp();
        return false;
    }
}

bool GameSettings::save(const std::string& path) const {
    GameSettings sanitized = *this;
    sanitized.clamp();

    std::error_code ec;
    std::filesystem::path p(path);
    if (p.has_parent_path()) {
        std::filesystem::create_directories(p.parent_path(), ec);
    }

    json j;
    j["mouse_sensivity"] = sanitized.mouse_sensivity;
    j["view_distance"] = sanitized.view_distance;
    j["fov"] = sanitized.fov;
    j["gamma"] = sanitized.gamma;
    j["texuresSize"] = sanitized.texuresSize;
    j["invert_y"] = sanitized.invert_y;
    j["shadowsQuality"] = sanitized.shadowsQuality;
    j["cloudsQuality"] = sanitized.cloudsQuality;
    j["giQuality"] = sanitized.giQuality;
    j["antiAliasingLevel"] = sanitized.antiAliasingLevel;
    j["vsync"] = sanitized.vsync;
    j["fpsLimit"] = sanitized.fpsLimit;
    j["showHieararchy"] = sanitized.showHieararchy;
    j["freeCameraEnabled"] = sanitized.freeCameraEnabled;
    j["wireframeRendering"] = sanitized.wireframeRendering;

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }
    file << j.dump(2);
    return file.good();
}

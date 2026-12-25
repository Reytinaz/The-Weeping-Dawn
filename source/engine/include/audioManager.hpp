#ifndef AUDIO_MANAGER_HPP
#define AUDIO_MANAGER_HPP

#include "Sound.hpp"
#include "camera.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class AudioManager {
public:
    static constexpr size_t MAX_ONE_SHOT_VOICES = 32;

    AudioManager();
    ~AudioManager();

    AudioManager(const AudioManager&) = delete;
    AudioManager& operator=(const AudioManager&) = delete;

    void update(const std::vector<std::shared_ptr<Sound>>& sounds,
                const Camera* camera, float dt, bool gamePaused);

    void stopAll();
    void clear();
    void clearBufferCache();
    void removeSound(const std::shared_ptr<Sound>& sound);

    bool preloadSound(const std::string& path);

    bool playOneShot(const std::string& path,
                     const Vector3& worldPos = Vector3(0.0f, 0.0f, 0.0f),
                     float volume = 100.0f,
                     float pitch = 1.0f,
                     bool spatial = true,
                     float minDistance = 2.0f,
                     float attenuation = 1.0f,
                     const std::string& group = "SFX");

    void setMasterVolume(float volume);
    float getMasterVolume() const { return masterVolume; }

    void setGroupVolume(const std::string& group, float multiplier);
    float getGroupVolume(const std::string& group) const;

    size_t getActiveVoiceCount() const;
    size_t getActiveOneShotCount() const;

private:
    float masterVolume = 100.0f; // [0, 100]
    std::unordered_map<std::string, float> groupVolumes;

    Vector3 prevListenerPos;
    bool hasListenerPos = false;

    struct Impl;
    std::unique_ptr<Impl> impl;
};

#endif

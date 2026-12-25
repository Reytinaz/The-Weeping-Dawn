#ifndef SOUND_INSTANCE_HPP
#define SOUND_INSTANCE_HPP

#include "instance.hpp"
#include "vector3.hpp"
#include <cstdint>
#include <string>

enum class SoundStatus {
    STOPPED,
    PAUSED,
    PLAYING
};

class Sound : public Instance {
public:
    Vector3 position;
    Vector3 direction;
    bool spatial = true;
    float minDistance = 2.0f;
    float maxDistance = 60.0f;
    float attenuation = 1.0f;
    float dopplerFactor = 1.0f;
    float innerConeAngle = 360.0f; // degrees
    float outerConeAngle = 360.0f; // degrees
    float outerConeGain = 1.0f;

    std::string soundPath;
    bool streaming = false;   // false = cached SoundBuffer, true = streamed Music
    bool looping = false;
    bool playOnStart = false;
    float volume = 100.0f;    // [0, 100]
    float pitch = 1.0f;       // [0.1, 4.0]
    float pan = 0.0f;         // [-1, 1] for non-spatial sounds
    std::string group = "SFX";

    // Runtime playback commands consumed by AudioManager::update().
    uint32_t pendingPlayCount = 0;
    bool pendingRestart = true;
    bool pendingPause = false;
    bool pendingStop = false;
    bool pendingSeek = false;
    float pendingSeekSeconds = 0.0f;
    bool startTriggered = false;

    // Runtime state synced back by AudioManager::update().
    SoundStatus status = SoundStatus::STOPPED;
    float playingOffset = 0.0f;
    float duration = 0.0f;

    explicit Sound(const std::string& name = "Sound");

    Vector3 getWorldPosition() const;
    Vector3 getWorldDirection() const;

    void play(bool restart = true);
    void pause();
    void stop();
    void seek(float seconds);

    bool isPlaying() const { return status == SoundStatus::PLAYING; }
    bool isPaused() const { return status == SoundStatus::PAUSED; }
    bool isStopped() const { return status == SoundStatus::STOPPED; }
    float getPlayingOffset() const { return playingOffset; }
    float getDuration() const { return duration; }

    void setSoundPath(const std::string& path);
};

#endif

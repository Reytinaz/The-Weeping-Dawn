#include "audioManager.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

#ifndef TWD_NO_AUDIO
#include <SFML/Audio.hpp>

namespace {
sf::Vector3f toSfVec3(const Vector3& v) {
    return sf::Vector3f(v.x, v.y, v.z);
}

SoundStatus toEngineStatus(sf::SoundSource::Status st) {
    switch (st) {
    case sf::SoundSource::Status::Playing: return SoundStatus::PLAYING;
    case sf::SoundSource::Status::Paused:  return SoundStatus::PAUSED;
    default:                               return SoundStatus::STOPPED;
    }
}

Vector3 clampVelocity(const Vector3& v, float maxSpeed = 80.0f) {
    const float lenSq = v.lengthSquared();
    if (lenSq <= maxSpeed * maxSpeed || lenSq <= 1e-12f) return v;
    return v * (maxSpeed / std::sqrt(lenSq));
}

bool shouldPauseOnGamePause(const std::string& group) {
    return group != "UI" && group != "Music";
}
} // namespace

struct AudioManager::Impl {
    struct SoundVoice {
        std::weak_ptr<Sound> owner;
        std::string loadedPath;
        bool isStreaming = false;
        std::shared_ptr<sf::SoundBuffer> buffer;
        std::unique_ptr<sf::Sound> sound;
        std::unique_ptr<sf::Music> music;
        bool seenThisFrame = false;
        bool autoPausedByGame = false;
        Vector3 prevWorldPos;
        bool hasPrevPos = false;
    };

    struct OneShotVoice {
        std::shared_ptr<sf::SoundBuffer> buffer;
        std::unique_ptr<sf::Sound> sound;
        std::string group;
        float baseVolume = 100.0f;
        bool autoPausedByGame = false;
    };

    std::unordered_map<std::string, std::shared_ptr<sf::SoundBuffer>> bufferCache;
    std::unordered_map<const Sound*, SoundVoice> voices;
    std::vector<OneShotVoice> oneShots;

    std::shared_ptr<sf::SoundBuffer> loadOrGetBuffer(const std::string& path) {
        if (path.empty()) return nullptr;
        auto it = bufferCache.find(path);
        if (it != bufferCache.end()) {
            return it->second;
        }
        auto buffer = std::make_shared<sf::SoundBuffer>();
        if (!buffer->loadFromFile(path)) {
            std::cerr << "Failed to load sound: " << path << std::endl;
            bufferCache[path] = nullptr;
            return nullptr;
        }
        bufferCache[path] = buffer;
        return buffer;
    }

    void applySoundProperties(SoundVoice& voice, const Sound& src, float groupMul,
                              const Vector3& worldPos, const Vector3& worldDir,
                              const Vector3& velocity) const {
        sf::SoundSource* source = voice.isStreaming
            ? static_cast<sf::SoundSource*>(voice.music.get())
            : static_cast<sf::SoundSource*>(voice.sound.get());
        if (!source) return;

        const float effectiveVol = std::clamp(src.volume * groupMul, 0.0f, 100.0f);
        const float pitch = std::clamp(src.pitch, 0.1f, 4.0f);
        const float minDist = std::max(src.minDistance, 0.01f);
        const float maxDist = std::max(src.maxDistance, minDist + 0.01f);
        const float innerDeg = std::clamp(src.innerConeAngle, 0.0f, 360.0f);
        const float outerDeg = std::clamp(std::max(src.outerConeAngle, innerDeg), 0.0f, 360.0f);

        source->setVolume(effectiveVol);
        source->setPitch(pitch);
        source->setPan(std::clamp(src.pan, -1.0f, 1.0f));
        source->setSpatializationEnabled(src.spatial);
        source->setRelativeToListener(!src.spatial);

        if (src.spatial) {
            source->setPosition(toSfVec3(worldPos));
            source->setDirection(toSfVec3(worldDir));
            source->setVelocity(toSfVec3(velocity));
            source->setMinDistance(minDist);
            source->setMaxDistance(maxDist);
            source->setAttenuation(std::max(0.0f, src.attenuation));
            source->setDopplerFactor(std::max(0.0f, src.dopplerFactor));
            source->setCone(sf::SoundSource::Cone{
                sf::degrees(innerDeg),
                sf::degrees(outerDeg),
                std::clamp(src.outerConeGain, 0.0f, 1.0f)
            });
        }
        else {
            source->setPosition(sf::Vector3f(0.0f, 0.0f, 0.0f));
            source->setVelocity(sf::Vector3f(0.0f, 0.0f, 0.0f));
        }

        if (voice.isStreaming && voice.music) {
            voice.music->setLooping(src.looping);
        }
        else if (voice.sound) {
            voice.sound->setLooping(src.looping);
        }
    }
};

AudioManager::AudioManager()
    : impl(std::make_unique<Impl>()) {
}

AudioManager::~AudioManager() {
    clear();
}

void AudioManager::setMasterVolume(float volume) {
    masterVolume = std::clamp(volume, 0.0f, 100.0f);
    sf::Listener::setGlobalVolume(masterVolume);
}

void AudioManager::setGroupVolume(const std::string& group, float multiplier) {
    groupVolumes[group] = std::clamp(multiplier, 0.0f, 1.0f);
}

float AudioManager::getGroupVolume(const std::string& group) const {
    auto it = groupVolumes.find(group);
    if (it != groupVolumes.end()) {
        return it->second;
    }
    return 1.0f;
}

bool AudioManager::preloadSound(const std::string& path) {
    return impl && impl->loadOrGetBuffer(path) != nullptr;
}

bool AudioManager::playOneShot(const std::string& path, const Vector3& worldPos,
                               float volume, float pitch, bool spatial,
                               float minDistance, float attenuation, const std::string& group) {
    if (!impl) return false;
    auto buffer = impl->loadOrGetBuffer(path);
    if (!buffer) return false;

    impl->oneShots.erase(
        std::remove_if(impl->oneShots.begin(), impl->oneShots.end(),
            [](const Impl::OneShotVoice& v) {
                return !v.sound || v.sound->getStatus() == sf::SoundSource::Status::Stopped;
            }),
        impl->oneShots.end()
    );

    if (impl->oneShots.size() >= MAX_ONE_SHOT_VOICES) {
        impl->oneShots.erase(impl->oneShots.begin());
    }

    Impl::OneShotVoice v;
    v.buffer = buffer;
    v.sound = std::make_unique<sf::Sound>(*buffer);
    v.group = group;
    v.baseVolume = std::clamp(volume, 0.0f, 100.0f);

    v.sound->setVolume(std::clamp(v.baseVolume * getGroupVolume(group), 0.0f, 100.0f));
    v.sound->setPitch(std::clamp(pitch, 0.1f, 4.0f));
    v.sound->setSpatializationEnabled(spatial);
    v.sound->setRelativeToListener(!spatial);
    if (spatial) {
        v.sound->setPosition(toSfVec3(worldPos));
        v.sound->setMinDistance(std::max(minDistance, 0.01f));
        v.sound->setAttenuation(std::max(0.0f, attenuation));
    }
    else {
        v.sound->setPosition(sf::Vector3f(0.0f, 0.0f, 0.0f));
    }
    v.sound->play();
    impl->oneShots.push_back(std::move(v));
    return true;
}

void AudioManager::update(const std::vector<std::shared_ptr<Sound>>& sounds,
                          const Camera* camera, float dt, bool gamePaused) {
    if (!impl) return;
    const float safeDt = std::max(dt, 1e-4f);
    sf::Listener::setGlobalVolume(masterVolume);

    if (camera) {
        sf::Listener::setPosition(toSfVec3(camera->position));
        Vector3 fwd = camera->forward();
        if (fwd.lengthSquared() < 1e-8f) fwd = Vector3(0.0f, 0.0f, -1.0f);
        Vector3 up = camera->up();
        if (up.lengthSquared() < 1e-8f) up = Vector3(0.0f, 1.0f, 0.0f);
        sf::Listener::setDirection(toSfVec3(fwd));
        sf::Listener::setUpVector(toSfVec3(up));

        if (hasListenerPos) {
            Vector3 vel = clampVelocity((camera->position - prevListenerPos) / safeDt);
            sf::Listener::setVelocity(toSfVec3(vel));
        }
        else {
            sf::Listener::setVelocity(sf::Vector3f(0.0f, 0.0f, 0.0f));
            hasListenerPos = true;
        }
        prevListenerPos = camera->position;
    }

    for (auto& [key, voice] : impl->voices) {
        (void)key;
        voice.seenThisFrame = false;
    }

    for (const auto& s : sounds) {
        if (!s) continue;
        auto& voice = impl->voices[s.get()];
        voice.owner = s;
        voice.seenThisFrame = true;

        if (s->soundPath.empty()) {
            if (voice.sound) { voice.sound->stop(); voice.sound.reset(); }
            if (voice.music) { voice.music->stop(); voice.music.reset(); }
            voice.buffer.reset();
            voice.loadedPath.clear();
            s->status = SoundStatus::STOPPED;
            s->playingOffset = 0.0f;
            s->duration = 0.0f;
            s->pendingPlayCount = 0;
            s->pendingPause = false;
            s->pendingStop = false;
            s->pendingSeek = false;
            continue;
        }

        const bool needsReload = (voice.loadedPath != s->soundPath) || (voice.isStreaming != s->streaming);
        if (needsReload) {
            if (voice.sound) { voice.sound->stop(); voice.sound.reset(); }
            if (voice.music) { voice.music->stop(); voice.music.reset(); }
            voice.buffer.reset();
            voice.loadedPath = s->soundPath;
            voice.isStreaming = s->streaming;
            voice.autoPausedByGame = false;

            if (s->streaming) {
                auto music = std::make_unique<sf::Music>();
                if (music->openFromFile(s->soundPath)) {
                    s->duration = music->getDuration().asSeconds();
                    voice.music = std::move(music);
                }
                else {
                    std::cerr << "Failed to open streaming sound: " << s->soundPath << std::endl;
                    s->duration = 0.0f;
                }
            }
            else {
                auto buf = impl->loadOrGetBuffer(s->soundPath);
                if (buf) {
                    voice.buffer = buf;
                    voice.sound = std::make_unique<sf::Sound>(*buf);
                    s->duration = buf->getDuration().asSeconds();
                }
                else {
                    s->duration = 0.0f;
                }
            }
        }

        sf::SoundSource* source = voice.isStreaming
            ? static_cast<sf::SoundSource*>(voice.music.get())
            : static_cast<sf::SoundSource*>(voice.sound.get());
        if (!source) {
            s->status = SoundStatus::STOPPED;
            s->pendingPlayCount = 0;
            s->pendingPause = false;
            s->pendingStop = false;
            s->pendingSeek = false;
            continue;
        }

        const Vector3 worldPos = s->getWorldPosition();
        const Vector3 worldDir = s->getWorldDirection();
        Vector3 vel(0.0f, 0.0f, 0.0f);
        if (voice.hasPrevPos) {
            vel = clampVelocity((worldPos - voice.prevWorldPos) / safeDt);
        }
        voice.prevWorldPos = worldPos;
        voice.hasPrevPos = true;

        impl->applySoundProperties(voice, *s, getGroupVolume(s->group), worldPos, worldDir, vel);

        if (s->playOnStart && !s->startTriggered && !gamePaused) {
            s->startTriggered = true;
            s->play(true);
        }

        if (s->pendingStop) {
            source->stop();
            voice.autoPausedByGame = false;
            s->pendingStop = false;
        }
        else if (s->pendingPause) {
            source->pause();
            voice.autoPausedByGame = false;
            s->pendingPause = false;
        }
        else if (s->pendingPlayCount > 0) {
            const bool isPlayingNow = (source->getStatus() == sf::SoundSource::Status::Playing);
            if (!isPlayingNow || s->pendingRestart) {
                if (s->pendingRestart && isPlayingNow) {
                    source->stop();
                }
                source->play();
            }
            voice.autoPausedByGame = false;
            s->pendingPlayCount = 0;
        }

        if (s->pendingSeek) {
            const sf::Time target = sf::seconds(std::max(0.0f, s->pendingSeekSeconds));
            if (voice.isStreaming && voice.music) {
                voice.music->setPlayingOffset(target);
            }
            else if (voice.sound) {
                voice.sound->setPlayingOffset(target);
            }
            s->pendingSeek = false;
        }

        if (shouldPauseOnGamePause(s->group)) {
            if (gamePaused && source->getStatus() == sf::SoundSource::Status::Playing) {
                source->pause();
                voice.autoPausedByGame = true;
            }
            else if (!gamePaused && voice.autoPausedByGame) {
                source->play();
                voice.autoPausedByGame = false;
            }
        }

        s->status = toEngineStatus(source->getStatus());
        if (voice.isStreaming && voice.music) {
            s->playingOffset = voice.music->getPlayingOffset().asSeconds();
            s->duration = voice.music->getDuration().asSeconds();
        }
        else if (voice.sound) {
            s->playingOffset = voice.sound->getPlayingOffset().asSeconds();
        }
    }

    for (auto it = impl->oneShots.begin(); it != impl->oneShots.end(); ) {
        if (!it->sound || it->sound->getStatus() == sf::SoundSource::Status::Stopped) {
            it = impl->oneShots.erase(it);
            continue;
        }
        it->sound->setVolume(std::clamp(it->baseVolume * getGroupVolume(it->group), 0.0f, 100.0f));
        if (shouldPauseOnGamePause(it->group)) {
            if (gamePaused && it->sound->getStatus() == sf::SoundSource::Status::Playing) {
                it->sound->pause();
                it->autoPausedByGame = true;
            }
            else if (!gamePaused && it->autoPausedByGame) {
                it->sound->play();
                it->autoPausedByGame = false;
            }
        }
        ++it;
    }

    for (auto it = impl->voices.begin(); it != impl->voices.end(); ) {
        if (!it->second.seenThisFrame || it->second.owner.expired()) {
            if (it->second.sound) it->second.sound->stop();
            if (it->second.music) it->second.music->stop();
            it = impl->voices.erase(it);
        }
        else {
            ++it;
        }
    }
}

void AudioManager::stopAll() {
    if (!impl) return;
    for (auto& [key, voice] : impl->voices) {
        (void)key;
        if (voice.sound) voice.sound->stop();
        if (voice.music) voice.music->stop();
        voice.autoPausedByGame = false;
        if (auto s = voice.owner.lock()) {
            s->status = SoundStatus::STOPPED;
            s->playingOffset = 0.0f;
            s->pendingPlayCount = 0;
        }
    }
    for (auto& v : impl->oneShots) {
        if (v.sound) v.sound->stop();
    }
    impl->oneShots.clear();
}

void AudioManager::clear() {
    if (!impl) return;
    stopAll();
    impl->voices.clear();
    impl->oneShots.clear();
    hasListenerPos = false;
}

void AudioManager::clearBufferCache() {
    if (impl) impl->bufferCache.clear();
}

void AudioManager::removeSound(const std::shared_ptr<Sound>& sound) {
    if (!impl || !sound) return;
    auto it = impl->voices.find(sound.get());
    if (it != impl->voices.end()) {
        if (it->second.sound) it->second.sound->stop();
        if (it->second.music) it->second.music->stop();
        impl->voices.erase(it);
    }
    sound->status = SoundStatus::STOPPED;
}

size_t AudioManager::getActiveVoiceCount() const {
    if (!impl) return 0;
    size_t count = 0;
    for (const auto& [key, voice] : impl->voices) {
        (void)key;
        const sf::SoundSource* src = voice.isStreaming
            ? static_cast<const sf::SoundSource*>(voice.music.get())
            : static_cast<const sf::SoundSource*>(voice.sound.get());
        if (src && src->getStatus() == sf::SoundSource::Status::Playing) {
            ++count;
        }
    }
    return count;
}

size_t AudioManager::getActiveOneShotCount() const {
    return impl ? impl->oneShots.size() : 0;
}

#else

struct AudioManager::Impl {};

AudioManager::AudioManager() : impl(std::make_unique<Impl>()) {}
AudioManager::~AudioManager() { clear(); }

void AudioManager::setMasterVolume(float volume) {
    masterVolume = std::clamp(volume, 0.0f, 100.0f);
}

void AudioManager::setGroupVolume(const std::string& group, float multiplier) {
    groupVolumes[group] = std::clamp(multiplier, 0.0f, 1.0f);
}

float AudioManager::getGroupVolume(const std::string& group) const {
    auto it = groupVolumes.find(group);
    return (it != groupVolumes.end()) ? it->second : 1.0f;
}

bool AudioManager::preloadSound(const std::string&) { return false; }

bool AudioManager::playOneShot(const std::string&, const Vector3&, float, float, bool, float, float, const std::string&) {
    return false;
}

void AudioManager::update(const std::vector<std::shared_ptr<Sound>>& sounds,
                          const Camera*, float, bool) {
    for (const auto& s : sounds) {
        if (!s) continue;
        if (s->pendingStop) { s->status = SoundStatus::STOPPED; s->pendingStop = false; }
        else if (s->pendingPause) { s->status = SoundStatus::PAUSED; s->pendingPause = false; }
        else if (s->pendingPlayCount > 0) { s->status = SoundStatus::PLAYING; s->pendingPlayCount = 0; }
        if (s->pendingSeek) { s->playingOffset = s->pendingSeekSeconds; s->pendingSeek = false; }
    }
}

void AudioManager::stopAll() {}
void AudioManager::clear() {}
void AudioManager::clearBufferCache() {}
void AudioManager::removeSound(const std::shared_ptr<Sound>&) {}
size_t AudioManager::getActiveVoiceCount() const { return 0; }
size_t AudioManager::getActiveOneShotCount() const { return 0; }

#endif

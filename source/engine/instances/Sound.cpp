#include "Sound.hpp"
#include "Object3D.hpp"
#include "SourceLight.hpp"
#include "ParticleEmitter.hpp"
#include <algorithm>

Sound::Sound(const std::string& name)
    : Instance(name, "Sound")
    , position(0.0f, 0.0f, 0.0f)
    , direction(0.0f, 0.0f, -1.0f) {
}

Vector3 Sound::getWorldPosition() const {
    auto p = parent.lock();
    while (p) {
        if (auto parentObj = std::dynamic_pointer_cast<Object3D>(p)) {
            return parentObj->getWorldTransform().transformPoint(position);
        }
        if (auto parentSound = std::dynamic_pointer_cast<Sound>(p)) {
            return parentSound->getWorldPosition() + position;
        }
        if (auto parentLight = std::dynamic_pointer_cast<SourceLight>(p)) {
            return parentLight->getWorldPosition() + position;
        }
        if (auto parentEmitter = std::dynamic_pointer_cast<ParticleEmitter>(p)) {
            return parentEmitter->getWorldPosition() + position;
        }
        p = p->parent.lock();
    }
    return position;
}

Vector3 Sound::getWorldDirection() const {
    Vector3 dir = direction;
    auto p = parent.lock();
    while (p) {
        if (auto parentObj = std::dynamic_pointer_cast<Object3D>(p)) {
            Matrix4 world = parentObj->getWorldTransform();
            Vector3 axisX(world.data[0], world.data[1], world.data[2]);
            Vector3 axisY(world.data[4], world.data[5], world.data[6]);
            Vector3 axisZ(world.data[8], world.data[9], world.data[10]);
            if (axisX.lengthSquared() > 1e-12f) axisX = axisX.normalized();
            if (axisY.lengthSquared() > 1e-12f) axisY = axisY.normalized();
            if (axisZ.lengthSquared() > 1e-12f) axisZ = axisZ.normalized();
            dir = axisX * direction.x + axisY * direction.y + axisZ * direction.z;
            break;
        }
        p = p->parent.lock();
    }
    return dir.lengthSquared() > 1e-12f ? dir.normalized() : Vector3(0.0f, 0.0f, -1.0f);
}

void Sound::play(bool restart) {
    pendingStop = false;
    pendingPause = false;
    pendingRestart = restart;
    ++pendingPlayCount;
}

void Sound::pause() {
    pendingPause = true;
    pendingStop = false;
    pendingPlayCount = 0;
}

void Sound::stop() {
    pendingStop = true;
    pendingPause = false;
    pendingPlayCount = 0;
    pendingSeek = false;
    pendingSeekSeconds = 0.0f;
}

void Sound::seek(float seconds) {
    pendingSeek = true;
    pendingSeekSeconds = std::max(0.0f, seconds);
}

void Sound::setSoundPath(const std::string& path) {
    if (soundPath == path) return;
    soundPath = path;
    startTriggered = false;
    duration = 0.0f;
    playingOffset = 0.0f;
}

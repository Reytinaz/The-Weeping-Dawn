#include "ParticleEmitter.hpp"
#include "Object3D.hpp"
#include "SourceLight.hpp"
#include <algorithm>
#include <cmath>

ParticleEmitter::ParticleEmitter(const std::string& name)
    : Instance(name, "ParticleEmitter")
    , position(0.0f, 0.0f, 0.0f)
    , direction(0.0f, 1.0f, 0.0f)
    , spawnBoxSize(0.0f, 0.0f, 0.0f)
    , gravity(0.0f, -2.0f, 0.0f)
    , colorStart(1.0f, 1.0f, 1.0f, 1.0f)
    , colorEnd(1.0f, 1.0f, 1.0f, 0.0f) {
}

Vector3 ParticleEmitter::getWorldPosition() const {
    auto p = parent.lock();
    while (p) {
        if (auto parentObj = std::dynamic_pointer_cast<Object3D>(p)) {
            return parentObj->getWorldTransform().transformPoint(position);
        }
        if (auto parentEmitter = std::dynamic_pointer_cast<ParticleEmitter>(p)) {
            return parentEmitter->getWorldPosition() + position;
        }
        if (auto parentLight = std::dynamic_pointer_cast<SourceLight>(p)) {
            return parentLight->getWorldPosition() + position;
        }
        p = p->parent.lock();
    }
    return position;
}

Vector3 ParticleEmitter::getWorldDirection() const {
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
    return dir.lengthSquared() > 1e-12f ? dir.normalized() : Vector3(0.0f, 1.0f, 0.0f);
}

void ParticleEmitter::emit(int count) {
    if (count <= 0) return;
    const int cap = std::max(1, maxParticles);
    pendingBurst = std::min(pendingBurst + count, cap);
}

void ParticleEmitter::clear() {
    pendingClear = true;
    pendingBurst = 0;
}

void ParticleEmitter::setTexture(const std::string& path) {
    if (texturePath == path) return;
    texturePath = path;
    texture.reset();
}

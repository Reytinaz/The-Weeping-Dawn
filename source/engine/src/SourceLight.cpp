#include "SourceLight.hpp"
#include "Object3D.hpp"
#include <algorithm>
#include <cmath>

SourceLight::SourceLight(const std::string& name)
    : Instance(name, "SourceLight")
    , type(LightType::DIRECTIONAL_LIGHT)
    , position(0.0f, 0.0f, 0.0f)
    , direction(0.0f, -1.0f, 0.0f)
    , color(1.0f, 1.0f, 1.0f) {
}

Vector3 SourceLight::getWorldPosition() const {
    auto p = parent.lock();
    while (p) {
        if (auto parentObj = std::dynamic_pointer_cast<Object3D>(p)) {
            return parentObj->getWorldTransform().transformPoint(position);
        }
        if (auto parentLight = std::dynamic_pointer_cast<SourceLight>(p)) {
            return parentLight->getWorldPosition() + position;
        }
        p = p->parent.lock();
    }
    return position;
}

Vector3 SourceLight::getWorldDirection() const {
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
    return dir.lengthSquared() > 1e-12f ? dir.normalized() : Vector3(0.0f, -1.0f, 0.0f);
}

float SourceLight::getEffectiveRange() const {
    if (range > 0.0f) {
        return std::clamp(range, 0.5f, 512.0f);
    }
    const float maxChannel = std::max({ color.x, color.y, color.z, 0.1f });
    const float maxLum = maxChannel * std::max(intensity, 0.0f);
    constexpr float kCutoffThreshold = 0.02f;
    const float target = maxLum / kCutoffThreshold;

    const float c = std::max(constant, 0.0f);
    const float l = std::max(linear, 0.0f);
    const float q = std::max(quadratic, 0.0f);

    if (target <= c) {
        return 1.0f;
    }

    float dist = 64.0f;
    if (q > 1e-6f) {
        float disc = l * l - 4.0f * q * (c - target);
        dist = (-l + std::sqrt(std::max(disc, 0.0f))) / (2.0f * q);
    }
    else if (l > 1e-6f) {
        dist = (target - c) / l;
    }

    return std::clamp(dist, 1.0f, 512.0f);
}
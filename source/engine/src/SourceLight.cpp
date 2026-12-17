#include "SourceLight.hpp"
#include "Object3D.hpp"

SourceLight::SourceLight(const std::string& name) : Instance(name, "SourceLight"), type(LightType::DIRECTIONAL_LIGHT), position(0, 0, 0), direction(0, -1, 0),
    color(1, 1, 1) {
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
            if (axisX.length() > 1e-6f) axisX = axisX.normalized();
            if (axisY.length() > 1e-6f) axisY = axisY.normalized();
            if (axisZ.length() > 1e-6f) axisZ = axisZ.normalized();
            dir = axisX * direction.x + axisY * direction.y + axisZ * direction.z;
            break;
        }
        p = p->parent.lock();
    }
    return dir.length() > 1e-6f ? dir.normalized() : dir;
}
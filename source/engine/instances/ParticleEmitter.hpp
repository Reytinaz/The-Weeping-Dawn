#ifndef PARTICLE_EMITTER_HPP
#define PARTICLE_EMITTER_HPP

#include "instance.hpp"
#include "vector3.hpp"
#include "vector4.hpp"
#include "texture.hpp"
#include <memory>
#include <string>

enum class ParticleBlendMode {
    ALPHA,
    ADDITIVE
};

class ParticleEmitter : public Instance {
public:
    Vector3 position;
    Vector3 direction;
    Vector3 spawnBoxSize;
    float spawnRadius = 0.0f;
    bool localSpace = false;

    bool enabled = true;
    float rate = 15.0f;
    int maxParticles = 256;
    float spreadAngle = 25.0f; // cone half-angle in degrees [0, 180]

    float lifetimeMin = 0.8f;
    float lifetimeMax = 1.6f;
    float speedMin = 1.0f;
    float speedMax = 3.0f;
    Vector3 gravity;
    float drag = 0.2f;
    float initialRotationMin = 0.0f;   // degrees
    float initialRotationMax = 360.0f; // degrees
    float rotationSpeedMin = -45.0f;   // degrees/sec
    float rotationSpeedMax = 45.0f;    // degrees/sec

    std::string texturePath;
    std::shared_ptr<Texture> texture;
    Vector4 colorStart;
    Vector4 colorEnd;
    float sizeStart = 0.25f;
    float sizeEnd = 0.05f;
    ParticleBlendMode blendMode = ParticleBlendMode::ALPHA;
    float brightness = 1.0f;
    float softEdge = 0.5f;
    float maxRenderDistance = 120.0f;

    // Runtime command state consumed by ParticleSystem::update().
    int pendingBurst = 0;
    bool pendingClear = false;
    int activeParticleCount = 0;

    explicit ParticleEmitter(const std::string& name = "ParticleEmitter");

    Vector3 getWorldPosition() const;
    Vector3 getWorldDirection() const;

    void emit(int count);
    void clear();
    void setTexture(const std::string& path);
};

#endif

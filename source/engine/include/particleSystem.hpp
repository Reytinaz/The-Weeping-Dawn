#ifndef PARTICLE_SYSTEM_HPP
#define PARTICLE_SYSTEM_HPP

#include "ParticleEmitter.hpp"
#include "camera.hpp"
#include "shader.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class ParticleSystem {
public:
    struct Particle {
        Vector3 position;
        Vector3 velocity;
        float age = 0.0f;
        float lifetime = 1.0f;
        float rotation = 0.0f;      // radians
        float rotationSpeed = 0.0f; // radians/sec
    };

    struct EmitterPool {
        std::weak_ptr<ParticleEmitter> emitter;
        std::vector<Particle> particles;
        float emitAccumulator = 0.0f;
        bool seenThisFrame = false;
    };

    struct GpuParticle {
        float px, py, pz;
        float size;
        float r, g, b, a;
        float rotation;
        float pad0, pad1, pad2;
    };

    ParticleSystem() = default;
    ~ParticleSystem();

    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;

    bool init();
    void cleanup();
    void clear();

    // Pure CPU simulation step (safe to call headless without an OpenGL context).
    void update(const std::vector<std::shared_ptr<ParticleEmitter>>& emitters, float dt, const Vector3& cameraPos);

    // Renders all active particle pools as camera-facing instanced billboards.
    void render(const Camera& camera, float fogStart, float fogEnd, const Vector3& skyColor);

    void clearEmitter(const std::shared_ptr<ParticleEmitter>& emitter);
    void removeEmitter(const std::shared_ptr<ParticleEmitter>& emitter);

    size_t getTotalActiveParticles() const;
    size_t getActiveEmitterCount() const { return pools.size(); }

    void setEnabled(bool value) { enabled = value; }
    bool isEnabled() const { return enabled; }

private:
    bool enabled = true;
    bool initialized = false;
    bool initFailed = false;

    Shader shader;
    unsigned int vao = 0;
    unsigned int quadVbo = 0;
    unsigned int instanceVbo = 0;
    size_t instanceCapacity = 0;
    unsigned int defaultSoftTex = 0;

    std::unordered_map<const ParticleEmitter*, EmitterPool> pools;
    std::unordered_map<std::string, std::shared_ptr<Texture>> textureCache;
    std::vector<GpuParticle> gpuScratch;
    std::vector<std::pair<float, size_t>> sortScratch;
    std::vector<std::pair<float, EmitterPool*>> emitterDrawOrder;

    uint32_t rngState = 0x9E3779B9u;

    float randUnit();
    float randRange(float a, float b);
    Vector3 sampleConeDirection(const Vector3& axis, float halfAngleDeg);
    void spawnParticle(const ParticleEmitter& emitter, EmitterPool& pool, const Vector3& worldPos, const Vector3& worldDir);
    void createDefaultSoftTexture();
    unsigned int resolveTextureId(ParticleEmitter& emitter);
};

#endif

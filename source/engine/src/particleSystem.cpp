#include "particleSystem.hpp"
#include "glad.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr int kHardMaxParticlesPerEmitter = 4096;

const char* kParticleVertexShader = R"(#version 330 core
layout (location = 0) in vec2 aCorner;
layout (location = 1) in vec2 aTexCoord;
layout (location = 2) in vec3 aWorldPos;
layout (location = 3) in float aSize;
layout (location = 4) in vec4 aColor;
layout (location = 5) in float aRotation;

uniform mat4 uView;
uniform mat4 uProjection;
uniform vec3 uCameraPos;

out vec2 vTexCoord;
out vec4 vColor;
out float vViewDist;

void main() {
    vec3 right = vec3(uView[0][0], uView[1][0], uView[2][0]);
    vec3 up    = vec3(uView[0][1], uView[1][1], uView[2][1]);

    float c = cos(aRotation);
    float s = sin(aRotation);
    vec2 rotCorner = vec2(
        aCorner.x * c - aCorner.y * s,
        aCorner.x * s + aCorner.y * c
    );

    vec3 worldPos = aWorldPos + (right * rotCorner.x + up * rotCorner.y) * aSize;
    vTexCoord = aTexCoord;
    vColor = aColor;
    vViewDist = length(worldPos - uCameraPos);
    gl_Position = uProjection * uView * vec4(worldPos, 1.0);
}
)";

const char* kParticleFragmentShader = R"(#version 330 core
in vec2 vTexCoord;
in vec4 vColor;
in float vViewDist;

uniform sampler2D uParticleTex;
uniform float uBrightness;
uniform float uSoftEdge;
uniform float uFogStart;
uniform float uFogEnd;
uniform vec3 uFogColor;
uniform int uAdditive;

out vec4 FragColor;

void main() {
    vec4 tex = texture(uParticleTex, vTexCoord);
    vec4 col = tex * vColor;

    // Gentle edge softening keeps billboard cards clean when using flat textures.
    float distFromCenter = length(vTexCoord - vec2(0.5)) * 2.0;
    if (uSoftEdge > 0.001) {
        float fade = 1.0 - smoothstep(1.0 - clamp(uSoftEdge, 0.0, 0.95), 1.0, distFromCenter);
        col.a *= fade;
    }

    if (col.a <= 0.002) {
        discard;
    }

    col.rgb *= max(uBrightness, 0.0);

    float fogRange = max(uFogEnd - uFogStart, 1.0);
    float fogFactor = clamp((vViewDist - uFogStart) / fogRange, 0.0, 1.0);
    if (uAdditive != 0) {
        col.rgb *= (1.0 - fogFactor);
    } else {
        col.rgb = mix(col.rgb, uFogColor, fogFactor);
    }

    FragColor = col;
}
)";
} // namespace

ParticleSystem::~ParticleSystem() {
    cleanup();
}

float ParticleSystem::randUnit() {
    uint32_t x = rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState = x;
    return static_cast<float>(x & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

float ParticleSystem::randRange(float a, float b) {
    if (b < a) std::swap(a, b);
    return a + (b - a) * randUnit();
}

Vector3 ParticleSystem::sampleConeDirection(const Vector3& axis, float halfAngleDeg) {
    Vector3 n = axis.lengthSquared() > 1e-12f ? axis.normalized() : Vector3(0.0f, 1.0f, 0.0f);
    const float clampedDeg = std::clamp(halfAngleDeg, 0.0f, 180.0f);
    if (clampedDeg <= 0.01f) {
        return n;
    }

    const float cosMax = std::cos(clampedDeg * kDegToRad);
    const float cosTheta = randRange(cosMax, 1.0f);
    const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
    const float phi = randUnit() * 2.0f * kPi;

    Vector3 ref = (std::abs(n.y) < 0.99f) ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
    Vector3 tangent = n.cross(ref).normalized();
    Vector3 bitangent = n.cross(tangent).normalized();

    Vector3 dir = tangent * (sinTheta * std::cos(phi))
                + bitangent * (sinTheta * std::sin(phi))
                + n * cosTheta;
    return dir.lengthSquared() > 1e-12f ? dir.normalized() : n;
}

void ParticleSystem::spawnParticle(const ParticleEmitter& emitter, EmitterPool& pool,
                                   const Vector3& worldPos, const Vector3& worldDir) {
    const int cap = std::clamp(emitter.maxParticles, 1, kHardMaxParticlesPerEmitter);
    if (static_cast<int>(pool.particles.size()) >= cap) {
        return;
    }

    Vector3 offset(0.0f, 0.0f, 0.0f);
    if (emitter.spawnBoxSize.x > 0.0f || emitter.spawnBoxSize.y > 0.0f || emitter.spawnBoxSize.z > 0.0f) {
        offset.x += randRange(-emitter.spawnBoxSize.x * 0.5f, emitter.spawnBoxSize.x * 0.5f);
        offset.y += randRange(-emitter.spawnBoxSize.y * 0.5f, emitter.spawnBoxSize.y * 0.5f);
        offset.z += randRange(-emitter.spawnBoxSize.z * 0.5f, emitter.spawnBoxSize.z * 0.5f);
    }
    if (emitter.spawnRadius > 0.0f) {
        const float u = randRange(-1.0f, 1.0f);
        const float phi = randUnit() * 2.0f * kPi;
        const float r = emitter.spawnRadius * std::cbrt(randUnit());
        const float s = std::sqrt(std::max(0.0f, 1.0f - u * u));
        offset += Vector3(r * s * std::cos(phi), r * u, r * s * std::sin(phi));
    }

    const Vector3 dir = sampleConeDirection(worldDir, emitter.spreadAngle);
    const float speed = randRange(emitter.speedMin, emitter.speedMax);
    const float life = std::max(0.05f, randRange(emitter.lifetimeMin, emitter.lifetimeMax));

    Particle p;
    p.position = emitter.localSpace ? offset : (worldPos + offset);
    p.velocity = dir * speed;
    p.age = 0.0f;
    p.lifetime = life;
    p.rotation = randRange(emitter.initialRotationMin, emitter.initialRotationMax) * kDegToRad;
    p.rotationSpeed = randRange(emitter.rotationSpeedMin, emitter.rotationSpeedMax) * kDegToRad;
    pool.particles.push_back(p);
}

void ParticleSystem::update(const std::vector<std::shared_ptr<ParticleEmitter>>& emitters,
                            float dt, const Vector3& cameraPos) {
    const float safeDt = std::clamp(dt, 0.0f, 0.1f);
    for (auto& [key, pool] : pools) {
        (void)key;
        pool.seenThisFrame = false;
    }

    if (!enabled) {
        return;
    }

    for (const auto& emitter : emitters) {
        if (!emitter) continue;

        auto& pool = pools[emitter.get()];
        pool.emitter = emitter;
        pool.seenThisFrame = true;

        if (emitter->pendingClear) {
            pool.particles.clear();
            pool.emitAccumulator = 0.0f;
            emitter->pendingClear = false;
        }

        const int cap = std::clamp(emitter->maxParticles, 1, kHardMaxParticlesPerEmitter);
        if (static_cast<int>(pool.particles.size()) > cap) {
            pool.particles.resize(static_cast<size_t>(cap));
        }

        // Advance existing particles first so newly freed slots can be reused immediately.
        const float dragFactor = std::max(0.0f, 1.0f - std::max(0.0f, emitter->drag) * safeDt);
        size_t writeIdx = 0;
        for (size_t i = 0; i < pool.particles.size(); ++i) {
            Particle& p = pool.particles[i];
            p.age += safeDt;
            if (p.age >= p.lifetime) {
                continue;
            }
            p.velocity += emitter->gravity * safeDt;
            p.velocity *= dragFactor;
            p.position += p.velocity * safeDt;
            p.rotation += p.rotationSpeed * safeDt;
            if (writeIdx != i) {
                pool.particles[writeIdx] = p;
            }
            ++writeIdx;
        }
        pool.particles.resize(writeIdx);

        const Vector3 worldPos = emitter->getWorldPosition();
        const Vector3 worldDir = emitter->getWorldDirection();
        const float maxDist = std::max(emitter->maxRenderDistance, 1.0f);
        const bool inRange = (worldPos - cameraPos).lengthSquared() <= maxDist * maxDist;

        // Consume one-shot bursts even when continuous rate is disabled.
        const int burstCount = std::max(0, emitter->pendingBurst);
        emitter->pendingBurst = 0;
        if (burstCount > 0 && inRange) {
            const int toSpawn = std::min(burstCount, cap - static_cast<int>(pool.particles.size()));
            for (int i = 0; i < toSpawn; ++i) {
                spawnParticle(*emitter, pool, worldPos, worldDir);
            }
        }

        if (emitter->enabled && emitter->isVisible() && emitter->rate > 0.0f && inRange) {
            const float rate = std::min(emitter->rate, 2000.0f);
            pool.emitAccumulator = std::min(pool.emitAccumulator + rate * safeDt, static_cast<float>(cap));
            int toSpawn = static_cast<int>(pool.emitAccumulator);
            if (toSpawn > 0) {
                pool.emitAccumulator -= static_cast<float>(toSpawn);
                const int avail = cap - static_cast<int>(pool.particles.size());
                toSpawn = std::min(toSpawn, std::max(0, avail));
                for (int i = 0; i < toSpawn; ++i) {
                    spawnParticle(*emitter, pool, worldPos, worldDir);
                }
            }
        }
        else {
            pool.emitAccumulator = 0.0f;
        }

        emitter->activeParticleCount = static_cast<int>(pool.particles.size());
    }

    // Prune pools whose emitter expired or is no longer present in the scene with no live particles.
    for (auto it = pools.begin(); it != pools.end(); ) {
        auto locked = it->second.emitter.lock();
        if (!locked) {
            it = pools.erase(it);
        }
        else if (!it->second.seenThisFrame) {
            locked->activeParticleCount = 0;
            it = pools.erase(it);
        }
        else {
            ++it;
        }
    }
}

void ParticleSystem::createDefaultSoftTexture() {
    if (defaultSoftTex != 0) return;

    constexpr int kSize = 64;
    std::vector<unsigned char> pixels(static_cast<size_t>(kSize) * kSize * 4, 255);
    const float invHalf = 2.0f / static_cast<float>(kSize - 1);
    for (int y = 0; y < kSize; ++y) {
        const float dy = static_cast<float>(y) * invHalf - 1.0f;
        for (int x = 0; x < kSize; ++x) {
            const float dx = static_cast<float>(x) * invHalf - 1.0f;
            const float r = std::sqrt(dx * dx + dy * dy);
            const float t = std::clamp(1.0f - r, 0.0f, 1.0f);
            const float alpha = t * t * (3.0f - 2.0f * t);
            const size_t idx = (static_cast<size_t>(y) * kSize + static_cast<size_t>(x)) * 4;
            pixels[idx + 0] = 255;
            pixels[idx + 1] = 255;
            pixels[idx + 2] = 255;
            pixels[idx + 3] = static_cast<unsigned char>(std::clamp(alpha * 255.0f, 0.0f, 255.0f));
        }
    }

    glGenTextures(1, &defaultSoftTex);
    glBindTexture(GL_TEXTURE_2D, defaultSoftTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kSize, kSize, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
}

unsigned int ParticleSystem::resolveTextureId(ParticleEmitter& emitter) {
    if (emitter.texture && emitter.texture->getId() != 0) {
        return emitter.texture->getId();
    }
    if (!emitter.texturePath.empty()) {
        auto it = textureCache.find(emitter.texturePath);
        if (it != textureCache.end()) {
            emitter.texture = it->second;
            return (it->second && it->second->getId() != 0) ? it->second->getId() : defaultSoftTex;
        }
        auto tex = std::make_shared<Texture>();
        if (tex->loadFromFile(emitter.texturePath, true)) {
            tex->setWrapMode(GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE);
            textureCache[emitter.texturePath] = tex;
            emitter.texture = tex;
            return tex->getId();
        }
        // Cache missing textures as nullptr so we do not retry disk I/O every frame.
        textureCache[emitter.texturePath] = nullptr;
    }
    return defaultSoftTex;
}

bool ParticleSystem::init() {
    if (initialized) return true;
    if (initFailed) return false;

    if (!shader.loadFromSource(kParticleVertexShader, kParticleFragmentShader)) {
        initFailed = true;
        return false;
    }

    const float quadVerts[4 * 4] = {
        -0.5f, -0.5f, 0.0f, 0.0f,
         0.5f, -0.5f, 1.0f, 0.0f,
        -0.5f,  0.5f, 0.0f, 1.0f,
         0.5f,  0.5f, 1.0f, 1.0f
    };

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &quadVbo);
    glGenBuffers(1, &instanceVbo);

    glBindVertexArray(vao);

    glBindBuffer(GL_ARRAY_BUFFER, quadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVerts), quadVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));

    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo);
    instanceCapacity = 256 * sizeof(GpuParticle);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(instanceCapacity), nullptr, GL_STREAM_DRAW);

    const GLsizei stride = static_cast<GLsizei>(sizeof(GpuParticle));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(GpuParticle, px)));
    glVertexAttribDivisor(2, 1);

    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(GpuParticle, size)));
    glVertexAttribDivisor(3, 1);

    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(GpuParticle, r)));
    glVertexAttribDivisor(4, 1);

    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(GpuParticle, rotation)));
    glVertexAttribDivisor(5, 1);

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);

    createDefaultSoftTexture();
    initialized = true;
    return true;
}

void ParticleSystem::cleanup() {
    textureCache.clear();
    if (defaultSoftTex) { glDeleteTextures(1, &defaultSoftTex); defaultSoftTex = 0; }
    if (instanceVbo) { glDeleteBuffers(1, &instanceVbo); instanceVbo = 0; }
    if (quadVbo) { glDeleteBuffers(1, &quadVbo); quadVbo = 0; }
    if (vao) { glDeleteVertexArrays(1, &vao); vao = 0; }
    instanceCapacity = 0;
    initialized = false;
    initFailed = false;
}

void ParticleSystem::clear() {
    for (auto& [key, pool] : pools) {
        (void)key;
        if (auto e = pool.emitter.lock()) {
            e->activeParticleCount = 0;
            e->pendingBurst = 0;
            e->pendingClear = false;
        }
    }
    pools.clear();
}

void ParticleSystem::clearEmitter(const std::shared_ptr<ParticleEmitter>& emitter) {
    if (!emitter) return;
    auto it = pools.find(emitter.get());
    if (it != pools.end()) {
        it->second.particles.clear();
        it->second.emitAccumulator = 0.0f;
    }
    emitter->activeParticleCount = 0;
    emitter->pendingBurst = 0;
    emitter->pendingClear = false;
}

void ParticleSystem::removeEmitter(const std::shared_ptr<ParticleEmitter>& emitter) {
    if (!emitter) return;
    pools.erase(emitter.get());
    emitter->activeParticleCount = 0;
}

size_t ParticleSystem::getTotalActiveParticles() const {
    size_t total = 0;
    for (const auto& [key, pool] : pools) {
        (void)key;
        total += pool.particles.size();
    }
    return total;
}

void ParticleSystem::render(const Camera& camera, float fogStart, float fogEnd, const Vector3& skyColor) {
    if (!enabled || pools.empty()) return;
    if (!initialized && !init()) return;

    emitterDrawOrder.clear();
    emitterDrawOrder.reserve(pools.size());
    for (auto& [key, pool] : pools) {
        (void)key;
        if (pool.particles.empty()) continue;
        auto e = pool.emitter.lock();
        if (!e || !e->isVisible()) continue;
        const Vector3 wp = e->getWorldPosition();
        const float distSq = (wp - camera.position).lengthSquared();
        emitterDrawOrder.emplace_back(distSq, &pool);
    }
    if (emitterDrawOrder.empty()) return;

    // Draw farthest emitters first so translucent clouds/smoke layer cleanly.
    std::sort(emitterDrawOrder.begin(), emitterDrawOrder.end(),
        [](const auto& a, const auto& b) { return a.first > b.first; });

    GLboolean prevDepthTest = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevBlend = glIsEnabled(GL_BLEND);
    GLboolean prevCull = glIsEnabled(GL_CULL_FACE);
    GLboolean prevDepthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prevDepthMask);
    GLint prevBlendSrcRgb = GL_SRC_ALPHA;
    GLint prevBlendDstRgb = GL_ONE_MINUS_SRC_ALPHA;
    GLint prevBlendSrcAlpha = GL_SRC_ALPHA;
    GLint prevBlendDstAlpha = GL_ONE_MINUS_SRC_ALPHA;
    glGetIntegerv(GL_BLEND_SRC_RGB, &prevBlendSrcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prevBlendDstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prevBlendSrcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prevBlendDstAlpha);
    GLint prevProgram = 0;
    GLint prevVao = 0;
    GLint prevActiveTex = GL_TEXTURE0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prevProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prevVao);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);

    shader.use();
    shader.setUniform("uView", camera.getViewMatrix());
    shader.setUniform("uProjection", camera.getProjectionMatrix());
    shader.setUniform("uCameraPos", camera.position);
    shader.setUniform("uParticleTex", 0);
    shader.setUniform("uFogStart", fogStart);
    shader.setUniform("uFogEnd", fogEnd);
    shader.setUniform("uFogColor", skyColor);

    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, instanceVbo);

    for (const auto& entry : emitterDrawOrder) {
        EmitterPool& pool = *entry.second;
        auto emitter = pool.emitter.lock();
        if (!emitter || pool.particles.empty()) continue;

        const Vector3 origin = emitter->localSpace ? emitter->getWorldPosition() : Vector3(0.0f, 0.0f, 0.0f);
        const size_t count = pool.particles.size();
        const bool isAdditive = (emitter->blendMode == ParticleBlendMode::ADDITIVE);

        sortScratch.clear();
        gpuScratch.clear();
        gpuScratch.reserve(count);

        if (!isAdditive && count > 1) {
            sortScratch.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                const Vector3 wp = origin + pool.particles[i].position;
                sortScratch.emplace_back((wp - camera.position).lengthSquared(), i);
            }
            std::sort(sortScratch.begin(), sortScratch.end(),
                [](const auto& a, const auto& b) { return a.first > b.first; });
        }

        for (size_t k = 0; k < count; ++k) {
            const size_t idx = (!isAdditive && count > 1) ? sortScratch[k].second : k;
            const Particle& p = pool.particles[idx];
            const float t = std::clamp(p.age / std::max(p.lifetime, 1e-4f), 0.0f, 1.0f);
            const Vector3 wp = origin + p.position;

            GpuParticle gp{};
            gp.px = wp.x;
            gp.py = wp.y;
            gp.pz = wp.z;
            gp.size = std::max(0.0f, emitter->sizeStart + (emitter->sizeEnd - emitter->sizeStart) * t);
            gp.r = emitter->colorStart.x + (emitter->colorEnd.x - emitter->colorStart.x) * t;
            gp.g = emitter->colorStart.y + (emitter->colorEnd.y - emitter->colorStart.y) * t;
            gp.b = emitter->colorStart.z + (emitter->colorEnd.z - emitter->colorStart.z) * t;
            gp.a = emitter->colorStart.w + (emitter->colorEnd.w - emitter->colorStart.w) * t;
            gp.rotation = p.rotation;
            gpuScratch.push_back(gp);
        }

        const size_t bytesNeeded = gpuScratch.size() * sizeof(GpuParticle);
        if (bytesNeeded > instanceCapacity) {
            instanceCapacity = std::max(bytesNeeded, instanceCapacity * 2);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(instanceCapacity), nullptr, GL_STREAM_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(bytesNeeded), gpuScratch.data());

        glBindTexture(GL_TEXTURE_2D, resolveTextureId(*emitter));
        shader.setUniform("uBrightness", emitter->brightness);
        shader.setUniform("uSoftEdge", emitter->softEdge);
        shader.setUniform("uAdditive", isAdditive ? 1 : 0);

        if (isAdditive) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        }
        else {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }

        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(gpuScratch.size()));
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(static_cast<GLuint>(prevVao));
    glUseProgram(static_cast<GLuint>(prevProgram));
    glActiveTexture(static_cast<GLenum>(prevActiveTex));
    glBlendFuncSeparate(static_cast<GLenum>(prevBlendSrcRgb), static_cast<GLenum>(prevBlendDstRgb),
                        static_cast<GLenum>(prevBlendSrcAlpha), static_cast<GLenum>(prevBlendDstAlpha));
    glDepthMask(prevDepthMask);
    if (prevDepthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prevBlend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prevCull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
}

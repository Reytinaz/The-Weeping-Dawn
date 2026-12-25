#include "renderer.hpp"
#include "rendererShaders.hpp"
#include "glad.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr unsigned int kDiffuseTextureUnit = 1;
constexpr unsigned int kSkyboxTextureUnit = 2;
constexpr unsigned int kLightDataUnit = 3;
constexpr unsigned int kLightGridUnit = 4;
constexpr unsigned int kShadowUnitStart = 5; // 5, 6, 7 for MAX_CASCADES = 3
constexpr unsigned int kLightIndexUnit = 8;
constexpr unsigned int kLocalShadowAtlasUnit = 9;
constexpr unsigned int kMaterialUnitStart = 10; // 10..25
constexpr int kLocalAtlasSize = 1024;
constexpr int kLocalAtlasTileSize = 256;
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

float smoothstepFloat(float edge0, float edge1, float x) {
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct ShadowQualityPreset {
    int resolution;
    int cascades;
    float distScale;
    int filterMode;
};

ShadowQualityPreset getShadowPreset(int quality) {
    switch (quality) {
    case 1: return { 1024, 1, 0.55f, 0 };
    case 2: return { 2048, 2, 0.80f, 1 };
    case 3: return { 4096, MAX_CASCADES, 1.00f, 2 };
    default: return { 1024, 1, 0.0f, 0 };
    }
}
}

Renderer::Renderer(int w, int h)
    : width(std::max(w, 1)), height(std::max(h, 1)) {}

Renderer::~Renderer() {
    particleSystem.cleanup();
    lightManager.cleanup();
    postProcess.reset();
    shadowMap.reset();
    shader.reset();
    if (maskVao) glDeleteVertexArrays(1, &maskVao);
    if (maskVbo) glDeleteBuffers(1, &maskVbo);
    if (cascadeQuadVao) glDeleteVertexArrays(1, &cascadeQuadVao);
    if (cascadeQuadVbo) glDeleteBuffers(1, &cascadeQuadVbo);
    if (whiteTexture) glDeleteTextures(1, &whiteTexture);
    if (depthFBO) glDeleteFramebuffers(1, &depthFBO);
    if (depthTexture) glDeleteTextures(1, &depthTexture);
    if (sunMaskFbo) glDeleteFramebuffers(1, &sunMaskFbo);
    if (sunMaskTexture) glDeleteTextures(1, &sunMaskTexture);
    if (moonMaskFbo) glDeleteFramebuffers(1, &moonMaskFbo);
    if (moonMaskTexture) glDeleteTextures(1, &moonMaskTexture);
    if (sceneFBO) glDeleteFramebuffers(1, &sceneFBO);
    if (sceneColorTex) glDeleteTextures(1, &sceneColorTex);
    if (sceneDepthTex) glDeleteTextures(1, &sceneDepthTex);
    if (aoGiFBO) glDeleteFramebuffers(1, &aoGiFBO);
    if (aoGiTex) glDeleteTextures(1, &aoGiTex);
    if (compositeVao) glDeleteVertexArrays(1, &compositeVao);
    if (compositeVbo) glDeleteBuffers(1, &compositeVbo);
    if (localShadowFBO) glDeleteFramebuffers(1, &localShadowFBO);
    if (localShadowAtlas) glDeleteTextures(1, &localShadowAtlas);
}

void Renderer::initFramebuffers() {
    glGenTextures(1, &whiteTexture);
    glBindTexture(GL_TEXTURE_2D, whiteTexture);
    unsigned char whitePixel[] = { 255, 255, 255, 255 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whitePixel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    glGenFramebuffers(1, &sunMaskFbo);
    glGenTextures(1, &sunMaskTexture);
    glBindTexture(GL_TEXTURE_2D, sunMaskTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, sunMaskFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sunMaskTexture, 0);

    glGenFramebuffers(1, &moonMaskFbo);
    glGenTextures(1, &moonMaskTexture);
    glBindTexture(GL_TEXTURE_2D, moonMaskTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, moonMaskFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, moonMaskTexture, 0);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::initSceneFramebuffer() {
    if (sceneFBO) return;

    glGenFramebuffers(1, &sceneFBO);
    glGenTextures(1, &sceneColorTex);
    glGenTextures(1, &sceneDepthTex);

    sceneFBOWidth = std::max(width, 1);
    sceneFBOHeight = std::max(height, 1);

    glBindTexture(GL_TEXTURE_2D, sceneColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, sceneFBOWidth, sceneFBOHeight, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, sceneFBOWidth, sceneFBOHeight, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);

    glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneColorTex, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sceneDepthTex, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "Scene FBO incomplete; falling back to direct rendering" << std::endl;
        glDeleteFramebuffers(1, &sceneFBO); sceneFBO = 0;
        glDeleteTextures(1, &sceneColorTex); sceneColorTex = 0;
        glDeleteTextures(1, &sceneDepthTex); sceneDepthTex = 0;
        sceneFBOWidth = sceneFBOHeight = 0;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (!aoGiFBO) {
        aoGiWidth = std::max(width / 2, 1);
        aoGiHeight = std::max(height / 2, 1);
        glGenFramebuffers(1, &aoGiFBO);
        glGenTextures(1, &aoGiTex);
        glBindTexture(GL_TEXTURE_2D, aoGiTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, aoGiWidth, aoGiHeight, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, aoGiFBO);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, aoGiTex, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "AO/GI FBO incomplete" << std::endl;
            glDeleteFramebuffers(1, &aoGiFBO); aoGiFBO = 0;
            glDeleteTextures(1, &aoGiTex); aoGiTex = 0;
            aoGiWidth = aoGiHeight = 0;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    if (!aoGiShaderReady) {
        aoGiShaderReady = aoGiShader.loadFromSource(
            RendererShaders::buildCompositeVertexShader(),
            RendererShaders::buildAoGiFragmentShader()
        );
        if (!aoGiShaderReady) {
            std::cerr << "Failed to load half-res AO/GI shader" << std::endl;
        }
    }

    if (!compositeShaderReady) {
        compositeShaderReady = compositeShader.loadFromSource(
            RendererShaders::buildCompositeVertexShader(),
            RendererShaders::buildCompositeFragmentShader()
        );
        if (compositeShaderReady) {
            float quad[] = { -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f };
            glGenVertexArrays(1, &compositeVao);
            glGenBuffers(1, &compositeVbo);
            glBindVertexArray(compositeVao);
            glBindBuffer(GL_ARRAY_BUFFER, compositeVbo);
            glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
            glEnableVertexAttribArray(0);
            glBindVertexArray(0);
        }
        else {
            std::cerr << "Failed to load AO/GI composite shader" << std::endl;
        }
    }
}

void Renderer::resizeSceneFramebuffer(int w, int h) {
    if (!sceneFBO || w <= 0 || h <= 0) return;
    if (w == sceneFBOWidth && h == sceneFBOHeight) return;

    sceneFBOWidth = w;
    sceneFBOHeight = h;

    glBindTexture(GL_TEXTURE_2D, sceneColorTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, sceneFBOWidth, sceneFBOHeight, 0, GL_RGBA, GL_FLOAT, nullptr);
    glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, sceneFBOWidth, sceneFBOHeight, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);

    if (aoGiFBO && aoGiTex) {
        aoGiWidth = std::max(w / 2, 1);
        aoGiHeight = std::max(h / 2, 1);
        glBindTexture(GL_TEXTURE_2D, aoGiTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, aoGiWidth, aoGiHeight, 0, GL_RGBA, GL_FLOAT, nullptr);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

void Renderer::initLocalShadowAtlas() {
    if (localShadowFBO) return;

    glGenTextures(1, &localShadowAtlas);
    glBindTexture(GL_TEXTURE_2D, localShadowAtlas);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
        kLocalAtlasSize, kLocalAtlasSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);

    glGenFramebuffers(1, &localShadowFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, localShadowFBO);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, localShadowAtlas, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "Local shadow atlas FBO incomplete" << std::endl;
        glDeleteFramebuffers(1, &localShadowFBO); localShadowFBO = 0;
        glDeleteTextures(1, &localShadowAtlas); localShadowAtlas = 0;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    if (!localDepthShaderReady) {
        localDepthShaderReady = localDepthShader.loadFromSource(
            RendererShaders::buildLocalDepthVertexShader(),
            RendererShaders::buildLocalDepthFragmentShader()
        );
        if (!localDepthShaderReady) {
            std::cerr << "Failed to load local shadow depth shader" << std::endl;
        }
    }
    spotShadowMatrices.assign(LightManager::MAX_SPOT_SHADOW_LIGHTS, Matrix4::identity());
}

void Renderer::renderLocalShadows(const std::vector<std::shared_ptr<Object3D>>& objects) {
    spotShadowMatrices.assign(LightManager::MAX_SPOT_SHADOW_LIGHTS, Matrix4::identity());
    if (!localShadowFBO || !localShadowAtlas || !localDepthShaderReady) return;

    const auto& pointLights = lightManager.getPointShadowLights();
    const auto& spotLights = lightManager.getSpotShadowLights();
    if (pointLights.empty() && spotLights.empty()) return;

    std::vector<std::shared_ptr<Terrain>> chunks;
    if (chunkManager) {
        chunks = chunkManager->getVisibleChunks();
    }

    auto renderGeometryForLight = [&](const LightManager::ShadowLightEntry& entry, const Matrix4& vp) {
        localDepthShader.setUniform("lightSpaceMatrix", vp);
        localDepthShader.setUniform("uLightPos", entry.position);
        localDepthShader.setUniform("uLightRange", std::max(entry.range, 0.1f));

        const Instance* parentRaw = entry.light ? entry.light->parent.lock().get() : nullptr;
        const float maxObjDist = entry.range + 20.0f;
        const float maxObjDistSq = maxObjDist * maxObjDist;

        for (const auto& obj : objects) {
            if (!obj || !obj->initialized || !obj->isVisible()) continue;
            // Skip the light's parent mesh (e.g., Lamp cube enclosing a point light).
            if (parentRaw && obj.get() == parentRaw) continue;
            Matrix4 model = obj->getTransform();
            float dx = model.data[12] - entry.position.x;
            float dy = model.data[13] - entry.position.y;
            float dz = model.data[14] - entry.position.z;
            if (dx * dx + dy * dy + dz * dz > maxObjDistSq) continue;
            localDepthShader.setUniform("model", model);
            obj->render();
        }

        if (!chunks.empty()) {
            Matrix4 identity = Matrix4::identity();
            localDepthShader.setUniform("model", identity);
            const Vector3 lMin(entry.position.x - entry.range, entry.position.y - entry.range, entry.position.z - entry.range);
            const Vector3 lMax(entry.position.x + entry.range, entry.position.y + entry.range, entry.position.z + entry.range);
            for (const auto& chunk : chunks) {
                if (!chunk) continue;
                Vector3 cMin, cMax;
                chunk->getWorldBounds(cMin, cMax);
                if (cMax.x < lMin.x || cMin.x > lMax.x ||
                    cMax.y < lMin.y || cMin.y > lMax.y ||
                    cMax.z < lMin.z || cMin.z > lMax.z) {
                    continue;
                }
                chunk->draw();
            }
        }
    };

    glBindFramebuffer(GL_FRAMEBUFFER, localShadowFBO);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    glDisable(GL_POLYGON_OFFSET_FILL);

    glViewport(0, 0, kLocalAtlasSize, kLocalAtlasSize);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);

    localDepthShader.use();

    static const Vector3 kFaceDirs[6] = {
        Vector3( 1.0f,  0.0f,  0.0f),
        Vector3(-1.0f,  0.0f,  0.0f),
        Vector3( 0.0f,  1.0f,  0.0f),
        Vector3( 0.0f, -1.0f,  0.0f),
        Vector3( 0.0f,  0.0f,  1.0f),
        Vector3( 0.0f,  0.0f, -1.0f)
    };
    static const Vector3 kFaceUps[6] = {
        Vector3(0.0f, -1.0f,  0.0f),
        Vector3(0.0f, -1.0f,  0.0f),
        Vector3(0.0f,  0.0f,  1.0f),
        Vector3(0.0f,  0.0f, -1.0f),
        Vector3(0.0f, -1.0f,  0.0f),
        Vector3(0.0f, -1.0f,  0.0f)
    };

    const float halfPi = 90.0f * kDegToRad;
    for (size_t s = 0; s < pointLights.size() && s < static_cast<size_t>(LightManager::MAX_POINT_SHADOW_LIGHTS); ++s) {
        const auto& entry = pointLights[s];
        const float nearP = 0.2f;
        const float farP = std::max(entry.range, 1.0f);
        Matrix4 proj = Matrix4::perspective(halfPi, 1.0f, nearP, farP);
        for (int f = 0; f < 6; ++f) {
            int tile = static_cast<int>(s) * 6 + f;
            int tx = (tile % 4) * kLocalAtlasTileSize;
            int ty = (tile / 4) * kLocalAtlasTileSize;
            glViewport(tx, ty, kLocalAtlasTileSize, kLocalAtlasTileSize);
            glScissor(tx, ty, kLocalAtlasTileSize, kLocalAtlasTileSize);
            Matrix4 view = Matrix4::lookAt(entry.position, entry.position + kFaceDirs[f], kFaceUps[f]);
            renderGeometryForLight(entry, proj * view);
        }
    }

    for (size_t s = 0; s < spotLights.size() && s < static_cast<size_t>(LightManager::MAX_SPOT_SHADOW_LIGHTS); ++s) {
        const auto& entry = spotLights[s];
        const float nearP = 0.2f;
        const float farP = std::max(entry.range, 1.0f);
        const float fovRad = std::clamp(entry.outerCutOffDeg * 2.1f, 12.0f, 150.0f) * kDegToRad;
        Matrix4 proj = Matrix4::perspective(fovRad, 1.0f, nearP, farP);
        Vector3 up = (std::abs(entry.direction.y) > 0.96f) ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(0.0f, 1.0f, 0.0f);
        Matrix4 view = Matrix4::lookAt(entry.position, entry.position + entry.direction, up);
        Matrix4 vp = proj * view;
        spotShadowMatrices[s] = vp;

        int tile = 12 + static_cast<int>(s);
        int tx = (tile % 4) * kLocalAtlasTileSize;
        int ty = (tile / 4) * kLocalAtlasTileSize;
        glViewport(tx, ty, kLocalAtlasTileSize, kLocalAtlasTileSize);
        glScissor(tx, ty, kLocalAtlasTileSize, kLocalAtlasTileSize);
        renderGeometryForLight(entry, vp);
    }

    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::renderCompositePass(float fogStart, float fogEnd) {
    if (!compositeShaderReady || !aoGiShaderReady || !sceneColorTex || !sceneDepthTex || !aoGiFBO || !aoGiTex || !camera) return;

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);

    // Pass 1: Half-resolution SSAO + SSGI (4x fewer pixels than full screen).
    glBindFramebuffer(GL_FRAMEBUFFER, aoGiFBO);
    glViewport(0, 0, aoGiWidth, aoGiHeight);
    aoGiShader.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneColorTex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, sceneDepthTex);
    aoGiShader.setUniform("sceneColor", 0);
    aoGiShader.setUniform("sceneDepth", 1);
    aoGiShader.setUniform("nearPlane", std::max(camera->nearPlane, 0.01f));
    aoGiShader.setUniform("farPlane", std::max(camera->farPlane, camera->nearPlane + 1.0f));
    aoGiShader.setUniform("tanHalfFov", std::tan(std::clamp(camera->fov, 0.05f, 3.05f) * 0.5f));
    aoGiShader.setUniform("aspect", std::max(camera->aspectRatio, 0.05f));
    aoGiShader.setUniform("texelSize", 1.0f / static_cast<float>(std::max(aoGiWidth, 1)), 1.0f / static_cast<float>(std::max(aoGiHeight, 1)));
    aoGiShader.setUniform("fogStart", fogStart);
    aoGiShader.setUniform("fogEnd", fogEnd);
    aoGiShader.setUniform("giQuality", giQuality);
    glBindVertexArray(compositeVao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    // Pass 2: Full-resolution edge-aware AA + single-tap upsample of AO/GI.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    compositeShader.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneColorTex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, aoGiTex);
    compositeShader.setUniform("sceneColor", 0);
    compositeShader.setUniform("aoGiTex", 1);
    compositeShader.setUniform("texelSize", 1.0f / static_cast<float>(std::max(width, 1)), 1.0f / static_cast<float>(std::max(height, 1)));
    compositeShader.setUniform("aaLevel", antiAliasingLevel);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glActiveTexture(GL_TEXTURE0);
}

bool Renderer::init() {
    shader = std::make_unique<Shader>();
    const ShadowQualityPreset initShadow = getShadowPreset(shadowsQuality > 0 ? shadowsQuality : 2);
    shadowMap = std::make_unique<ShadowMap>(initShadow.resolution);
    shadowMap->setQuality(initShadow.resolution, initShadow.cascades);
    postProcess = std::make_unique<PostProcess>(width, height);

    const std::string vertex = RendererShaders::buildMainVertexShader();
    const std::string fragment = RendererShaders::buildMainFragmentShader(MAX_CASCADES);

    if (!shader->loadFromSource(vertex, fragment)) {
        std::cerr << "Failed to load shaders" << std::endl;
        return false;
    }
    if (!shadowMap->init()) {
        std::cerr << "Failed to init shadow map" << std::endl;
        shadowMap.reset();
        return false;
    }
    if (!postProcess->init()) {
        std::cerr << "Failed to init post process" << std::endl;
        postProcess.reset();
        return false;
    }
    if (!lightManager.init()) {
        std::cerr << "Failed to init light manager" << std::endl;
        return false;
    }
    if (!particleSystem.init()) {
        std::cerr << "Failed to init particle system" << std::endl;
    }

    if (chunkManager) {
        shadowMap->setChunkManager(chunkManager);
    }

    shader->use();
    shader->setUniform("ambientStrength", 0.3f);
    shader->setUniform("ambientLightColor", Vector3(1.0f, 1.0f, 1.0f));
    shader->setUniform("specularStrength", 0.0f);
    shader->setUniform("shininess", 32.0f);
    shader->setUniform("reflectivity", 0.0f);
    shader->setUniform("bias", 0.001f);
    shader->setUniform("gamma", 1.0f);
    shader->setUniform("skybox", static_cast<int>(kSkyboxTextureUnit));
    shader->setUniform("diffuseTexture", static_cast<int>(kDiffuseTextureUnit));
    shader->setUniform("chunkSize", 16.0f);
    shader->setUniform("slopeShadowStrength", 0.5f);
    shader->setUniform("slopeShadowSmooth", 0.5f);

    for (int i = 0; i < MAX_CASCADES; ++i) {
        shader->setUniform("shadowMaps[" + std::to_string(i) + "]", static_cast<int>(kShadowUnitStart + i));
    }
    for (int i = 0; i < 16; ++i) {
        shader->setUniform("materialTextures[" + std::to_string(i) + "]", static_cast<int>(kMaterialUnitStart + i));
    }
    shader->setUniform("localShadowAtlas", static_cast<int>(kLocalShadowAtlasUnit));
    shader->setUniform("giQuality", giQuality);

    glEnable(GL_DEPTH_TEST);
    glCullFace(GL_BACK);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.2f, 0.2f, 0.2f, 1.0f);

    initFramebuffers();
    initSceneFramebuffer();
    initLocalShadowAtlas();

    std::cout << "Renderer initialized successfully (max lights: " << LightManager::MAX_GPU_LIGHTS << ")" << std::endl;
    return true;
}

void Renderer::setSize(int w, int h) {
    if (w <= 0 || h <= 0) return;
    width = w;
    height = h;
    if (camera) {
        camera->aspectRatio = static_cast<float>(w) / static_cast<float>(h);
    }
    resizeSceneFramebuffer(width, height);
    glViewport(0, 0, w, h);
}

void Renderer::setDebug(bool b) {
    debugEnabled = b;
}

void Renderer::setGIQuality(int quality) {
    giQuality = std::clamp(quality, 0, 3);
}

void Renderer::setAntiAliasingLevel(int level) {
    antiAliasingLevel = std::clamp(level, 1, 3);
}

void Renderer::setShadowsQuality(int quality) {
    shadowsQuality = std::clamp(quality, 0, 3);
    if (shadowMap && shadowsQuality > 0) {
        const ShadowQualityPreset preset = getShadowPreset(shadowsQuality);
        shadowMap->setQuality(preset.resolution, preset.cascades);
    }
}

void Renderer::clear() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::renderObjects(const std::vector<std::shared_ptr<Object3D>>& objects) {
    shader->setUniform("isTerrain", 0);
    unsigned int boundTex = 0;
    glActiveTexture(GL_TEXTURE0 + kDiffuseTextureUnit);

    for (const auto& obj : objects) {
        if (!obj || !obj->initialized || !obj->isVisible()) continue;
        shader->setUniform("model", obj->getTransform());
        shader->setUniform("objectColor", obj->color[0], obj->color[1], obj->color[2]);

        unsigned int texId = obj->diffuseTexture ? obj->diffuseTexture->getId() : whiteTexture;
        if (texId == 0) texId = whiteTexture;
        if (texId != boundTex) {
            glBindTexture(GL_TEXTURE_2D, texId);
            boundTex = texId;
        }
        obj->render();
    }
}

void Renderer::renderTerrain() {
    if (!chunkManager || !currentDimension) return;

    shader->setUniform("isTerrain", 1);
    auto chunks = chunkManager->getVisibleChunks();
    shader->setUniform("model", Matrix4::identity());
    shader->setUniform("objectColor", 1.0f, 1.0f, 1.0f);

    if (currentDimension->mergedMaterialSet) {
        auto globalSet = currentDimension->mergedMaterialSet;
        int count = std::min(static_cast<int>(globalSet->size()), 16);
        shader->setUniform("materialCount", count);

        for (int i = 0; i < count; ++i) {
            const auto& mat = globalSet->materials[static_cast<size_t>(i)];
            if (mat->hasTexture && mat->getTextureId() == 0) {
                mat->loadTexture();
            }
            glActiveTexture(GL_TEXTURE0 + kMaterialUnitStart + static_cast<unsigned int>(i));
            unsigned int texId = (mat->hasTexture && mat->getTextureId() != 0) ? mat->getTextureId() : whiteTexture;
            glBindTexture(GL_TEXTURE_2D, texId);

            std::string idx = std::to_string(i);
            shader->setUniform("materialColors[" + idx + "]", mat->color.x, mat->color.y, mat->color.z);
            shader->setUniform("materialUVScale[" + idx + "]", mat->uvScale);
        }
    }
    else {
        shader->setUniform("materialCount", 0);
    }

    // Extract 6 view-frustum planes (column-major Gribb-Hartmann) to skip chunks outside the view.
    float planes[6][4]{};
    const bool hasFrustum = (camera != nullptr);
    if (hasFrustum) {
        const Matrix4 vp = camera->getProjectionMatrix() * camera->getViewMatrix();
        const float* m = vp.data;
        auto setPlane = [&](int i, float a, float b, float c, float d) {
            const float len = std::sqrt(a * a + b * b + c * c);
            if (len > 1e-6f) {
                planes[i][0] = a / len; planes[i][1] = b / len; planes[i][2] = c / len; planes[i][3] = d / len;
            }
        };
        setPlane(0, m[3] + m[0], m[7] + m[4], m[11] + m[8],  m[15] + m[12]); // left
        setPlane(1, m[3] - m[0], m[7] - m[4], m[11] - m[8],  m[15] - m[12]); // right
        setPlane(2, m[3] + m[1], m[7] + m[5], m[11] + m[9],  m[15] + m[13]); // bottom
        setPlane(3, m[3] - m[1], m[7] - m[5], m[11] - m[9],  m[15] - m[13]); // top
        setPlane(4, m[3] + m[2], m[7] + m[6], m[11] + m[10], m[15] + m[14]); // near
        setPlane(5, m[3] - m[2], m[7] - m[6], m[11] - m[10], m[15] - m[14]); // far
    }

    auto boxInFrustum = [&](const Vector3& bMin, const Vector3& bMax) -> bool {
        if (!hasFrustum) return true;
        for (int i = 0; i < 6; ++i) {
            const float px = (planes[i][0] >= 0.0f) ? bMax.x : bMin.x;
            const float py = (planes[i][1] >= 0.0f) ? bMax.y : bMin.y;
            const float pz = (planes[i][2] >= 0.0f) ? bMax.z : bMin.z;
            if (planes[i][0] * px + planes[i][1] * py + planes[i][2] * pz + planes[i][3] < 0.0f) {
                return false;
            }
        }
        return true;
    };

    std::vector<std::pair<float, std::shared_ptr<Terrain>>> sortedChunks;
    sortedChunks.reserve(chunks.size());
    const Vector3 camPos = camera ? camera->position : Vector3(0.0f, 0.0f, 0.0f);
    for (const auto& chunk : chunks) {
        if (!chunk) continue;
        Vector3 cMin, cMax;
        chunk->getWorldBounds(cMin, cMax);
        if (!boxInFrustum(cMin, cMax)) continue;
        const Vector3 center = (cMin + cMax) * 0.5f;
        const float dx = center.x - camPos.x;
        const float dy = center.y - camPos.y;
        const float dz = center.z - camPos.z;
        sortedChunks.emplace_back(dx * dx + dy * dy + dz * dz, chunk);
    }
    std::sort(sortedChunks.begin(), sortedChunks.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });

    // Terrain surface, cave floors, and cave ceilings share consistent CW winding pointing into air.
    // Enable backface culling during solid terrain passes to avoid rasterizing hidden cave ceilings/floors.
    const bool cullTerrain = !wireframeEnabled;
    if (cullTerrain) {
        glEnable(GL_CULL_FACE);
        glFrontFace(GL_CW);
        glCullFace(GL_BACK);
    }

    glActiveTexture(GL_TEXTURE0 + kDiffuseTextureUnit);
    unsigned int boundTex = 0;

    // Pass 1: Surface geometry front-to-back so hardware Early-Z rejects occluded far terrain and caves.
    for (const auto& entry : sortedChunks) {
        const auto& chunk = entry.second;
        if (chunk->getDiffuseTexture()) {
            unsigned int texId = chunk->getDiffuseTexture()->getId();
            if (texId != boundTex) {
                glBindTexture(GL_TEXTURE_2D, texId);
                boundTex = texId;
            }
        }
        chunk->drawSurface();
    }

    // Pass 2: Cave geometry front-to-back; occluded underground fragments skip the terrain shader via Early-Z.
    for (const auto& entry : sortedChunks) {
        const auto& chunk = entry.second;
        if (!chunk->hasCaveGeometry()) continue;
        if (chunk->getDiffuseTexture()) {
            unsigned int texId = chunk->getDiffuseTexture()->getId();
            if (texId != boundTex) {
                glBindTexture(GL_TEXTURE_2D, texId);
                boundTex = texId;
            }
        }
        chunk->drawCaves();
    }

    if (cullTerrain) {
        glFrontFace(GL_CCW);
        glDisable(GL_CULL_FACE);
    }
}

void Renderer::render(const std::vector<std::shared_ptr<Object3D>>& objects, const std::vector<std::shared_ptr<SourceLight>>& lights, float viewDistance, float gamma) {
    skyboxRenderedInPass = false;
    if (!shader || !shadowMap || !camera || !postProcess || !currentDimension) return;

    std::shared_ptr<SourceLight> globalLight;
    for (const auto& body : currentDimension->celestialBodies) {
        if (body && body->name == currentDimension->mainLightSource) {
            globalLight = body->sourceLight;
            break;
        }
    }
    if (!globalLight) return;

    Vector3 sunTravelDir = globalLight->getWorldDirection();
    float sunElevation = -sunTravelDir.y;
    const bool shadowsOn = shadowsQuality > 0;
    const ShadowQualityPreset shadowPreset = getShadowPreset(shadowsQuality);
    bool mainLightActive = globalLight->enabled && globalLight->type == DIRECTIONAL_LIGHT;
    float shadowStrength = (shadowsOn && mainLightActive)
        ? smoothstepFloat(0.08f, 0.24f, sunElevation)
        : 0.0f;

    // Keep shadow distance independent of sun angle so cascade radii stay stable.
    float maxShadowFar = std::max(30.0f, camera->farPlane);
    float shadowDist = std::clamp(viewDistance * 160.0f * shadowPreset.distScale, 30.0f, maxShadowFar);

    if (shadowsOn && shadowStrength > 0.001f) {
        shadowMap->render(objects, *camera, globalLight, shadowDist);
    }

    const float fogEnd = std::max(viewDistance * 170.0f, 32.0f);
    const float fogStart = fogEnd * currentDimension->fogStart;

    activeLightsScratch.clear();
    for (const auto& body : currentDimension->celestialBodies) {
        if (body && body->sourceLight && body->sourceLight->enabled &&
            body->name == currentDimension->mainLightSource) {
            activeLightsScratch.push_back(body->sourceLight.get());
            break;
        }
    }
    for (const auto& body : currentDimension->celestialBodies) {
        if (body && body->sourceLight && body->sourceLight->enabled &&
            body->name != currentDimension->mainLightSource) {
            activeLightsScratch.push_back(body->sourceLight.get());
        }
    }
    for (const auto& light : lights) {
        if (light && light->enabled) {
            activeLightsScratch.push_back(light.get());
        }
    }

    lightManager.build(activeLightsScratch, camera->position, std::max(fogEnd, 64.0f));

    // Always-on shadows from nearby point/spot SourceLights.
    renderLocalShadows(objects);

    const bool useComposite = !wireframeEnabled && sceneFBO && compositeShaderReady;
    if (useComposite) {
        resizeSceneFramebuffer(width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, sceneFBO);
    }
    else {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    clear();
    shader->use();

    shader->setUniform("view", camera->getViewMatrix());
    shader->setUniform("projection", camera->getProjectionMatrix());
    shader->setUniform("viewPos", camera->position);
    shader->setUniform("gamma", gamma);
    shader->setUniform("fogStart", fogStart);
    shader->setUniform("fogEnd", fogEnd);
    shader->setUniform("skyColor", currentDimension->skyColor);
    shader->setUniform("giQuality", giQuality);

    if (currentDimension->skybox) {
        glActiveTexture(GL_TEXTURE0 + kSkyboxTextureUnit);
        glBindTexture(GL_TEXTURE_CUBE_MAP, currentDimension->skybox->getTextureID());
    }

    shadowMap->bindCascadeTextures(kShadowUnitStart);
    const auto& cascades = shadowMap->getCascades();
    for (int i = 0; i < MAX_CASCADES; ++i) {
        std::string idx = std::to_string(i);
        shader->setUniform("lightSpaceMatrices[" + idx + "]", cascades[static_cast<size_t>(i)].lightSpaceMatrix);
        shader->setUniform("cascadeTexelSizes[" + idx + "]", cascades[static_cast<size_t>(i)].texelSize);
        shader->setUniform("cascadeDepthRanges[" + idx + "]", cascades[static_cast<size_t>(i)].depthRange);
    }

    const auto& distances = shadowMap->getCascadeDistances();
    for (int i = 0; i <= MAX_CASCADES; ++i) {
        shader->setUniform("cascadeSplits[" + std::to_string(i) + "]", distances[static_cast<size_t>(i)]);
    }

    Vector3 shadowLightDir = (-shadowMap->getEffectiveLightDir()).normalized();
    shader->setUniform("numCascades", shadowsOn ? shadowMap->getActiveCascades() : 0);
    shader->setUniform("shadowFilterMode", shadowPreset.filterMode);
    shader->setUniform("shadowStrength", shadowStrength);
    shader->setUniform("shadowLightDir", shadowLightDir);

    lightManager.uploadAndBind(*shader, kLightDataUnit, kLightGridUnit, kLightIndexUnit);

    glActiveTexture(GL_TEXTURE0 + kLocalShadowAtlasUnit);
    glBindTexture(GL_TEXTURE_2D, localShadowAtlas ? localShadowAtlas : whiteTexture);
    shader->setUniform("localShadowAtlas", static_cast<int>(kLocalShadowAtlasUnit));

    const auto& pointShadowLights = lightManager.getPointShadowLights();
    const int pointCount = static_cast<int>(std::min(pointShadowLights.size(), static_cast<size_t>(LightManager::MAX_POINT_SHADOW_LIGHTS)));
    shader->setUniform("pointShadowCount", pointCount);
    for (int i = 0; i < LightManager::MAX_POINT_SHADOW_LIGHTS; ++i) {
        std::string idx = std::to_string(i);
        if (i < pointCount) {
            const auto& e = pointShadowLights[static_cast<size_t>(i)];
            shader->setUniform("pointShadowLightIdx[" + idx + "]", e.gpuIndex);
            shader->setUniform("pointShadowPosRange[" + idx + "]", e.position.x, e.position.y, e.position.z, e.range);
        }
        else {
            shader->setUniform("pointShadowLightIdx[" + idx + "]", -1);
            shader->setUniform("pointShadowPosRange[" + idx + "]", 0.0f, 0.0f, 0.0f, 1.0f);
        }
    }

    const auto& spotShadowLights = lightManager.getSpotShadowLights();
    const int spotCount = static_cast<int>(std::min(spotShadowLights.size(), static_cast<size_t>(LightManager::MAX_SPOT_SHADOW_LIGHTS)));
    shader->setUniform("spotShadowCount", spotCount);
    for (int i = 0; i < LightManager::MAX_SPOT_SHADOW_LIGHTS; ++i) {
        std::string idx = std::to_string(i);
        if (i < spotCount) {
            const auto& e = spotShadowLights[static_cast<size_t>(i)];
            shader->setUniform("spotShadowLightIdx[" + idx + "]", e.gpuIndex);
            shader->setUniform("spotShadowPosRange[" + idx + "]", e.position.x, e.position.y, e.position.z, e.range);
            shader->setUniform("spotShadowMatrices[" + idx + "]", spotShadowMatrices[static_cast<size_t>(i)]);
        }
        else {
            shader->setUniform("spotShadowLightIdx[" + idx + "]", -1);
            shader->setUniform("spotShadowPosRange[" + idx + "]", 0.0f, 0.0f, 0.0f, 1.0f);
            shader->setUniform("spotShadowMatrices[" + idx + "]", Matrix4::identity());
        }
    }

    if (wireframeEnabled) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    }
    renderObjects(objects);
    renderTerrain();
    if (wireframeEnabled) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }

    if (useComposite) {
        currentDimension->renderSkybox(camera);
        skyboxRenderedInPass = true;
        particleSystem.render(*camera, fogStart, fogEnd, currentDimension->skyColor);
        renderCompositePass(fogStart, fogEnd);
    }
    else {
        particleSystem.render(*camera, fogStart, fogEnd, currentDimension->skyColor);
    }

    glActiveTexture(GL_TEXTURE0);
}

void Renderer::debugRenderCascade(int cascadeIndex) const {
    if (!shadowMap || cascadeIndex < 0 || cascadeIndex >= shadowMap->getActiveCascades()) return;

    glViewport(0, 0, 200, 200);
    glDisable(GL_DEPTH_TEST);

    if (!cascadeDebugInit) {
        cascadeDebugShader.loadFromSource(
            RendererShaders::buildCascadeDebugVertexShader(),
            RendererShaders::buildCascadeDebugFragmentShader()
        );
        float quadVertices[] = { -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f };
        glGenVertexArrays(1, &cascadeQuadVao);
        glGenBuffers(1, &cascadeQuadVbo);
        glBindVertexArray(cascadeQuadVao);
        glBindBuffer(GL_ARRAY_BUFFER, cascadeQuadVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(0);
        cascadeDebugInit = true;
    }

    cascadeDebugShader.use();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadowMap->getCascades()[static_cast<size_t>(cascadeIndex)].depthTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    cascadeDebugShader.setUniform("shadowMap", 0);

    glBindVertexArray(cascadeQuadVao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glEnable(GL_DEPTH_TEST);
    glViewport(0, 0, width, height);
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

Vector2 Renderer::getScreenPosition(const Vector3& worldPos) {
    if (!camera) return Vector2(0.0f, 0.0f);
    Matrix4 view = camera->getViewMatrix();
    Matrix4 proj = camera->getProjectionMatrix();

    Vector4 clipPos = proj * view * Vector4(worldPos.x, worldPos.y, worldPos.z, 1.0f);
    if (std::abs(clipPos.w) <= 1e-6f) return Vector2(0.0f, 0.0f);
    Vector3 ndc(clipPos.x / clipPos.w, clipPos.y / clipPos.w, clipPos.z / clipPos.w);
    return Vector2(ndc.x * 0.5f + 0.5f, ndc.y * 0.5f + 0.5f);
}

void Renderer::renderLightMask(const SourceLight& light, unsigned int fbo) {
    if (!camera) return;
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);

    Vector3 worldPos = camera->position - light.getWorldDirection() * 1000.0f;
    Vector2 screenPos = getScreenPosition(worldPos);
    if (screenPos.u < 0.0f || screenPos.u > 1.0f || screenPos.v < 0.0f || screenPos.v > 1.0f) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }

    if (!maskInit) {
        if (!maskShader.loadFromSource(RendererShaders::buildMaskVertexShader(), RendererShaders::buildMaskFragmentShader())) {
            std::cerr << "Failed to load mask shader!" << std::endl;
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return;
        }
        float quad[] = { -1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f };
        glGenVertexArrays(1, &maskVao);
        glGenBuffers(1, &maskVbo);
        glBindVertexArray(maskVao);
        glBindBuffer(GL_ARRAY_BUFFER, maskVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glEnableVertexAttribArray(0);
        maskInit = true;
    }

    float x = screenPos.u * 2.0f - 1.0f;
    float y = screenPos.v * 2.0f - 1.0f;
    Matrix4 model = Matrix4::translation(Vector3(x, y, 0.0f));

    maskShader.use();
    maskShader.setUniform("model", model);
    maskShader.setUniform("lightColor", light.color.x, light.color.y, light.color.z);

    glBindVertexArray(maskVao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::setChunkManager(ChunkManager* chunkManage) {
    chunkManager = chunkManage;
    if (shadowMap) {
        shadowMap->setChunkManager(chunkManage);
    }
}

void Renderer::setCurrentDimension(Dimension* dimension) {
    currentDimension = dimension;
}
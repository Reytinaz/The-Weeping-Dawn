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
constexpr unsigned int kMaterialUnitStart = 10; // 10..25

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

    glEnable(GL_DEPTH_TEST);
    glCullFace(GL_BACK);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glClearColor(0.2f, 0.2f, 0.2f, 1.0f);

    initFramebuffers();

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
    glViewport(0, 0, w, h);
}

void Renderer::setDebug(bool b) {
    debugEnabled = b;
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

    glActiveTexture(GL_TEXTURE0 + kDiffuseTextureUnit);
    unsigned int boundTex = 0;
    for (const auto& chunk : chunks) {
        if (!chunk) continue;
        if (chunk->getDiffuseTexture()) {
            unsigned int texId = chunk->getDiffuseTexture()->getId();
            if (texId != boundTex) {
                glBindTexture(GL_TEXTURE_2D, texId);
                boundTex = texId;
            }
        }
        chunk->draw();
    }
}

void Renderer::render(const std::vector<std::shared_ptr<Object3D>>& objects, const std::vector<std::shared_ptr<SourceLight>>& lights, float viewDistance, float gamma) {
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

    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    clear();
    shader->use();

    const float fogEnd = std::max(viewDistance * 170.0f, 32.0f);
    shader->setUniform("view", camera->getViewMatrix());
    shader->setUniform("projection", camera->getProjectionMatrix());
    shader->setUniform("viewPos", camera->position);
    shader->setUniform("gamma", gamma);
    shader->setUniform("fogStart", fogEnd * currentDimension->fogStart);
    shader->setUniform("fogEnd", fogEnd);
    shader->setUniform("skyColor", currentDimension->skyColor);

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
    lightManager.uploadAndBind(*shader, kLightDataUnit, kLightGridUnit, kLightIndexUnit);

    renderObjects(objects);
    renderTerrain();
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
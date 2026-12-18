#include "shadowMap.hpp"
#include "glad.h"
#include <algorithm>
#include <cmath>

ShadowMap::ShadowMap(int resolution)
    : resolution(std::max(resolution, 1)), chunkManager(nullptr), effectiveLightDir(0.0f, -1.0f, 0.0f) {
    cascades.resize(MAX_CASCADES);
    cascadeDistances.resize(MAX_CASCADES + 1, 0.0f);
}

ShadowMap::~ShadowMap() {
    for (auto& cascade : cascades) {
        if (cascade.fbo) glDeleteFramebuffers(1, &cascade.fbo);
        if (cascade.depthTex) glDeleteTextures(1, &cascade.depthTex);
    }
}

bool ShadowMap::init() {
    for (int i = 0; i < MAX_CASCADES; ++i) {
        glGenTextures(1, &cascades[i].depthTex);
        glBindTexture(GL_TEXTURE_2D, cascades[i].depthTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
            resolution, resolution, 0,
            GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        float borderColor[] = { 1.0f, 1.0f, 1.0f, 1.0f };
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);

        glGenFramebuffers(1, &cascades[i].fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, cascades[i].fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
            GL_TEXTURE_2D, cascades[i].depthTex, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);

        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::cerr << "Cascade " << i << " FBO error\n";
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return false;
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    const char* vs = R"(
        #version 330 core
        layout(location = 0) in vec3 aPos;
        uniform mat4 lightSpaceMatrix;
        uniform mat4 model;
        void main() {
            gl_Position = lightSpaceMatrix * model * vec4(aPos, 1.0);
        }
    )";
    const char* fs = "#version 330 core\nvoid main(){}\n";
    if (!depthShader.loadFromSource(vs, fs)) return false;

    initialized = true;
    return true;
}

void ShadowMap::setQuality(int newResolution, int newActiveCascades) {
    const int clampedRes = std::clamp(newResolution, 256, 4096);
    activeCascades = std::clamp(newActiveCascades, 1, MAX_CASCADES);
    if (clampedRes == resolution) return;

    resolution = clampedRes;
    if (!initialized) return;

    for (int i = 0; i < MAX_CASCADES; ++i) {
        if (!cascades[i].depthTex) continue;
        glBindTexture(GL_TEXTURE_2D, cascades[i].depthTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24,
            resolution, resolution, 0,
            GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}

Vector3 ShadowMap::clampLightDirection(const Vector3& lightDir) {
    constexpr float kMinDownY = -0.16f; // ~9.2 deg above horizon to match fade while avoiding extreme stretch
    float len = lightDir.length();
    if (len < 1e-6f) {
        return Vector3(0.0f, -1.0f, 0.0f);
    }
    Vector3 dir = lightDir * (1.0f / len);
    if (dir.y > kMinDownY) {
        float horizLen = std::sqrt(dir.x * dir.x + dir.z * dir.z);
        float targetHoriz = std::sqrt(std::max(0.0f, 1.0f - kMinDownY * kMinDownY));
        if (horizLen > 1e-6f) {
            float scale = targetHoriz / horizLen;
            dir.x *= scale;
            dir.z *= scale;
        }
        else {
            dir.x = targetHoriz;
            dir.z = 0.0f;
        }
        dir.y = kMinDownY;
    }
    return dir;
}

void ShadowMap::computeCascadeDistances(float nearPlane, float farPlane) {
    const float lambda = 0.65f;
    nearPlane = std::max(nearPlane, 0.1f);
    farPlane = std::max(farPlane, nearPlane + 1.0f);

    const int count = std::clamp(activeCascades, 1, MAX_CASCADES);
    cascadeDistances[0] = nearPlane;
    float range = farPlane - nearPlane;
    float ratio = farPlane / nearPlane;
    for (int i = 1; i <= count; ++i) {
        float f = static_cast<float>(i) / static_cast<float>(count);
        float logSplit = nearPlane * std::pow(ratio, f);
        float linearSplit = nearPlane + range * f;
        cascadeDistances[i] = lambda * logSplit + (1.0f - lambda) * linearSplit;
    }
    for (int i = count + 1; i <= MAX_CASCADES; ++i) {
        cascadeDistances[i] = farPlane;
    }
}

Matrix4 ShadowMap::calculateLightMatrix(const Camera& camera, const Vector3& camForward,
    float nearDist, float farDist, const Vector3& lightDir,
    const Vector3* worldMin, const Vector3* worldMax,
    float& outTexelSize, float& outDepthRange) const {

    float n = std::max(nearDist, 0.05f);
    float f = std::max(farDist, n + 0.1f);
    float fov = std::clamp(camera.fov, 0.05f, 3.05f);
    float aspect = std::max(camera.aspectRatio, 0.05f);

    // Analytical minimal enclosing sphere of perspective frustum slice [n, f].
    // Radius is strictly invariant to camera rotation and position, preventing texel swimming.
    float k = std::sqrt(1.0f + aspect * aspect) * std::tan(fov * 0.5f);
    float k2 = k * k;
    float distAlongForward = 0.0f;
    float radius = 0.0f;
    if (k2 >= (f - n) / (f + n)) {
        distAlongForward = f;
        radius = f * k;
    }
    else {
        distAlongForward = 0.5f * (f + n) * (1.0f + k2);
        float dn = distAlongForward - n;
        radius = std::sqrt(dn * dn + n * n * k2);
    }
    radius = std::ceil(radius * 1.01f * 16.0f) / 16.0f;
    radius = std::max(radius, 0.5f);

    Vector3 center = camera.position + camForward * distAlongForward;

    // Build light basis anchored at world origin and snap sphere center in light X/Y to exact texel grid.
    Vector3 up = (std::abs(lightDir.y) > 0.98f) ? Vector3(0.0f, 0.0f, 1.0f) : Vector3(0.0f, 1.0f, 0.0f);
    Matrix4 lightView = Matrix4::lookAt(Vector3(0.0f, 0.0f, 0.0f), lightDir, up);

    double ax0 = lightView.data[0], ax1 = lightView.data[4], ax2 = lightView.data[8];
    double ay0 = lightView.data[1], ay1 = lightView.data[5], ay2 = lightView.data[9];
    double az0 = lightView.data[2], az1 = lightView.data[6], az2 = lightView.data[10];

    double cx = ax0 * center.x + ax1 * center.y + ax2 * center.z;
    double cy = ay0 * center.x + ay1 * center.y + ay2 * center.z;
    double cz = az0 * center.x + az1 * center.y + az2 * center.z;

    double worldUnitsPerTexel = (2.0 * static_cast<double>(radius)) / static_cast<double>(resolution);
    double snappedX = std::floor(cx / worldUnitsPerTexel) * worldUnitsPerTexel;
    double snappedY = std::floor(cy / worldUnitsPerTexel) * worldUnitsPerTexel;

    lightView.data[12] = static_cast<float>(-snappedX);
    lightView.data[13] = static_cast<float>(-snappedY);
    lightView.data[14] = static_cast<float>(-cz);

    // Keep Z range tight around the cascade while pulling near/far out to cover terrain occluders.
    float minZ = -radius - 20.0f;
    float maxZ = radius + 80.0f;
    if (worldMin && worldMax) {
        Vector3 wMin(worldMin->x, worldMin->y - 5.0f, worldMin->z);
        Vector3 wMax(worldMax->x, worldMax->y + 40.0f, worldMax->z);
        Vector3 corners[8] = {
            Vector3(wMin.x, wMin.y, wMin.z),
            Vector3(wMax.x, wMin.y, wMin.z),
            Vector3(wMin.x, wMax.y, wMin.z),
            Vector3(wMax.x, wMax.y, wMin.z),
            Vector3(wMin.x, wMin.y, wMax.z),
            Vector3(wMax.x, wMin.y, wMax.z),
            Vector3(wMin.x, wMax.y, wMax.z),
            Vector3(wMax.x, wMax.y, wMax.z)
        };
        for (const auto& wc : corners) {
            float lz = static_cast<float>(az0 * wc.x + az1 * wc.y + az2 * wc.z - cz);
            minZ = std::min(minZ, lz);
            maxZ = std::max(maxZ, lz);
        }
        minZ = std::max(minZ, -radius - 400.0f);
        maxZ = std::min(maxZ, radius + 400.0f);
    }

    float near = -maxZ;
    float far = -minZ;
    outTexelSize = static_cast<float>(worldUnitsPerTexel);
    outDepthRange = std::max(far - near, 1.0f);

    Matrix4 lightProj = Matrix4::orthographic(-radius, radius, -radius, radius, near, far);
    return lightProj * lightView;
}

void ShadowMap::updateCascades(const Camera& camera, const Vector3& lightDir, float viewDistance,
    const Vector3* worldMin, const Vector3* worldMax) {
    effectiveLightDir = clampLightDirection(lightDir);
    computeCascadeDistances(camera.nearPlane, viewDistance);

    // Extract camera forward directly from the view matrix (Camera::forward has inverted pitch sign).
    Matrix4 view = camera.getViewMatrix();
    Vector3 camForward(-view.data[2], -view.data[6], -view.data[10]);
    if (camForward.length() > 1e-6f) {
        camForward = camForward.normalized();
    }
    else {
        camForward = Vector3(0.0f, 0.0f, -1.0f);
    }

    const int count = std::clamp(activeCascades, 1, MAX_CASCADES);
    for (int i = 0; i < count; ++i) {
        float nearSplit = cascadeDistances[i];
        float farSplit = cascadeDistances[i + 1];
        cascades[i].lightSpaceMatrix = calculateLightMatrix(
            camera, camForward, nearSplit, farSplit, effectiveLightDir,
            worldMin, worldMax, cascades[i].texelSize, cascades[i].depthRange
        );
        cascades[i].nearDist = nearSplit;
        cascades[i].farDist = farSplit;
    }
}

void ShadowMap::render(const std::vector<std::shared_ptr<Object3D>>& objects,
    const Camera& camera,
    std::shared_ptr<SourceLight> sunlight, float viewDistance) {
    if (!sunlight) return;

    std::vector<std::shared_ptr<Terrain>> visibleChunks;
    Vector3 worldMin(0.0f, 0.0f, 0.0f), worldMax(0.0f, 0.0f, 0.0f);
    bool hasWorldBounds = false;
    if (chunkManager) {
        visibleChunks = chunkManager->getVisibleChunks();
        if (!visibleChunks.empty()) {
            chunkManager->getWorldBounds(worldMin, worldMax);
            hasWorldBounds = true;
        }
    }

    updateCascades(
        camera,
        sunlight->getWorldDirection(),
        viewDistance,
        hasWorldBounds ? &worldMin : nullptr,
        hasWorldBounds ? &worldMax : nullptr
    );

    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 3.0f);
    glEnable(GL_DEPTH_CLAMP);

    depthShader.use();
    Matrix4 identity = Matrix4::identity();

    const int count = std::clamp(activeCascades, 1, MAX_CASCADES);
    for (int i = 0; i < count; ++i) {
        glBindFramebuffer(GL_FRAMEBUFFER, cascades[i].fbo);
        glViewport(0, 0, resolution, resolution);
        glClear(GL_DEPTH_BUFFER_BIT);

        depthShader.setUniform("lightSpaceMatrix", cascades[i].lightSpaceMatrix);

        for (const auto& obj : objects) {
            if (!obj || !obj->initialized || !obj->isVisible()) continue;
            depthShader.setUniform("model", obj->getTransform());
            obj->render();
        }

        if (!visibleChunks.empty()) {
            depthShader.setUniform("model", identity);
            for (const auto& chunk : visibleChunks) {
                if (chunk) {
                    chunk->draw();
                }
            }
        }
    }

    glDisable(GL_DEPTH_CLAMP);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void ShadowMap::bindCascadeTextures(unsigned int startUnit) const {
    for (int i = 0; i < MAX_CASCADES; ++i) {
        glActiveTexture(GL_TEXTURE0 + startUnit + i);
        glBindTexture(GL_TEXTURE_2D, cascades[i].depthTex);
    }
}
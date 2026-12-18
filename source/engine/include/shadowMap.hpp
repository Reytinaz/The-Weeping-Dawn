#ifndef SHADOW_MAP_HPP
#define SHADOW_MAP_HPP

#include "shader.hpp"
#include "matrix4.hpp"
#include "Object3D.hpp"
#include "chunkManager.hpp"
#include "camera.hpp"
#include "vector4.hpp"
#include "SourceLight.hpp"

#define MAX_LIGHTS 1024
#define MAX_CASCADES 3

struct Cascade {
    unsigned int fbo = 0;
    unsigned int depthTex = 0;
    Matrix4 lightSpaceMatrix;
    float nearDist = 0.0f;
    float farDist = 0.0f;
    float texelSize = 0.0f;
    float depthRange = 1.0f;
};

class ShadowMap {
public:
    ShadowMap(int resolution);
    ~ShadowMap();

    bool init();
    void updateCascades(const Camera& camera, const Vector3& lightDir, float viewDistance,
        const Vector3* worldMin = nullptr, const Vector3* worldMax = nullptr);
    void render(const std::vector<std::shared_ptr<Object3D>>& objects,
        const Camera& camera,
        std::shared_ptr<SourceLight> sunlight, float viewDistance);
    void bindCascadeTextures(unsigned int startUnit) const;
    void setChunkManager(ChunkManager* cm) { chunkManager = cm; }

    static Vector3 clampLightDirection(const Vector3& lightDir);
    Vector3 getEffectiveLightDir() const { return effectiveLightDir; }
    void setQuality(int newResolution, int newActiveCascades);
    int getResolution() const { return resolution; }
    int getActiveCascades() const { return activeCascades; }

    const std::vector<Cascade>& getCascades() const { return cascades; }
    const std::vector<float>& getCascadeDistances() const { return cascadeDistances; }
    std::vector<Matrix4> getLightMatrices() const {
        std::vector<Matrix4> matrices;
        matrices.resize(MAX_CASCADES);
        for (int i = 0; i < MAX_CASCADES; ++i)
            matrices[i] = cascades[i].lightSpaceMatrix;
        return matrices;
    }
private:
    int resolution;
    int activeCascades = MAX_CASCADES;
    bool initialized = false;
    Shader depthShader;
    ChunkManager* chunkManager;
    Vector3 effectiveLightDir;

    std::vector<Cascade> cascades;
    std::vector<float> cascadeDistances;

    void computeCascadeDistances(float nearPlane, float farPlane);
    Matrix4 calculateLightMatrix(const Camera& camera, const Vector3& camForward,
        float nearDist, float farDist, const Vector3& lightDir,
        const Vector3* worldMin, const Vector3* worldMax,
        float& outTexelSize, float& outDepthRange) const;
};

#endif
#ifndef LIGHT_MANAGER_HPP
#define LIGHT_MANAGER_HPP

#include "SourceLight.hpp"
#include "shader.hpp"
#include <cstdint>
#include <vector>

class LightManager {
public:
    static constexpr int MAX_GPU_LIGHTS = 1024;
    static constexpr int LIGHT_GRID_SIZE = 32;
    static constexpr int MAX_GRID_INDICES = 65536;
    static constexpr int FLOATS_PER_LIGHT = 16; // 4 x vec4
    static constexpr int MAX_POINT_SHADOW_LIGHTS = 2;
    static constexpr int MAX_SPOT_SHADOW_LIGHTS = 4;

    struct ShadowLightEntry {
        const SourceLight* light = nullptr;
        int gpuIndex = -1;
        Vector3 position;
        Vector3 direction;
        float range = 1.0f;
        float outerCutOffDeg = 17.5f;
    };

    LightManager() = default;
    ~LightManager();

    LightManager(const LightManager&) = delete;
    LightManager& operator=(const LightManager&) = delete;

    bool init();
    void cleanup();

    // Pure CPU packing + 2D XZ spatial grid construction (safe to call headless without OpenGL).
    void build(const std::vector<SourceLight*>& lights, const Vector3& cameraPos, float viewRange);

    // Uploads packed buffers to GL_TEXTURE_BUFFER objects and binds them to the requested units.
    void uploadAndBind(const Shader& shader, unsigned int dataUnit, unsigned int gridUnit, unsigned int indexUnit);

    int getNumDirectional() const { return numDirLights; }
    int getNumPoint() const { return numPointLights; }
    int getNumSpot() const { return numSpotLights; }
    int getTotalLights() const { return numDirLights + numPointLights + numSpotLights; }
    bool hasMainDirectional() const { return mainDirectionalPresent; }
    Vector3 getAmbientColor() const { return ambientColor; }
    Vector3 getMainLightDirection() const { return mainLightDir; }

    float getGridOriginX() const { return gridOriginX; }
    float getGridOriginZ() const { return gridOriginZ; }
    float getCellSize() const { return cellSize; }
    const std::vector<float>& getLightData() const { return lightData; }
    const std::vector<int32_t>& getGridCells() const { return gridCells; }
    const std::vector<int32_t>& getLightIndices() const { return lightIndices; }
    const std::vector<ShadowLightEntry>& getPointShadowLights() const { return pointShadowLights; }
    const std::vector<ShadowLightEntry>& getSpotShadowLights() const { return spotShadowLights; }

private:
    struct LocalCandidate {
        const SourceLight* light = nullptr;
        Vector3 position;
        Vector3 direction;
        float range = 1.0f;
        float priority = 0.0f;
    };

    unsigned int dataBuffer = 0;
    unsigned int dataTexture = 0;
    size_t dataBufferCapacity = 0;

    unsigned int gridBuffer = 0;
    unsigned int gridTexture = 0;
    size_t gridBufferCapacity = 0;

    unsigned int indexBuffer = 0;
    unsigned int indexTexture = 0;
    size_t indexBufferCapacity = 0;

    bool initialized = false;

    int numDirLights = 0;
    int numPointLights = 0;
    int numSpotLights = 0;
    bool mainDirectionalPresent = false;
    Vector3 ambientColor = Vector3(1.0f, 1.0f, 1.0f);
    Vector3 mainLightDir = Vector3(0.0f, 1.0f, 0.0f);

    float gridOriginX = 0.0f;
    float gridOriginZ = 0.0f;
    float cellSize = 10.0f;

    std::vector<float> lightData;
    std::vector<int32_t> gridCells;
    std::vector<int32_t> lightIndices;

    // Reusable scratch buffers to avoid per-frame allocations.
    std::vector<const SourceLight*> dirScratch;
    std::vector<LocalCandidate> localScratch;
    std::vector<std::vector<int32_t>> cellBuckets;
    std::vector<ShadowLightEntry> pointShadowLights;
    std::vector<ShadowLightEntry> spotShadowLights;

    void packLight(float x0, float y0, float z0, float w0,
                   float x1, float y1, float z1, float w1,
                   float x2, float y2, float z2, float w2,
                   float x3, float y3, float z3, float w3);
};

#endif

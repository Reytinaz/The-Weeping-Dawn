#ifndef DIMENSION_MANAGEMENT
#define DIMENSION_MANAGEMENT

#include "chunkManager.hpp"
#include "Object3D.hpp"
#include "skybox.hpp"
#include "physics.hpp"
#include "unordered_map"
#include "map"
#include "biome.hpp"

struct CelestialBody {
    std::string name;
    std::string texturePath;
    std::shared_ptr<SourceLight> sourceLight;
    unsigned int textureId;
    float size;
    float softness;
};

class Dimension {
public:
    Dimension(const std::string& name);
    ~Dimension();

    std::string name;
    bool active = false;
    Physics* physics = nullptr;
    ChunkManager* chunkManager = nullptr;
    std::vector<std::shared_ptr<CelestialBody>> celestialBodies;
    std::shared_ptr<Skybox> skybox;
    std::vector<std::string> skyboxFaces;
    Vector3 spawnPoint;
    float noiseParams[3];
    std::map<int64_t, std::shared_ptr<Terrain>> chunks;

    std::vector<std::shared_ptr<Biome>> biomes;
    float biomeScale = 0.002f;

    mutable std::shared_ptr<MaterialSet> mergedMaterialSet;
    mutable std::unordered_map<std::string, int> mergedMaterialIndexMap;
    mutable std::mutex mergedMutex;

    float fogStart = 0.5f;
    float timeOfDay = 0.5f;
    float daySpeed = 0.02f;
    bool dayNightCycle = true;
    bool isDay = true;

    bool hasClouds = true;
    float cloudsDensity = 1.0f;
    float cloudsCover = 0.5f;
    float cloudsScale = 0.00003f;
    Vector3 cloudsWind{ 0.01f, 0.0f, 0.005f };

    float sunGlowIntensity = 1.0f;
    Vector3 dawnSkyColor = Vector3(1.0f, 0.5f, 0.2f);
    Vector3 skyColor = Vector3(1.2f, 1.2f, 1.2f);
    Vector3 nightSkyColor = Vector3(0.01f, 0.01f, 0.04f);
    std::string mainLightSource = "Sun";

    int getBiomeIndexAt(float worldX, float worldZ, const PerlinNoise* noise) const {
        if (biomes.empty() || !noise) return -1;
        float biomeNoise = noise->noise(worldX * biomeScale, worldZ * biomeScale);
        float t = (biomeNoise + 1.0f) * 0.5f;
        int index = static_cast<int>(t * biomes.size());
        return std::clamp(index, 0, static_cast<int>(biomes.size()) - 1);
    }
    std::shared_ptr<Biome> getBiomeAt(float worldX, float worldZ, std::shared_ptr<PerlinNoise> noise) const {
        int index = getBiomeIndexAt(worldX, worldZ, noise.get());
        return index >= 0 ? biomes[index] : nullptr;
    }
    void ensureMergedMaterialCache() const {
        std::lock_guard<std::mutex> lock(mergedMutex);
        if (mergedMaterialSet) return;
        mergedMaterialSet = std::make_shared<MaterialSet>();
        mergedMaterialSet->name = "merged_biomes";
        mergedMaterialIndexMap.clear();
        for (const auto& b : biomes) {
            if (!b || !b->materialSet) continue;
            for (const auto& mat : b->materialSet->materials) {
                std::string key = b->name + "|" + mat->name + "|" + mat->texturePath;
                if (mergedMaterialIndexMap.find(key) == mergedMaterialIndexMap.end()) {
                    auto copy = std::make_shared<Material>(*mat);
                    mergedMaterialSet->materials.push_back(copy);
                    int idx = static_cast<int>(mergedMaterialSet->materials.size() - 1);
                    mergedMaterialIndexMap[key] = idx;
                }
            }
        }
    }
    std::vector<BiomeBlend> getBiomesAt(float worldX, float worldZ,
        std::shared_ptr<PerlinNoise> noise,
        float blendRadius) const {
        std::vector<BiomeBlend> result;
        const size_t biomeCount = biomes.size();
        if (biomeCount == 0 || !noise) return result;
        if (biomeCount == 1) {
            result.push_back({ biomes[0], 1.0f });
            return result;
        }

        struct KernelSample {
            float ox;
            float oz;
            float weight;
        };
        static const std::vector<KernelSample> kernel = []() {
            std::vector<KernelSample> samplesOut;
            constexpr int samples = 7;
            constexpr float step = 2.0f / samples;
            for (int i = 0; i <= samples; ++i) {
                float ox = -1.0f + i * step;
                for (int j = 0; j <= samples; ++j) {
                    float oz = -1.0f + j * step;
                    float distSq = ox * ox + oz * oz;
                    if (distSq >= 1.0f) continue;
                    float t = std::sqrt(distSq);
                    float smooth = 1.0f - (t * t * (3.0f - 2.0f * t));
                    if (smooth > 0.001f) {
                        samplesOut.push_back({ ox, oz, smooth });
                    }
                }
            }
            return samplesOut;
        }();

        float stackWeights[32] = {};
        std::vector<float> heapWeights;
        float* weights = stackWeights;
        if (biomeCount > 32) {
            heapWeights.assign(biomeCount, 0.0f);
            weights = heapWeights.data();
        }

        const float actualRadius = std::max(1.0f, blendRadius);
        const PerlinNoise* rawNoise = noise.get();
        float totalWeight = 0.0f;

        for (const auto& s : kernel) {
            int idx = getBiomeIndexAt(worldX + s.ox * actualRadius, worldZ + s.oz * actualRadius, rawNoise);
            if (idx >= 0) {
                weights[idx] += s.weight;
                totalWeight += s.weight;
            }
        }

        if (totalWeight <= 0.0f) {
            int idx = getBiomeIndexAt(worldX, worldZ, rawNoise);
            if (idx >= 0) result.push_back({ biomes[idx], 1.0f });
            return result;
        }

        const float invTotal = 1.0f / totalWeight;
        result.reserve(biomeCount);
        for (size_t i = 0; i < biomeCount; ++i) {
            if (weights[i] > 0.0f) {
                result.push_back({ biomes[i], weights[i] * invTotal });
            }
        }
        return result;
    }

    std::shared_ptr<Terrain> getChunk(int64_t id) {
        auto it = chunks.find(id);
        return it != chunks.end() ? it->second : nullptr;
    }

    void addChunk(std::shared_ptr<Terrain> chunk) {
        chunks[chunk->id] = chunk;
    }

    void removeChunk(int64_t id) {
        chunks.erase(id);
    }

    void renderSkybox(std::shared_ptr<Camera> camera) const;
};

#endif
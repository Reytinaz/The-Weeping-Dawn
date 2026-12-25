#ifndef DIMENSION_MANAGEMENT
#define DIMENSION_MANAGEMENT

#include "chunkManager.hpp"
#include "Object3D.hpp"
#include "skybox.hpp"
#include "physics.hpp"
#include "unordered_map"
#include "map"
#include "biome.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

struct CelestialBody {
    std::string name;
    std::string texturePath;
    std::shared_ptr<SourceLight> sourceLight;
    unsigned int textureId;
    float size;
    float softness;
};

class Dimension {
private:
    static uint64_t splitMix64(uint64_t x) {
        x += 0x9E3779B97F4A7C15ULL;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31);
    }

    static uint64_t hashCell2D(int64_t x, int64_t z, uint64_t seed) {
        uint64_t h = seed ^ (static_cast<uint64_t>(x) * 0x9E3779B185EBCA87ULL);
        h = splitMix64(h);
        h ^= static_cast<uint64_t>(z) * 0xC2B2AE3D27D4EB4FULL;
        return splitMix64(h);
    }

    static double hashToUnitDouble(uint64_t h) {
        return static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
    }

    static double hashValueNoise2D(double x, double z, uint64_t seed) {
        const double fx = std::floor(x);
        const double fz = std::floor(z);
        const int64_t ix = static_cast<int64_t>(fx);
        const int64_t iz = static_cast<int64_t>(fz);
        const double tx = x - fx;
        const double tz = z - fz;
        const double u = tx * tx * (3.0 - 2.0 * tx);
        const double v = tz * tz * (3.0 - 2.0 * tz);

        const double n00 = hashToUnitDouble(hashCell2D(ix, iz, seed));
        const double n10 = hashToUnitDouble(hashCell2D(ix + 1, iz, seed));
        const double n01 = hashToUnitDouble(hashCell2D(ix, iz + 1, seed));
        const double n11 = hashToUnitDouble(hashCell2D(ix + 1, iz + 1, seed));

        const double nx0 = n00 + (n10 - n00) * u;
        const double nx1 = n01 + (n11 - n01) * u;
        return (nx0 + (nx1 - nx0) * v) * 2.0 - 1.0;
    }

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
    float biomeScale = 0.0018f;
    bool cavesEnabled = true;
    uint64_t biomeSeed = 0;
    double biomeOffsetX = 0.0;
    double biomeOffsetZ = 0.0;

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

    void setSeed(unsigned int seed) {
        biomeSeed = splitMix64(static_cast<uint64_t>(seed) ^ 0xD1B54A32D192ED03ULL);
        const uint64_t ox = splitMix64(biomeSeed ^ 0x9E3779B97F4A7C15ULL);
        const uint64_t oz = splitMix64(biomeSeed ^ 0xBF58476D1CE4E5B9ULL);
        const uint64_t fx = splitMix64(biomeSeed ^ 0x94D049BB133111EBULL);
        const uint64_t fz = splitMix64(biomeSeed ^ 0x369DEA0F31A53F85ULL);
        const int64_t cellShiftX = static_cast<int64_t>(ox & 0xFFFFFULL) - 0x80000LL;
        const int64_t cellShiftZ = static_cast<int64_t>(oz & 0xFFFFFULL) - 0x80000LL;
        biomeOffsetX = static_cast<double>(cellShiftX) + (0.20 + 0.60 * hashToUnitDouble(fx));
        biomeOffsetZ = static_cast<double>(cellShiftZ) + (0.20 + 0.60 * hashToUnitDouble(fz));
    }

    void sampleWarpedBiomeCoords(double worldX, double worldZ, double& outWx, double& outWz) const {
        const double scale = static_cast<double>(std::clamp(biomeScale, 0.0001f, 0.02f));
        const double sx = worldX * scale + biomeOffsetX;
        const double sz = worldZ * scale + biomeOffsetZ;

        // Multi-octave infinite-period domain warp for organic, non-repeating biome borders.
        const uint64_t warpSeedX1 = biomeSeed ^ 0x243F6A8885A308D3ULL;
        const uint64_t warpSeedZ1 = biomeSeed ^ 0x13198A2E03707344ULL;
        const uint64_t warpSeedX2 = biomeSeed ^ 0xA4093822299F31D0ULL;
        const uint64_t warpSeedZ2 = biomeSeed ^ 0x082EFA98EC4E6C89ULL;

        outWx = sx
            + hashValueNoise2D(sx * 1.45, sz * 1.45, warpSeedX1) * 0.22
            + hashValueNoise2D(sx * 2.80 + 17.3, sz * 2.80 - 9.7, warpSeedX2) * 0.045;
        outWz = sz
            + hashValueNoise2D(sx * 1.45, sz * 1.45, warpSeedZ1) * 0.22
            + hashValueNoise2D(sx * 2.80 - 11.4, sz * 2.80 + 23.1, warpSeedZ2) * 0.045;
    }

    int getBiomeIndexAt(float worldX, float worldZ, const PerlinNoise* noise) const {
        (void)noise;
        const size_t count = biomes.size();
        if (count == 0) return -1;
        if (count == 1) return 0;

        double wx = 0.0;
        double wz = 0.0;
        sampleWarpedBiomeCoords(static_cast<double>(worldX), static_cast<double>(worldZ), wx, wz);

        const int64_t baseCx = static_cast<int64_t>(std::floor(wx));
        const int64_t baseCz = static_cast<int64_t>(std::floor(wz));

        const uint64_t siteSeed = biomeSeed ^ 0x452821E638D01377ULL;
        int64_t bestCx = baseCx;
        int64_t bestCz = baseCz;
        double bestDistSq = 1e30;

        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int64_t cx = baseCx + dx;
                const int64_t cz = baseCz + dz;
                const uint64_t h = hashCell2D(cx, cz, siteSeed);
                const uint64_t h2 = splitMix64(h);
                const double siteX = static_cast<double>(cx) + (0.12 + 0.76 * hashToUnitDouble(h));
                const double siteZ = static_cast<double>(cz) + (0.12 + 0.76 * hashToUnitDouble(h2));
                const double ddx = wx - siteX;
                const double ddz = wz - siteZ;
                const double dSq = ddx * ddx + ddz * ddz;
                if (dSq < bestDistSq) {
                    bestDistSq = dSq;
                    bestCx = cx;
                    bestCz = cz;
                }
            }
        }

        const uint64_t pick = hashCell2D(bestCx, bestCz, biomeSeed ^ 0xBE5466CF34E90C6CULL);
        return static_cast<int>(pick % static_cast<uint64_t>(count));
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
        std::unordered_map<std::string, int> slotKeyToIndex;

        auto makeSlotKey = [](const Material& mat) -> std::string {
            std::string path = mat.texturePath;
            for (char& c : path) {
                if (c == '\\') c = '/';
                else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            const int uvQ = static_cast<int>(std::lround(mat.uvScale * 100.0f));
            const int rQ = static_cast<int>(std::lround(mat.color.x * 255.0f));
            const int gQ = static_cast<int>(std::lround(mat.color.y * 255.0f));
            const int bQ = static_cast<int>(std::lround(mat.color.z * 255.0f));
            return path + "|" + std::to_string(uvQ) + "|" + std::to_string(rQ) + "," +
                   std::to_string(gQ) + "," + std::to_string(bQ);
        };

        for (const auto& b : biomes) {
            if (!b || !b->materialSet) continue;
            for (const auto& mat : b->materialSet->materials) {
                if (!mat) continue;
                const std::string key = b->name + "|" + mat->name + "|" + mat->texturePath;
                if (mergedMaterialIndexMap.find(key) != mergedMaterialIndexMap.end()) continue;

                const std::string slotKey = makeSlotKey(*mat);
                auto slotIt = slotKeyToIndex.find(slotKey);
                if (slotIt != slotKeyToIndex.end()) {
                    mergedMaterialIndexMap[key] = slotIt->second;
                    continue;
                }

                if (mergedMaterialSet->materials.size() >= 16) {
                    continue;
                }
                auto copy = std::make_shared<Material>(*mat);
                mergedMaterialSet->materials.push_back(copy);
                const int idx = static_cast<int>(mergedMaterialSet->materials.size() - 1);
                slotKeyToIndex[slotKey] = idx;
                mergedMaterialIndexMap[key] = idx;
            }
        }
    }
    std::vector<BiomeBlend> getBiomesAt(float worldX, float worldZ,
        std::shared_ptr<PerlinNoise> noise,
        float blendRadius) const {
        (void)noise;
        std::vector<BiomeBlend> result;
        const size_t biomeCount = biomes.size();
        if (biomeCount == 0) return result;
        if (biomeCount == 1) {
            result.push_back({ biomes[0], 1.0f });
            return result;
        }

        // Continuous C2 Voronoi site distance blending (eliminates discrete kernel stair-steps).
        double wx = 0.0;
        double wz = 0.0;
        sampleWarpedBiomeCoords(static_cast<double>(worldX), static_cast<double>(worldZ), wx, wz);

        const int64_t baseCx = static_cast<int64_t>(std::floor(wx));
        const int64_t baseCz = static_cast<int64_t>(std::floor(wz));
        const uint64_t siteSeed = biomeSeed ^ 0x452821E638D01377ULL;
        const uint64_t pickSeed = biomeSeed ^ 0xBE5466CF34E90C6CULL;

        double siteDists[25];
        int siteBiomes[25];
        double minDist = 1e30;
        int n = 0;

        for (int dz = -2; dz <= 2; ++dz) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int64_t cx = baseCx + dx;
                const int64_t cz = baseCz + dz;
                const uint64_t h = hashCell2D(cx, cz, siteSeed);
                const uint64_t h2 = splitMix64(h);
                const double siteX = static_cast<double>(cx) + (0.12 + 0.76 * hashToUnitDouble(h));
                const double siteZ = static_cast<double>(cz) + (0.12 + 0.76 * hashToUnitDouble(h2));
                const double ddx = wx - siteX;
                const double ddz = wz - siteZ;
                const double d = std::sqrt(ddx * ddx + ddz * ddz);
                const uint64_t pick = hashCell2D(cx, cz, pickSeed);
                siteDists[n] = d;
                siteBiomes[n] = static_cast<int>(pick % static_cast<uint64_t>(biomeCount));
                if (d < minDist) minDist = d;
                ++n;
            }
        }

        const double scale = static_cast<double>(std::clamp(biomeScale, 0.0001f, 0.02f));
        const double band = std::clamp(static_cast<double>(std::max(1.0f, blendRadius)) * scale * 3.4, 0.08, 0.72);

        double stackWeights[32] = {};
        std::vector<double> heapWeights;
        double* weights = stackWeights;
        if (biomeCount > 32) {
            heapWeights.assign(biomeCount, 0.0);
            weights = heapWeights.data();
        }

        double totalWeight = 0.0;
        for (int i = 0; i < n; ++i) {
            const double diff = siteDists[i] - minDist;
            if (diff >= band) continue;
            const double u = 1.0 - diff / band;
            const double w = u * u * u * (u * (u * 6.0 - 15.0) + 10.0);
            if (w > 0.0) {
                weights[siteBiomes[i]] += w;
                totalWeight += w;
            }
        }

        if (totalWeight <= 0.0) {
            const int idx = getBiomeIndexAt(worldX, worldZ, nullptr);
            if (idx >= 0) result.push_back({ biomes[idx], 1.0f });
            return result;
        }

        const double invTotal = 1.0 / totalWeight;
        result.reserve(biomeCount);
        for (size_t i = 0; i < biomeCount; ++i) {
            if (weights[i] > 1e-6) {
                result.push_back({ biomes[i], static_cast<float>(weights[i] * invTotal) });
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
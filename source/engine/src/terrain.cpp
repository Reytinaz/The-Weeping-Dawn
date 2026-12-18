#include "targetArch.hpp"
#include "terrain.hpp"
#include "dimensionManager.hpp"
#include "biome.hpp"
#include "engine.hpp"
#include "glad.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>

PerlinNoise::PerlinNoise(unsigned int seed) {
    p.resize(512);
    std::vector<int> perm(256);
    std::iota(perm.begin(), perm.end(), 0);
    std::shuffle(perm.begin(), perm.end(), std::mt19937(seed));
    for (int i = 0; i < 512; ++i) p[i] = perm[i & 255];
}

static float smoothstep(float edge0, float edge1, float x) {
    float denom = edge1 - edge0;
    if (std::abs(denom) <= 1e-6f) return (x >= edge1) ? 1.0f : 0.0f;
    float t = (x - edge0) / denom;
    t = std::max(0.0f, std::min(1.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

namespace {
constexpr float kCaveCavityEps = 0.002f;
constexpr float kCaveOpenEps = 0.002f;
constexpr float kCaveBedrockY = -28.0f;

uint64_t caveSplitMix64(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

uint64_t caveHash2D(int64_t x, int64_t z, uint64_t seed) {
    uint64_t h = seed ^ (static_cast<uint64_t>(x) * 0x9E3779B185EBCA87ULL);
    h = caveSplitMix64(h);
    h ^= static_cast<uint64_t>(z) * 0xC2B2AE3D27D4EB4FULL;
    return caveSplitMix64(h);
}

float caveHashFloat(uint64_t h) {
    return static_cast<float>((h >> 40) & 0xFFFFFFULL) * (1.0f / 16777216.0f);
}

float caveValueNoise2D(double x, double z, uint64_t seed) {
    const double fx = std::floor(x);
    const double fz = std::floor(z);
    const int64_t ix = static_cast<int64_t>(fx);
    const int64_t iz = static_cast<int64_t>(fz);
    const float tx = static_cast<float>(x - fx);
    const float tz = static_cast<float>(z - fz);
    const float u = tx * tx * (3.0f - 2.0f * tx);
    const float v = tz * tz * (3.0f - 2.0f * tz);

    const float n00 = caveHashFloat(caveHash2D(ix, iz, seed));
    const float n10 = caveHashFloat(caveHash2D(ix + 1, iz, seed));
    const float n01 = caveHashFloat(caveHash2D(ix, iz + 1, seed));
    const float n11 = caveHashFloat(caveHash2D(ix + 1, iz + 1, seed));

    const float nx0 = n00 + (n10 - n00) * u;
    const float nx1 = n01 + (n11 - n01) * u;
    return (nx0 + (nx1 - nx0) * v) * 2.0f - 1.0f;
}

float caveFbm2D(double x, double z, int octaves, uint64_t seed) {
    float sum = 0.0f;
    float amp = 1.0f;
    float norm = 0.0f;
    double freq = 1.0;
    for (int i = 0; i < octaves; ++i) {
        sum += caveValueNoise2D(x * freq, z * freq, seed + static_cast<uint64_t>(i) * 0x9E3779B97F4A7C15ULL) * amp;
        norm += amp;
        amp *= 0.5f;
        freq *= 2.03;
    }
    return (norm > 0.0f) ? (sum / norm) : 0.0f;
}

struct CaveSample {
    float floorY = 0.0f;
    float ceilY = 0.0f;
    float skyVis = 1.0f;
    bool hasCavity = false;
    bool isOpen = false;
};

CaveSample evaluateCaveField(float worldX, float worldZ, float surfaceY, uint64_t baseSeed) {
    CaveSample out;
    const double wx = static_cast<double>(worldX);
    const double wz = static_cast<double>(worldZ);

    const uint64_t warpSeedX = caveSplitMix64(baseSeed ^ 0x243F6A8885A308D3ULL);
    const uint64_t warpSeedZ = caveSplitMix64(baseSeed ^ 0x13198A2E03707344ULL);
    const uint64_t t1Seed = caveSplitMix64(baseSeed ^ 0xA4093822299F31D0ULL);
    const uint64_t t2Seed = caveSplitMix64(baseSeed ^ 0x082EFA98EC4E6C89ULL);
    const uint64_t chSeed = caveSplitMix64(baseSeed ^ 0x452821E638D01377ULL);
    const uint64_t entSeed = caveSplitMix64(baseSeed ^ 0xBE5466CF34E90C6CULL);
    const uint64_t depSeed = caveSplitMix64(baseSeed ^ 0xC0AC29B7C97C50DDULL);
    const uint64_t detSeedF = caveSplitMix64(baseSeed ^ 0x3F84D5B5B5470917ULL);
    const uint64_t detSeedC = caveSplitMix64(baseSeed ^ 0x9216D5D98979FB1BULL);

    // Smooth domain warp for organic winding cave passages.
    const double warpX = static_cast<double>(caveFbm2D(wx * 0.014, wz * 0.014, 2, warpSeedX)) * 18.0;
    const double warpZ = static_cast<double>(caveFbm2D(wx * 0.014, wz * 0.014, 2, warpSeedZ)) * 18.0;
    const double px = wx + warpX;
    const double pz = wz + warpZ;

    // Primary tunnel network (zero-contour band).
    const float n1 = caveFbm2D(px * 0.0115, pz * 0.0115, 3, t1Seed);
    const float d1 = std::abs(n1);
    const float w1 = 0.056f;
    float t1 = std::clamp(1.0f - d1 / w1, 0.0f, 1.0f);
    t1 = (t1 > 0.0f) ? std::pow(t1, 0.52f) : 0.0f;

    // Secondary rotated intersecting branch network.
    const double rx = px * 0.6018 - pz * 0.7986;
    const double rz = px * 0.7986 + pz * 0.6018;
    const float n2 = caveFbm2D(rx * 0.0102 + 37.5, rz * 0.0102 - 19.2, 3, t2Seed);
    const float d2 = std::abs(n2);
    const float w2 = 0.050f;
    float t2 = std::clamp(1.0f - d2 / w2, 0.0f, 1.0f);
    t2 = (t2 > 0.0f) ? std::pow(t2, 0.52f) : 0.0f;

    const float tunnelMask = std::max(t1, t2);

    // Wider caverns anchored along existing tunnel intersections.
    const float chNoise = caveFbm2D(wx * 0.0125 - 11.0, wz * 0.0125 + 29.0, 2, chSeed);
    const float chamber = smoothstep(0.26f, 0.64f, chNoise) * smoothstep(0.05f, 0.35f, tunnelMask);

    // Keep the immediate spawn area around (0, 0) solid ground.
    const float distFromOrigin = std::sqrt(worldX * worldX + worldZ * worldZ);
    const float spawnSafe = smoothstep(14.0f, 28.0f, distFromOrigin);

    const float entNoise = caveFbm2D(wx * 0.0085 + 7.1, wz * 0.0085 - 13.4, 2, entSeed);
    const float entrance = smoothstep(0.20f, 0.54f, entNoise) * spawnSafe;

    const float depthNoise = caveFbm2D(wx * 0.0075, wz * 0.0075, 2, depSeed);
    const float refSurf = std::clamp(surfaceY, -10.0f, 24.0f);
    const float deepCenter = -9.5f + refSurf * 0.30f + depthNoise * 3.6f;
    const float entranceCenter = surfaceY - 0.65f;
    const float centerY = deepCenter + (entranceCenter - deepCenter) * entrance;

    const float rawHalfHeight = (tunnelMask * 3.5f + chamber * 2.9f) * spawnSafe;
    if (rawHalfHeight <= 0.02f) {
        const float collapsed = std::min(centerY, surfaceY);
        out.floorY = collapsed;
        out.ceilY = collapsed;
        out.isOpen = (surfaceY - collapsed) <= kCaveOpenEps;
        if (out.isOpen) {
            out.floorY = surfaceY;
            out.ceilY = surfaceY;
        }
        out.hasCavity = false;
        out.skyVis = 1.0f;
        return out;
    }

    const float detailWeight = smoothstep(0.0f, 0.28f, tunnelMask);
    const float floorDetail = caveFbm2D(wx * 0.075, wz * 0.075, 2, detSeedF) * 0.48f * detailWeight;
    const float ceilDetail = caveFbm2D(wx * 0.068 + 5.2, wz * 0.068 - 8.7, 2, detSeedC) * 0.88f * detailWeight;

    float floorY = centerY - rawHalfHeight * 0.80f + floorDetail;
    float ceilY = centerY + rawHalfHeight * 1.18f + ceilDetail;

    floorY = std::max(floorY, kCaveBedrockY);
    ceilY = std::max(ceilY, floorY);
    floorY = std::min(floorY, surfaceY);
    ceilY = std::min(ceilY, surfaceY);

    const bool isOpen = (surfaceY - ceilY) <= kCaveOpenEps;
    if (isOpen) {
        ceilY = surfaceY;
    }

    const bool hasCavity = (ceilY - floorY) > kCaveCavityEps;
    if (!hasCavity) {
        floorY = ceilY;
    }

    out.floorY = floorY;
    out.ceilY = ceilY;
    out.hasCavity = hasCavity;
    out.isOpen = isOpen;

    if (isOpen) {
        out.skyVis = 1.0f;
    }
    else {
        const float roofThickness = std::max(surfaceY - ceilY, 0.0f);
        const float depthFade = 1.0f - smoothstep(0.0f, 4.5f, roofThickness);
        const float mouthGlow = smoothstep(0.24f, 0.56f, entrance) * 0.65f;
        out.skyVis = std::clamp(std::max(depthFade, mouthGlow), 0.05f, 1.0f);
    }
    return out;
}

std::string toLowerAscii(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}
} // namespace

float PerlinNoise::fade(float t) {
    return t * t * t * (t * (t * 6 - 15) + 10);
}

float PerlinNoise::lerp(float t, float a, float b) {
    return a + t * (b - a);
}

float PerlinNoise::grad(int hash, float x, float y) {
    int h = hash & 7;
    float u = h < 4 ? x : y;
    float v = h < 4 ? y : x;
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}

float PerlinNoise::noise(float x, float y) const {
    int X = (int)floor(x) & 255;
    int Y = (int)floor(y) & 255;
    x -= floor(x);
    y -= floor(y);
    float u = fade(x);
    float v = fade(y);

    int aa = p[p[X] + Y];
    int ab = p[p[X] + Y + 1];
    int ba = p[p[X + 1] + Y];
    int bb = p[p[X + 1] + Y + 1];

    float res = lerp(v,
        lerp(u, grad(aa, x, y), grad(ba, x - 1, y)),
        lerp(u, grad(ab, x, y - 1), grad(bb, x - 1, y - 1))
    );
    return res;
}

float PerlinNoise::ridgedNoise(float x, float y, float roughness) const {
    float n = noise(x, y);
    n = 1.0f - abs(n);
    return pow(n, roughness);
}

float PerlinNoise::billowNoise(float x, float y) const {
    float n = noise(x, y);
    return abs(n) * 2.0f - 1.0f;
}

float PerlinNoise::clampedNoise(float x, float y, float low, float high) const {
    float n = noise(x, y);
    n = (n + 1.0f) * 0.5f;
    return low + n * (high - low);
}

Terrain::Terrain(int gridX, int gridZ, int width, int depth, float gridSpacing, float heightScale)
    : m_width(width), m_depth(depth), m_gridSpacing(gridSpacing), m_heightScale(heightScale),
    VAO(0), VBO(0), indexCount(0),
    gridX(gridX), gridZ(gridZ), m_materialSet(nullptr)
{
    if (width < 2 || depth < 2) {
        throw std::runtime_error("Chunk size must be at least 2");
    }
    m_heights.resize(width * depth, 0.0f);
    m_normals.resize(width * depth, Vector3(0, 1, 0));
    id = (static_cast<int64_t>(gridX) << 32) | (static_cast<uint32_t>(gridZ));
    m_materialWeights.resize(width * depth);
    m_originX = gridX * (width - 1) * gridSpacing;
    m_originZ = gridZ * (depth - 1) * gridSpacing;
}

Terrain::~Terrain() {
    if (VAO) glDeleteVertexArrays(1, &VAO);
    if (VBO) glDeleteBuffers(1, &VBO);
}

float Terrain::calculateBiomeHeight(float worldX, float worldZ, std::shared_ptr<Biome> biome) const {
    if (!biome || !noise) return 0;
    const auto& params = biome->noiseParams;

    float nx = worldX * params.baseFreq;
    float nz = worldZ * params.baseFreq;

    float y = 0.0f;
    float amp = 1.0f;
    float freq = 1.0f;
    float maxAmp = 0.0f;

    for (int o = 0; o < params.octaves; ++o) {
        float n = noise->noise(nx * freq, nz * freq);
        y += n * amp;
        maxAmp += amp;
        amp *= params.persistence;
        freq *= 2.0f;
    }

    if (maxAmp > 0) y /= maxAmp;

    float t = (y + 1.0f) * 0.5f;
    t = pow(t, params.redistribution);
    y = t * 2.0f - 1.0f;

    return y * params.amplitude;
}

void Terrain::setDiffuseTexture(const std::string& filepath) {
    auto tex = std::make_shared<Texture>();
    if (tex->loadFromFile(filepath, true)) {
        this->diffuseTexture = tex;
        this->texturePath = filepath;
    }
    else {
        std::cerr << "Failed to load diffuse texture for terrain: " << filepath << std::endl;
    }
}

std::shared_ptr<Texture> Terrain::getDiffuseTexture() {
    return diffuseTexture;
}

void Terrain::setMaterialSet(std::shared_ptr<MaterialSet> materialSet) {
    m_materialSet = materialSet;
}

void Terrain::smoothHeights(int iterations) {
    std::vector<float> newHeights = m_heights;

    for (int iter = 0; iter < iterations; ++iter) {
        for (int z = 1; z < m_depth - 1; ++z) {
            for (int x = 1; x < m_width - 1; ++x) {
                int idx = z * m_width + x;

                float sum = 0;
                sum += m_heights[(z - 1) * m_width + x];
                sum += m_heights[(z + 1) * m_width + x];
                sum += m_heights[z * m_width + (x - 1)];
                sum += m_heights[z * m_width + (x + 1)];
                sum += m_heights[(z - 1) * m_width + (x - 1)];
                sum += m_heights[(z - 1) * m_width + (x + 1)];
                sum += m_heights[(z + 1) * m_width + (x - 1)];
                sum += m_heights[(z + 1) * m_width + (x + 1)];

                float avg = sum / 8.0f;

                newHeights[idx] = m_heights[idx] * 0.5f + avg * 0.5f;
            }
        }
        m_heights = newHeights;
    }
}

void Terrain::smoothEdges(std::shared_ptr<Terrain> leftNeighbor,
    std::shared_ptr<Terrain> rightNeighbor,
    std::shared_ptr<Terrain> topNeighbor,
    std::shared_ptr<Terrain> bottomNeighbor,
    int blendRadius) {

    if (!leftNeighbor && !rightNeighbor && !topNeighbor && !bottomNeighbor) return;
    std::vector<float> newHeights = m_heights;

    if (leftNeighbor && leftNeighbor->m_heights.size() == m_heights.size()) {
        for (int z = 0; z < m_depth; ++z) {
            for (int x = 0; x < blendRadius; ++x) {
                int idx = z * m_width + x;
                float t = (float)x / blendRadius;
                float weight = 1.0f - t * t * (3.0f - 2.0f * t);

                int rightX = (m_width - 1) - (blendRadius - x);
                float neighborHeight = leftNeighbor->m_heights[z * m_width + rightX];

                newHeights[idx] = m_heights[idx] * weight + neighborHeight * (1.0f - weight);
            }
        }
    }

    if (rightNeighbor && rightNeighbor->m_heights.size() == m_heights.size()) {
        for (int z = 0; z < m_depth; ++z) {
            for (int x = m_width - blendRadius; x < m_width; ++x) {
                int idx = z * m_width + x;
                int dist = x - (m_width - blendRadius);
                float t = (float)dist / blendRadius;
                float weight = 1.0f - t * t * (3.0f - 2.0f * t);

                int leftX = blendRadius - dist - 1;
                if (leftX >= 0 && leftX < m_width) {
                    float neighborHeight = rightNeighbor->m_heights[z * m_width + leftX];
                    newHeights[idx] = m_heights[idx] * weight + neighborHeight * (1.0f - weight);
                }
            }
        }
    }

    if (topNeighbor && topNeighbor->m_heights.size() == m_heights.size()) {
        for (int x = 0; x < m_width; ++x) {
            for (int z = 0; z < blendRadius; ++z) {
                int idx = z * m_width + x;
                float t = (float)z / blendRadius;
                float weight = 1.0f - t * t * (3.0f - 2.0f * t);

                int bottomZ = (m_depth - 1) - (blendRadius - z);
                if (bottomZ >= 0 && bottomZ < m_depth) {
                    float neighborHeight = topNeighbor->m_heights[bottomZ * m_width + x];
                    newHeights[idx] = newHeights[idx] * weight + neighborHeight * (1.0f - weight);
                }
            }
        }
    }

    if (bottomNeighbor && bottomNeighbor->m_heights.size() == m_heights.size()) {
        for (int x = 0; x < m_width; ++x) {
            for (int z = m_depth - blendRadius; z < m_depth; ++z) {
                int idx = z * m_width + x;
                int dist = z - (m_depth - blendRadius);
                float t = (float)dist / blendRadius;
                float weight = 1.0f - t * t * (3.0f - 2.0f * t);

                int topZ = blendRadius - dist - 1;
                if (topZ >= 0 && topZ < m_depth) {
                    float neighborHeight = bottomNeighbor->m_heights[topZ * m_width + x];
                    newHeights[idx] = newHeights[idx] * weight + neighborHeight * (1.0f - weight);
                }
            }
        }
    }

    m_heights = newHeights;
    computeNormalsWithNeighbors(leftNeighbor, rightNeighbor, topNeighbor, bottomNeighbor);
}

void Terrain::computeNormalsWithNeighbors(std::shared_ptr<Terrain> leftNeighbor,
    std::shared_ptr<Terrain> rightNeighbor,
    std::shared_ptr<Terrain> topNeighbor,
    std::shared_ptr<Terrain> bottomNeighbor) {

    std::fill(m_normals.begin(), m_normals.end(), Vector3(0, 0, 0));

    auto getHeight = [&](int x, int z) -> float {
        if (x >= 0 && x < m_width && z >= 0 && z < m_depth) {
            return m_heights[z * m_width + x];
        }

        if (x < 0 && leftNeighbor) {
            int nx = m_width + x;
            if (nx >= 0 && nx < m_width && z >= 0 && z < m_depth) {
                return leftNeighbor->m_heights[z * m_width + nx];
            }
        }
        if (x >= m_width && rightNeighbor) {
            int nx = x - m_width;
            if (nx >= 0 && nx < m_width && z >= 0 && z < m_depth) {
                return rightNeighbor->m_heights[z * m_width + nx];
            }
        }
        if (z < 0 && topNeighbor) {
            int nz = m_depth + z;
            if (x >= 0 && x < m_width && nz >= 0 && nz < m_depth) {
                return topNeighbor->m_heights[nz * m_width + x];
            }
        }
        if (z >= m_depth && bottomNeighbor) {
            int nz = z - m_depth;
            if (x >= 0 && x < m_width && nz >= 0 && nz < m_depth) {
                return bottomNeighbor->m_heights[nz * m_width + x];
            }
        }

        if (x < 0 && z < 0 && leftNeighbor && topNeighbor) {
            int nx = m_width + x;
            int nz = m_depth + z;
            if (nx >= 0 && nx < m_width && nz >= 0 && nz < m_depth) {
                return leftNeighbor->m_heights[nz * m_width + nx];
            }
        }
        if (x >= m_width && z < 0 && rightNeighbor && topNeighbor) {
            int nx = x - m_width;
            int nz = m_depth + z;
            if (nx >= 0 && nx < m_width && nz >= 0 && nz < m_depth) {
                return rightNeighbor->m_heights[nz * m_width + nx];
            }
        }
        if (x < 0 && z >= m_depth && leftNeighbor && bottomNeighbor) {
            int nx = m_width + x;
            int nz = z - m_depth;
            if (nx >= 0 && nx < m_width && nz >= 0 && nz < m_depth) {
                return leftNeighbor->m_heights[nz * m_width + nx];
            }
        }
        if (x >= m_width && z >= m_depth && rightNeighbor && bottomNeighbor) {
            int nx = x - m_width;
            int nz = z - m_depth;
            if (nx >= 0 && nx < m_width && nz >= 0 && nz < m_depth) {
                return rightNeighbor->m_heights[nz * m_width + nx];
            }
        }

        return 0;
        };

    for (int z = 0; z < m_depth; ++z) {
        for (int x = 0; x < m_width; ++x) {
            Vector3 normal(0, 0, 0);

            float hx1 = getHeight(x + 1, z);
            float hx_1 = getHeight(x - 1, z);
            float hz1 = getHeight(x, z + 1);
            float hz_1 = getHeight(x, z - 1);

            float dx = (hx1 - hx_1) / (2.0f * m_gridSpacing);
            float dz = (hz1 - hz_1) / (2.0f * m_gridSpacing);

            normal = Vector3(-dx, 1.0f, -dz).normalized();

            m_normals[z * m_width + x] = normal;
        }
    }
}

void Terrain::generateMaterials(std::shared_ptr<PerlinNoise> noise, float baseFreq) {
    (void)baseFreq;
    const std::unordered_map<std::string, int>* materialKeyToIndex = nullptr;
    if (dimension && dimension->mergedMaterialSet) {
        m_materialSet = dimension->mergedMaterialSet;
        materialKeyToIndex = &dimension->mergedMaterialIndexMap;
    }

    if (!m_materialSet) {
        if (m_biome && m_biome->materialSet)
            m_materialSet = m_biome->materialSet;
        if (!m_materialSet)
            return;
    }

    // Precompute local->global material index mapping per biome to avoid per-vertex map/string allocations.
    struct BiomeMatLookup {
        const Biome* biome = nullptr;
        std::vector<int> globalIndices;
    };

    std::vector<BiomeMatLookup> lookups;
    if (dimension && materialKeyToIndex) {
        lookups.reserve(dimension->biomes.size());
        for (const auto& b : dimension->biomes) {
            BiomeMatLookup entry;
            entry.biome = b.get();
            if (b && b->materialSet) {
                entry.globalIndices.resize(b->materialSet->materials.size(), -1);
                for (size_t i = 0; i < b->materialSet->materials.size(); ++i) {
                    const auto& matPtr = b->materialSet->materials[i];
                    std::string key = b->name + "|" + matPtr->name + "|" + matPtr->texturePath;
                    auto it = materialKeyToIndex->find(key);
                    if (it != materialKeyToIndex->end()) {
                        entry.globalIndices[i] = it->second;
                    }
                }
            }
            lookups.push_back(std::move(entry));
        }
    }

    float worldOriginX = gridX * (m_width - 1) * m_gridSpacing;
    float worldOriginZ = gridZ * (m_depth - 1) * m_gridSpacing;

    std::vector<BiomeBlend> biomes;
    for (int z = 0; z < m_depth; ++z) {
        float worldZ = worldOriginZ + z * m_gridSpacing;
        for (int x = 0; x < m_width; ++x) {
            int idx = z * m_width + x;
            float worldX = worldOriginX + x * m_gridSpacing;
            float height = m_heights[idx];

            if (dimension) {
                biomes = dimension->getBiomesAt(worldX, worldZ, noise, 16.0f);
            }
            else {
                biomes.clear();
                biomes.push_back({ m_biome, 1.0f });
            }

            int bestMat = -1;
            int secondMat = -1;
            float bestWeight = 0.0f;
            float secondWeight = 0.0f;

            for (const auto& [biome, weight] : biomes) {
                if (!biome || !biome->materialSet || weight <= 0.0f) continue;

                int globalIdx = -1;
                if (materialKeyToIndex) {
                    const BiomeMatLookup* lookup = nullptr;
                    for (const auto& candidate : lookups) {
                        if (candidate.biome == biome.get()) {
                            lookup = &candidate;
                            break;
                        }
                    }
                    if (!lookup) continue;
                    int localMatIdx = biome->materialSet->getMaterialIndexAtHeight(height);
                    if (localMatIdx < 0 || localMatIdx >= static_cast<int>(lookup->globalIndices.size())) continue;
                    globalIdx = lookup->globalIndices[localMatIdx];
                }
                else {
                    globalIdx = biome->materialSet->getMaterialIndexAtHeight(height);
                }
                if (globalIdx < 0) continue;

                if (globalIdx == bestMat) {
                    bestWeight += weight;
                }
                else if (globalIdx == secondMat) {
                    secondWeight += weight;
                    if (secondWeight > bestWeight) {
                        std::swap(bestMat, secondMat);
                        std::swap(bestWeight, secondWeight);
                    }
                }
                else if (weight > bestWeight) {
                    secondMat = bestMat;
                    secondWeight = bestWeight;
                    bestMat = globalIdx;
                    bestWeight = weight;
                }
                else if (weight > secondWeight) {
                    secondMat = globalIdx;
                    secondWeight = weight;
                }
            }

            if (bestMat < 0) {
                m_materialWeights[idx] = { 0.0f, 0.0f, 0.0f, 0.0f };
                continue;
            }

            float blend = 0.0f;
            if (secondMat < 0 || secondWeight <= 1e-5f) {
                secondMat = bestMat;
                blend = 0.0f;
            }
            else {
                // Keep material pair canonically ordered so interpolated indices stay stable across triangle edges.
                if (bestMat > secondMat) {
                    std::swap(bestMat, secondMat);
                    std::swap(bestWeight, secondWeight);
                }
                blend = secondWeight / std::max(bestWeight + secondWeight, 1e-5f);
            }

            m_materialWeights[idx].matBL = static_cast<float>(bestMat);
            m_materialWeights[idx].matBR = static_cast<float>(secondMat);
            m_materialWeights[idx].matTL = blend;
            m_materialWeights[idx].matTR = blend;
        }
    }
}

void Terrain::generate(float baseFreq, int octaves, float persistence, bool buildBuffersNow) {
    float worldOriginX = gridX * (m_width - 1) * m_gridSpacing;
    float worldOriginZ = gridZ * (m_depth - 1) * m_gridSpacing;

    for (int z = 0; z < m_depth; ++z) {
        for (int x = 0; x < m_width; ++x) {
            float worldX = worldOriginX + x * m_gridSpacing;
            float worldZ = worldOriginZ + z * m_gridSpacing;

            float nx = worldX / (m_width * m_gridSpacing) * baseFreq;
            float nz = worldZ / (m_depth * m_gridSpacing) * baseFreq;

            float y = 0.0f;
            float amp = 1.0f;
            float freq = 1.0f;
            for (int o = 0; o < octaves; ++o) {
                y += noise->noise(nx * freq, nz * freq) * amp;
                amp *= persistence;
                freq *= 2.0f;
            }
            m_heights[z * m_width + x] = y * m_heightScale;
        }
    }
    clearCaves();
    computeNormals();
    computeBounds();

    if (buildBuffersNow) buildBuffers();
}

void Terrain::generate(const std::vector<std::vector<float>>& heightmap, bool buildBuffersNow) {
    for (int z = 0; z < m_depth; ++z)
        for (int x = 0; x < m_width; ++x)
            m_heights[z * m_width + x] = heightmap[z][x] * m_heightScale;
    clearCaves();
    computeNormals();
    computeBounds();
    if (buildBuffersNow) buildBuffers();
}

void Terrain::setBiome(std::shared_ptr<Biome> biome) {
    m_biome = biome;
    if (biome && biome->materialSet) {
        setMaterialSet(biome->materialSet);
    }
}

void Terrain::generateWithBiome(std::shared_ptr<Biome> biome, int seed) {
    if (!biome) return;

    m_biome = biome;

    float worldOriginX = gridX * (m_width - 1) * m_gridSpacing;
    float worldOriginZ = gridZ * (m_depth - 1) * m_gridSpacing;

    if (biome->materialSet) {
        setMaterialSet(biome->materialSet);
    }

    for (int z = 0; z < m_depth; ++z) {
        for (int x = 0; x < m_width; ++x) {
            float worldX = worldOriginX + x * m_gridSpacing;
            float worldZ = worldOriginZ + z * m_gridSpacing;

            std::vector<BiomeBlend> biomes;
            if (dimension) {
                biomes = dimension->getBiomesAt(worldX, worldZ, noise, 64.0f);
            }
            else {
                biomes.push_back({ biome, 1.0f });
            }

            float totalHeight = 0.0f;
            float totalWeight = 0.0f;

            for (const auto& [b, weight] : biomes) {
                if (!b) continue;
                float w = std::max(0.0f, weight);
                w = pow(w, 1.1f);
                float h = calculateBiomeHeight(worldX, worldZ, b);
                totalHeight += h * w;
                totalWeight += w;
            }

            if (totalWeight > 0.0f) {
                m_heights[z * m_width + x] = totalHeight / totalWeight;
            }
        }
    }

    applyGaussianBlur(4);
    if (dimension && dimension->cavesEnabled) {
        generateCaves(seed);
    }
    else {
        clearCaves();
    }
    computeNormals();
    computeBounds();

    if (biome->materialSet) {
        setMaterialSet(biome->materialSet);
    }
}

void Terrain::clearCaves() {
    m_hasCaves = false;
    m_caveFloor.clear();
    m_caveCeil.clear();
    m_caveFloorNormals.clear();
    m_caveCeilNormals.clear();
    m_caveSkyVis.clear();
}

float Terrain::sampleUnblurredSurfaceHeight(float worldX, float worldZ) const {
    if (!dimension) {
        return calculateBiomeHeight(worldX, worldZ, m_biome);
    }
    std::vector<BiomeBlend> biomes = dimension->getBiomesAt(worldX, worldZ, noise, 64.0f);
    float totalHeight = 0.0f;
    float totalWeight = 0.0f;
    for (const auto& [b, weight] : biomes) {
        if (!b) continue;
        float w = std::max(0.0f, weight);
        w = (w > 0.0f) ? std::pow(w, 1.1f) : 0.0f;
        totalHeight += calculateBiomeHeight(worldX, worldZ, b) * w;
        totalWeight += w;
    }
    return (totalWeight > 0.0f) ? (totalHeight / totalWeight) : 0.0f;
}

void Terrain::generateCaves(int seed) {
    const size_t count = static_cast<size_t>(m_width) * static_cast<size_t>(m_depth);
    if (count == 0 || m_heights.size() != count) {
        clearCaves();
        return;
    }

    const uint64_t caveSeed = caveSplitMix64(static_cast<uint64_t>(static_cast<uint32_t>(seed)) ^ 0x517CC1B727220A95ULL);
    m_caveFloor.resize(count);
    m_caveCeil.resize(count);
    m_caveSkyVis.resize(count);

    bool anyCavity = false;
    for (int z = 0; z < m_depth; ++z) {
        const float worldZ = m_originZ + static_cast<float>(z) * m_gridSpacing;
        for (int x = 0; x < m_width; ++x) {
            const size_t idx = static_cast<size_t>(z * m_width + x);
            const float worldX = m_originX + static_cast<float>(x) * m_gridSpacing;
            const CaveSample s = evaluateCaveField(worldX, worldZ, m_heights[idx], caveSeed);
            m_caveFloor[idx] = s.floorY;
            m_caveCeil[idx] = s.ceilY;
            m_caveSkyVis[idx] = s.skyVis;
            if (s.hasCavity) anyCavity = true;
        }
    }

    if (!anyCavity) {
        clearCaves();
        return;
    }

    m_hasCaves = true;
    m_caveFloorNormals.assign(count, Vector3(0.0f, 1.0f, 0.0f));
    m_caveCeilNormals.assign(count, Vector3(0.0f, -1.0f, 0.0f));

    auto sampleAt = [&](int gx, int gz, float& outFloor, float& outCeil) {
        if (gx >= 0 && gx < m_width && gz >= 0 && gz < m_depth) {
            const size_t idx = static_cast<size_t>(gz * m_width + gx);
            outFloor = m_caveFloor[idx];
            outCeil = m_caveCeil[idx];
            return;
        }
        const float wx = m_originX + static_cast<float>(gx) * m_gridSpacing;
        const float wz = m_originZ + static_cast<float>(gz) * m_gridSpacing;
        const float surf = sampleUnblurredSurfaceHeight(wx, wz);
        const CaveSample s = evaluateCaveField(wx, wz, surf, caveSeed);
        outFloor = s.floorY;
        outCeil = s.ceilY;
    };

    const float twoStep = 2.0f * m_gridSpacing;
    for (int z = 0; z < m_depth; ++z) {
        for (int x = 0; x < m_width; ++x) {
            const size_t idx = static_cast<size_t>(z * m_width + x);
            float fL, cL, fR, cR, fD, cD, fU, cU;
            sampleAt(x - 1, z, fL, cL);
            sampleAt(x + 1, z, fR, cR);
            sampleAt(x, z - 1, fD, cD);
            sampleAt(x, z + 1, fU, cU);

            Vector3 fNorm(fL - fR, twoStep, fD - fU);
            float fLen = fNorm.length();
            m_caveFloorNormals[idx] = (fLen > 1e-6f) ? (fNorm * (1.0f / fLen)) : Vector3(0.0f, 1.0f, 0.0f);

            Vector3 cNorm(cR - cL, -twoStep, cU - cD);
            float cLen = cNorm.length();
            m_caveCeilNormals[idx] = (cLen > 1e-6f) ? (cNorm * (1.0f / cLen)) : Vector3(0.0f, -1.0f, 0.0f);
        }
    }
}

void Terrain::resolveCaveMaterialIndices(int& outRockMat, int& outGroundMat) const {
    outRockMat = 0;
    outGroundMat = 0;
    if (!m_materialSet || m_materialSet->materials.empty()) return;

    int rockIdx = -1;
    int groundIdx = -1;
    for (size_t i = 0; i < m_materialSet->materials.size(); ++i) {
        const auto& mat = m_materialSet->materials[i];
        if (!mat) continue;
        const std::string lower = toLowerAscii(mat->name);
        if (rockIdx < 0 && (lower.find("rock") != std::string::npos || lower.find("stone") != std::string::npos)) {
            rockIdx = static_cast<int>(i);
        }
        if (groundIdx < 0 && (lower.find("ground") != std::string::npos || lower.find("dirt") != std::string::npos)) {
            groundIdx = static_cast<int>(i);
        }
    }
    if (rockIdx < 0) rockIdx = (groundIdx >= 0) ? groundIdx : 0;
    if (groundIdx < 0) groundIdx = rockIdx;
    outRockMat = rockIdx;
    outGroundMat = groundIdx;
}

void Terrain::generateStructures(unsigned int seed, Engine& engine) {
    (void)engine;
    clearStructures();

    if (!m_biome || m_biome->structures.empty() || !noise) return;

    uint32_t chunkSeed = static_cast<uint32_t>(seed)
        ^ (static_cast<uint32_t>(gridX) * 73856093u)
        ^ (static_cast<uint32_t>(gridZ) * 19349663u);
    std::mt19937 rng(chunkSeed);
    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);

    std::vector<Vector3> placedPositions;
    for (const auto& structDef : m_biome->structures) {
        float spacing = std::max(structDef.spacing, 0.5f);
        float minDistSq = (spacing * 0.6f) * (spacing * 0.6f);
        int stepsX = static_cast<int>((m_width - 1) * m_gridSpacing / spacing);
        int stepsZ = static_cast<int>((m_depth - 1) * m_gridSpacing / spacing);

        if (stepsX <= 0) stepsX = 1;
        if (stepsZ <= 0) stepsZ = 1;

        for (int iz = 0; iz < stepsZ; ++iz) {
            for (int ix = 0; ix < stepsX; ++ix) {
                float offsetX = (dist01(rng) - 0.5f) * spacing * 0.3f;
                float offsetZ = (dist01(rng) - 0.5f) * spacing * 0.3f;

                float localX = (ix + 0.5f) * spacing + offsetX;
                float localZ = (iz + 0.5f) * spacing + offsetZ;

                if (localX < 0 || localX > (m_width - 1) * m_gridSpacing) continue;
                if (localZ < 0 || localZ > (m_depth - 1) * m_gridSpacing) continue;

                float worldX = m_originX + localX;
                float worldZ = m_originZ + localZ;
                if (m_hasCaves && isCaveEntranceAt(worldX, worldZ)) continue;
                float height = getHeightAt(worldX, worldZ);

                if (height < structDef.minHeight || height > structDef.maxHeight) continue;

                float hx = getHeightAt(worldX + 1.0f, worldZ);
                float hz = getHeightAt(worldX, worldZ + 1.0f);
                float dhx = hx - height;
                float dhz = hz - height;
                float slope = std::atan(std::sqrt(dhx * dhx + dhz * dhz)) * 180.0f / 3.14159f;

                if (slope < structDef.minSlope || slope > structDef.maxSlope) continue;

                float noiseVal = noise->noise(worldX * 0.1f, worldZ * 0.1f) * 0.5f + 0.5f;
                float prob = structDef.probability * structDef.density * noiseVal;

                bool tooClose = false;
                for (const auto& existingPos : placedPositions) {
                    float dx = existingPos.x - worldX;
                    float dz = existingPos.z - worldZ;
                    if (dx * dx + dz * dz < minDistSq) {
                        tooClose = true;
                        break;
                    }
                }

                if (!tooClose && dist01(rng) < prob) {
                    auto obj = std::make_shared<Object3D>(structDef.name, ObjectType::CUSTOM);
                    obj->modelPath = structDef.modelPath;
                    obj->scale = structDef.scale;
                    obj->modelScale = structDef.modelScale;
                    obj->position = Vector3(worldX, height + structDef.scale.y * 0.5f - 0.25f, worldZ) + structDef.positionOffset;
                    obj->rotation.y = dist01(rng) * 2.0f * 3.14159f;
                    obj->isStatic = true;
                    obj->color[0] = 1.0f; obj->color[1] = 1.0f; obj->color[2] = 1.0f;
                    placedPositions.push_back(obj->position);
                    objects.push_back(std::move(obj));
                }
            }
        }
    }
}

void Terrain::applyGaussianBlur(int radius) {
    std::vector<float> blurred = m_heights;
    std::vector<float> kernel(radius * 2 + 1);

    float sigma = radius / 2.0f;
    float sum = 0;

    for (int i = -radius; i <= radius; ++i) {
        float val = exp(-(i * i) / (2 * sigma * sigma));
        kernel[i + radius] = val;
        sum += val;
    }

    for (size_t i = 0; i < kernel.size(); ++i) {
        kernel[i] /= sum;
    }

    for (int z = 0; z < m_depth; ++z) {
        for (int x = radius; x < m_width - radius; ++x) {
            float sum = 0;
            for (int dx = -radius; dx <= radius; ++dx) {
                sum += m_heights[z * m_width + (x + dx)] * kernel[dx + radius];
            }
            blurred[z * m_width + x] = sum;
        }
    }

    for (int z = radius; z < m_depth - radius; ++z) {
        for (int x = 0; x < m_width; ++x) {
            float sum = 0;
            for (int dz = -radius; dz <= radius; ++dz) {
                sum += blurred[(z + dz) * m_width + x] * kernel[dz + radius];
            }
            m_heights[z * m_width + x] = sum;
        }
    }
}

void Terrain::getWorldBounds(Vector3& worldMin, Vector3& worldMax) const {
    worldMin = Vector3(m_originX + minBound.x, minBound.y, m_originZ + minBound.z);
    worldMax = Vector3(m_originX + maxBound.x, maxBound.y, m_originZ + maxBound.z);
}

void Terrain::computeBounds() {
    if (m_heights.empty()) {
        minBound = Vector3(0, 0, 0);
        maxBound = Vector3(0, 0, 0);
        return;
    }
    minBound = Vector3(INFINITY, INFINITY, INFINITY);
    maxBound = Vector3(-INFINITY, -INFINITY, -INFINITY);
    for (int z = 0; z < m_depth; ++z) {
        for (int x = 0; x < m_width; ++x) {
            const size_t idx = static_cast<size_t>(z * m_width + x);
            float wx = x * m_gridSpacing;
            float wy = m_heights[idx];
            float wz = z * m_gridSpacing;

            minBound.x = std::min(minBound.x, wx);
            minBound.y = std::min(minBound.y, wy);
            minBound.z = std::min(minBound.z, wz);

            maxBound.x = std::max(maxBound.x, wx);
            maxBound.y = std::max(maxBound.y, wy);
            maxBound.z = std::max(maxBound.z, wz);

            if (m_hasCaves && idx < m_caveFloor.size() && idx < m_caveCeil.size() &&
                (m_caveCeil[idx] - m_caveFloor[idx]) > kCaveCavityEps) {
                minBound.y = std::min(minBound.y, m_caveFloor[idx]);
            }
        }
    }
}

void Terrain::computeNormals() {
    std::fill(m_normals.begin(), m_normals.end(), Vector3(0, 0, 0));

    for (int z = 0; z < m_depth - 1; ++z) {
        for (int x = 0; x < m_width - 1; ++x) {
            int i0 = z * m_width + x;
            int i1 = z * m_width + x + 1;
            int i2 = (z + 1) * m_width + x;
            int i3 = (z + 1) * m_width + x + 1;

            Vector3 v0(x * m_gridSpacing, m_heights[i0], z * m_gridSpacing);
            Vector3 v1((x + 1) * m_gridSpacing, m_heights[i1], z * m_gridSpacing);
            Vector3 v2(x * m_gridSpacing, m_heights[i2], (z + 1) * m_gridSpacing);
            Vector3 v3((x + 1) * m_gridSpacing, m_heights[i3], (z + 1) * m_gridSpacing);

            Vector3 e1 = v1 - v0;
            Vector3 e2 = v2 - v0;
            Vector3 faceNormal = e2.cross(e1).normalized();
            m_normals[i0] += faceNormal;
            m_normals[i1] += faceNormal;
            m_normals[i2] += faceNormal;

            e1 = v3 - v1;
            e2 = v2 - v1;
            faceNormal = e2.cross(e1).normalized();
            m_normals[i1] += faceNormal;
            m_normals[i3] += faceNormal;
            m_normals[i2] += faceNormal;
        }
    }

    for (size_t i = 0; i < m_normals.size(); ++i) {
        float len = m_normals[i].length();
        if (len > 1e-6f) m_normals[i] = m_normals[i] * (1.0f / len);
    }
}

void Terrain::buildBuffers() {
    if (m_heights.empty() || m_normals.empty()) return;

    struct Vertex {
        float px, py, pz;
        float nx, ny, nz;
        float tu, tv;
        float material1;
        float material2;
        float material3;
        float skyVisibility;
    };

    const size_t cellCount = static_cast<size_t>(m_width - 1) * static_cast<size_t>(m_depth - 1);
    const size_t vertCount = static_cast<size_t>(m_width) * static_cast<size_t>(m_depth);
    const bool useCaves = m_hasCaves
        && m_caveFloor.size() == vertCount
        && m_caveCeil.size() == vertCount
        && m_caveFloorNormals.size() == vertCount
        && m_caveCeilNormals.size() == vertCount
        && m_caveSkyVis.size() == vertCount;

    int rockMat = 0;
    int groundMat = 0;
    if (useCaves) {
        resolveCaveMaterialIndices(rockMat, groundMat);
    }

    std::vector<Vertex> vertices;
    vertices.reserve(cellCount * (useCaves ? 10u : 6u));

    const float invW = 1.0f / static_cast<float>(m_width - 1);
    const float invD = 1.0f / static_cast<float>(m_depth - 1);

    auto makeSurfaceVertex = [&](int gx, int gz) -> Vertex {
        const size_t idx = static_cast<size_t>(gz * m_width + gx);
        Vertex v;
        v.px = m_originX + static_cast<float>(gx) * m_gridSpacing;
        v.py = m_heights[idx];
        v.pz = m_originZ + static_cast<float>(gz) * m_gridSpacing;
        v.nx = m_normals[idx].x;
        v.ny = m_normals[idx].y;
        v.nz = m_normals[idx].z;
        v.tu = static_cast<float>(gx) * invW * TEXTURE_SIZE;
        v.tv = static_cast<float>(gz) * invD * TEXTURE_SIZE;
        v.material1 = m_materialWeights[idx].matBL;
        v.material2 = m_materialWeights[idx].matBR;
        v.material3 = m_materialWeights[idx].matTL;
        v.skyVisibility = 1.0f;
        return v;
    };

    auto makeCaveVertex = [&](int gx, int gz, bool isCeiling) -> Vertex {
        const size_t idx = static_cast<size_t>(gz * m_width + gx);
        const Vector3& n = isCeiling ? m_caveCeilNormals[idx] : m_caveFloorNormals[idx];
        Vertex v;
        v.px = m_originX + static_cast<float>(gx) * m_gridSpacing;
        v.py = isCeiling ? m_caveCeil[idx] : m_caveFloor[idx];
        v.pz = m_originZ + static_cast<float>(gz) * m_gridSpacing;
        v.nx = n.x;
        v.ny = n.y;
        v.nz = n.z;
        v.tu = static_cast<float>(gx) * invW * TEXTURE_SIZE;
        v.tv = static_cast<float>(gz) * invD * TEXTURE_SIZE;

        int m1 = rockMat;
        int m2 = groundMat;
        float blend = isCeiling ? 0.0f : (smoothstep(0.80f, 0.96f, n.y) * 0.45f);
        if (m1 > m2) {
            std::swap(m1, m2);
            blend = 1.0f - blend;
        }
        v.material1 = static_cast<float>(m1);
        v.material2 = static_cast<float>(m2);
        v.material3 = blend;
        v.skyVisibility = isCeiling ? (m_caveSkyVis[idx] * 0.80f) : m_caveSkyVis[idx];
        return v;
    };

    auto emitTriangle = [&](int ax, int az, int bx, int bz, int cx, int cz) {
        if (!useCaves) {
            vertices.push_back(makeSurfaceVertex(ax, az));
            vertices.push_back(makeSurfaceVertex(bx, bz));
            vertices.push_back(makeSurfaceVertex(cx, cz));
            return;
        }

        const size_t ia = static_cast<size_t>(az * m_width + ax);
        const size_t ib = static_cast<size_t>(bz * m_width + bx);
        const size_t ic = static_cast<size_t>(cz * m_width + cx);

        const bool cavA = (m_caveCeil[ia] - m_caveFloor[ia]) > kCaveCavityEps;
        const bool cavB = (m_caveCeil[ib] - m_caveFloor[ib]) > kCaveCavityEps;
        const bool cavC = (m_caveCeil[ic] - m_caveFloor[ic]) > kCaveCavityEps;
        const bool anyCav = cavA || cavB || cavC;

        const bool openA = (m_heights[ia] - m_caveCeil[ia]) <= kCaveOpenEps;
        const bool openB = (m_heights[ib] - m_caveCeil[ib]) <= kCaveOpenEps;
        const bool openC = (m_heights[ic] - m_caveCeil[ic]) <= kCaveOpenEps;
        const bool allOpen = openA && openB && openC;

        if (!(anyCav && allOpen)) {
            vertices.push_back(makeSurfaceVertex(ax, az));
            vertices.push_back(makeSurfaceVertex(bx, bz));
            vertices.push_back(makeSurfaceVertex(cx, cz));
        }

        if (anyCav) {
            if (!allOpen) {
                vertices.push_back(makeCaveVertex(ax, az, true));
                vertices.push_back(makeCaveVertex(cx, cz, true));
                vertices.push_back(makeCaveVertex(bx, bz, true));
            }
            vertices.push_back(makeCaveVertex(ax, az, false));
            vertices.push_back(makeCaveVertex(bx, bz, false));
            vertices.push_back(makeCaveVertex(cx, cz, false));
        }
    };

    for (int z = 0; z < m_depth - 1; ++z) {
        for (int x = 0; x < m_width - 1; ++x) {
            emitTriangle(x, z, x + 1, z, x, z + 1);
            emitTriangle(x + 1, z, x + 1, z + 1, x, z + 1);
        }
    }

    indexCount = static_cast<unsigned int>(vertices.size());

    if (VAO) glDeleteVertexArrays(1, &VAO);
    if (VBO) glDeleteBuffers(1, &VBO);
    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(), GL_STATIC_DRAW);

    // Position
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)0);
    glEnableVertexAttribArray(0);

    // Normal
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // TexCoord
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);

    // material1
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(8 * sizeof(float)));
    glEnableVertexAttribArray(3);

    // material2
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(9 * sizeof(float)));
    glEnableVertexAttribArray(4);

    // material3
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(10 * sizeof(float)));
    glEnableVertexAttribArray(5);

    // skyVisibility
    glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)(11 * sizeof(float)));
    glEnableVertexAttribArray(6);

    glBindVertexArray(0);
}

void Terrain::draw() const {
    if (!VAO || indexCount == 0) return;
    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLES, 0, indexCount);
    glBindVertexArray(0);
}

float Terrain::getHeightAt(float worldX, float worldZ) const {
    if (m_heights.empty() || m_width == 0 || m_depth == 0) {
        return 0.0f;
    }
    float localX = worldX - m_originX;
    float localZ = worldZ - m_originZ;

    float maxX = (m_width - 1) * m_gridSpacing;
    float maxZ = (m_depth - 1) * m_gridSpacing;

    if (localX < -0.01f || localX > maxX + 0.01f || localZ < -0.01f || localZ > maxZ + 0.01f) {
        return 0.0f;
    }

    localX = std::max(0.0f, std::min(localX, maxX));
    localZ = std::max(0.0f, std::min(localZ, maxZ));

    float fx = localX / m_gridSpacing;
    float fz = localZ / m_gridSpacing;

    int x0 = static_cast<int>(floor(fx));
    int z0 = static_cast<int>(floor(fz));
    int x1 = std::min(x0 + 1, m_width - 1);
    int z1 = std::min(z0 + 1, m_depth - 1);
    x0 = std::max(0, x0);
    z0 = std::max(0, z0);

    float h00 = m_heights[z0 * m_width + x0];
    float h10 = m_heights[z0 * m_width + x1];
    float h01 = m_heights[z1 * m_width + x0];
    float h11 = m_heights[z1 * m_width + x1];

    float tx = fx - static_cast<float>(x0);
    float tz = fz - static_cast<float>(z0);

    float h0 = h00 * (1.0f - tx) + h10 * tx;
    float h1 = h01 * (1.0f - tx) + h11 * tx;
    return h0 * (1.0f - tz) + h1 * tz;
}

float Terrain::getWorldHeightAt(float worldX, float worldZ) const {
    return getHeightAt(worldX, worldZ);
}

CaveColumn Terrain::sampleCaveColumn(float worldX, float worldZ) const {
    CaveColumn col;
    if (m_heights.empty() || m_width < 2 || m_depth < 2) {
        return col;
    }

    float localX = worldX - m_originX;
    float localZ = worldZ - m_originZ;
    const float maxX = static_cast<float>(m_width - 1) * m_gridSpacing;
    const float maxZ = static_cast<float>(m_depth - 1) * m_gridSpacing;
    if (localX < -0.01f || localX > maxX + 0.01f || localZ < -0.01f || localZ > maxZ + 0.01f) {
        return col;
    }

    localX = std::clamp(localX, 0.0f, maxX);
    localZ = std::clamp(localZ, 0.0f, maxZ);

    const float fx = localX / m_gridSpacing;
    const float fz = localZ / m_gridSpacing;
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, m_width - 1);
    const int z0 = std::clamp(static_cast<int>(std::floor(fz)), 0, m_depth - 1);
    const int x1 = std::min(x0 + 1, m_width - 1);
    const int z1 = std::min(z0 + 1, m_depth - 1);
    const float tx = fx - static_cast<float>(x0);
    const float tz = fz - static_cast<float>(z0);

    const size_t i00 = static_cast<size_t>(z0 * m_width + x0);
    const size_t i10 = static_cast<size_t>(z0 * m_width + x1);
    const size_t i01 = static_cast<size_t>(z1 * m_width + x0);
    const size_t i11 = static_cast<size_t>(z1 * m_width + x1);

    auto bilerp = [&](const std::vector<float>& grid) -> float {
        const float a = grid[i00] + (grid[i10] - grid[i00]) * tx;
        const float b = grid[i01] + (grid[i11] - grid[i01]) * tx;
        return a + (b - a) * tz;
    };

    col.valid = true;
    col.surfaceY = bilerp(m_heights);

    if (!m_hasCaves || m_caveFloor.size() != m_heights.size() || m_caveCeil.size() != m_heights.size()) {
        col.hasCave = false;
        col.isOpen = false;
        col.caveFloor = col.surfaceY;
        col.caveCeil = col.surfaceY;
        return col;
    }

    const float floorY = bilerp(m_caveFloor);
    const float ceilY = std::min(bilerp(m_caveCeil), col.surfaceY);
    col.caveFloor = std::min(floorY, ceilY);
    col.caveCeil = ceilY;
    col.hasCave = (col.caveCeil - col.caveFloor) > 0.25f;
    col.isOpen = col.hasCave && ((col.surfaceY - col.caveCeil) <= 0.20f);
    return col;
}

float Terrain::getFloorHeightAt(float worldX, float worldZ, float refY) const {
    const CaveColumn col = sampleCaveColumn(worldX, worldZ);
    if (!col.valid) return 0.0f;
    if (col.hasCave && (col.isOpen || refY < col.caveCeil + 0.25f)) {
        return col.caveFloor;
    }
    return col.surfaceY;
}

bool Terrain::isCaveEntranceAt(float worldX, float worldZ) const {
    if (!m_hasCaves || m_caveFloor.size() != m_heights.size() || m_caveCeil.size() != m_heights.size()) {
        return false;
    }
    const float localX = worldX - m_originX;
    const float localZ = worldZ - m_originZ;
    const int cx = static_cast<int>(std::round(localX / m_gridSpacing));
    const int cz = static_cast<int>(std::round(localZ / m_gridSpacing));
    for (int dz = -2; dz <= 2; ++dz) {
        const int gz = cz + dz;
        if (gz < 0 || gz >= m_depth) continue;
        for (int dx = -2; dx <= 2; ++dx) {
            const int gx = cx + dx;
            if (gx < 0 || gx >= m_width) continue;
            const size_t idx = static_cast<size_t>(gz * m_width + gx);
            if ((m_caveCeil[idx] - m_caveFloor[idx]) > 0.15f &&
                (m_heights[idx] - m_caveCeil[idx]) < 0.85f) {
                return true;
            }
        }
    }
    return false;
}

void Terrain::debugMaterials() {
    if (!m_materialSet) {
        std::cout << "Chunk (" << gridX << "," << gridZ << ") - NO MATERIAL SET!" << std::endl;
        return;
    }
    std::cout << "Chunk (" << gridX << "," << gridZ << ") - Biome: "
        << (m_biome ? m_biome->name : "NULL") << std::endl;
    std::cout << "  MaterialSet: " << m_materialSet->name << " with "
        << m_materialSet->materials.size() << " materials:" << std::endl;

    for (size_t i = 0; i < m_materialSet->materials.size(); ++i) {
        auto& mat = m_materialSet->materials[i];
        std::cout << "    [" << i << "] " << mat->name
            << " height [" << mat->minHeight << ", " << mat->maxHeight << "]" << std::endl;
    }
    std::cout << "  Sample heights:" << std::endl;
    for (int z = 0; z < m_depth; z += m_depth / 4) {
        for (int x = 0; x < m_width; x += m_width / 4) {
            int idx = z * m_width + x;
            float h = m_heights[idx];
            int matIdx = m_materialSet->getMaterialIndexAtHeight(h);
            std::cout << "    (" << x << "," << z << ") h=" << h << " -> mat[" << matIdx << "]" << std::endl;
        }
    }
}
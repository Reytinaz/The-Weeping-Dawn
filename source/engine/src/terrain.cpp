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
constexpr float kCaveBedrockY = -96.0f;
constexpr float kMinRoofCover = 4.2f;
constexpr float kPi = 3.14159265358979323846f;
constexpr double kCaveSystemCell = 120.0;
constexpr float kCaveSmoothK = 1.35f;
constexpr float kCaveChunkPad = 10.0f;
constexpr float kCaveColPad = 4.5f;
constexpr float kCaveEvalPad = 4.1f;
constexpr float kCaveLipBevel = 1.40f;
constexpr float kLipFadeStart = 0.90f;
constexpr float kLipFadeEnd = 2.60f;
constexpr float kOpenCornerSurfPad = 3.70f;

constexpr int kSurfBlurRadius = 5;

bool isMountainBiomePtr(const Biome* biome) {
    if (!biome) return false;
    if (biome->noiseParams.noiseType == BiomeNoiseParams::RIDGED) return true;
    const std::string& n = biome->name;
    if (n.size() != 9) return false;
    const char* target = "mountains";
    for (size_t i = 0; i < 9; ++i) {
        if (static_cast<char>(std::tolower(static_cast<unsigned char>(n[i]))) != target[i]) {
            return false;
        }
    }
    return true;
}

bool hasLegacyMountainMaterials(const Biome* biome) {
    if (!isMountainBiomePtr(biome) || !biome->materialSet || biome->materialSet->materials.size() < 3) {
        return false;
    }
    const auto& mats = biome->materialSet->materials;
    if (!mats[0] || !mats[2]) return false;
    return (mats[0]->maxHeight <= 0.0f && mats[2]->maxHeight <= 55.0f);
}

float computeMountainHeight(float worldX, float worldZ, const PerlinNoise& n,
    const BiomeNoiseParams& params, float biomeWeight) {
    // Low-frequency domain warp creates sweeping curved alpine ridges and valleys.
    const float warpX = n.noise(worldX * 0.0040f + 13.7f, worldZ * 0.0040f - 8.3f) * 34.0f;
    const float warpZ = n.noise(worldX * 0.0040f - 29.4f, worldZ * 0.0040f + 41.2f) * 34.0f;
    const float wx = worldX + warpX;
    const float wz = worldZ + warpZ;

    // Stage 1: broad gentle rolling foothills (slow gradual climb from plains level).
    float fSum = 0.0f;
    float fAmp = 1.0f;
    float fMax = 0.0f;
    float fFreq = 0.0040f;
    for (int i = 0; i < 3; ++i) {
        fSum += n.noise(wx * fFreq, wz * fFreq) * fAmp;
        fMax += fAmp;
        fAmp *= 0.46f;
        fFreq *= 2.05f;
    }
    const float foot01 = std::clamp((fSum / std::max(fMax, 1e-5f)) * 0.5f + 0.5f, 0.0f, 1.0f);
    const float foothillH = std::pow(foot01, 1.25f) * 26.0f;

    // Stage 2: large massif envelope keeps outer skirts low and clusters high peaks in range cores.
    float mSum = n.noise(wx * 0.0026f - 41.0f, wz * 0.0026f + 17.0f) * 0.68f
        + n.noise(wx * 0.0052f + 19.0f, wz * 0.0052f - 53.0f) * 0.32f;
    const float massif01 = std::clamp(mSum * 0.5f + 0.5f, 0.0f, 1.0f);
    const float massif = smoothstep(0.18f, 0.72f, massif01);

    // Stage 3: weighted ridged multifractal alpine peaks with smooth rounded crests.
    const float baseFreq = (params.baseFreq > 0.002f && params.baseFreq < 0.025f) ? params.baseFreq : 0.0072f;
    const int octaves = std::clamp(params.octaves, 4, 6);
    float ridgeSum = 0.0f;
    float ridgeNormMax = 0.0f;
    float amp = 1.0f;
    float freq = baseFreq;
    float weight = 1.0f;
    for (int i = 0; i < octaves; ++i) {
        const float raw = n.noise(wx * freq + static_cast<float>(i) * 19.3f,
                                  wz * freq - static_cast<float>(i) * 13.7f);
        // Smooth-crested ridge eliminates razor vertex spikes while keeping crisp alpine aretes.
        float r = std::clamp(1.0f - std::sqrt(raw * raw + 0.010f), 0.0f, 1.0f);
        const float signal = (r * r) * weight;
        ridgeSum += signal * amp;
        ridgeNormMax += amp;
        weight = std::clamp(r * 1.65f, 0.25f, 1.0f);
        amp *= 0.48f;
        freq *= 2.04f;
    }
    const float ridgeRaw = std::clamp(ridgeSum / std::max(ridgeNormMax, 1e-5f), 0.0f, 1.0f);
    const float ridge01 = std::clamp((ridgeRaw - 0.14f) / 0.56f, 0.0f, 1.0f);
    // Slow-start curve: gentle flanks curving smoothly upward into towering summits.
    const float peakCurve = smoothstep(0.0f, 1.0f, ridge01) * (0.20f + 0.80f * ridge01);

    // Gate tall peaks softly by biome weight so borders always begin as slow foothills.
    const float peakGate = smoothstep(0.32f, 0.96f, biomeWeight);
    // Boost legacy mountain worlds saved with lower amplitude (~92) so peaks stay towering everywhere.
    const float peakAmp = (params.amplitude > 120.0f)
        ? params.amplitude
        : ((params.amplitude > 60.0f) ? (params.amplitude * 1.75f) : 165.0f);

    // Stage 4: subtle rocky slope relief concentrated high on mountain sides.
    const float detail = (n.noise(wx * 0.020f + 7.1f, wz * 0.020f - 4.9f) * 0.65f
        + n.noise(wx * 0.040f - 3.3f, wz * 0.040f + 9.2f) * 0.35f) * 3.2f;

    return -1.0f + foothillH + peakCurve * peakAmp * massif * peakGate
        + detail * (0.12f + 0.88f * massif * peakGate);
}

float calculateBiomeHeightWithWeight(float worldX, float worldZ, std::shared_ptr<Biome> biome,
    const PerlinNoise* noise, float biomeWeight) {
    if (!biome || !noise) return 0.0f;
    const auto& params = biome->noiseParams;

    if (isMountainBiomePtr(biome.get())) {
        return computeMountainHeight(worldX, worldZ, *noise, params, biomeWeight);
    }

    const float nx = worldX * params.baseFreq;
    const float nz = worldZ * params.baseFreq;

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

    if (maxAmp > 0.0f) y /= maxAmp;

    const float t = std::clamp((y + 1.0f) * 0.5f, 0.0f, 1.0f);
    const float redist = std::clamp(params.redistribution, 0.25f, 4.0f);
    y = std::pow(t, redist) * 2.0f - 1.0f;

    return y * params.amplitude;
}

int64_t floorDiv2(int64_t v) {
    return (v >= 0) ? (v / 2) : -((-v + 1) / 2);
}

float smoothMin(float a, float b, float k) {
    if (k <= 1e-6f) return std::min(a, b);
    const float h = std::max(k - std::abs(a - b), 0.0f) / k;
    return std::min(a, b) - h * h * k * 0.25f;
}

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

uint64_t makeCaveSeedBase(int seed) {
    return caveSplitMix64(static_cast<uint64_t>(static_cast<uint32_t>(seed)) ^ 0x517CC1B727220A95ULL);
}

float resolveBiomeCaveSpawnChance(const Biome* biome) {
    if (!biome) return 0.22f;
    if (biome->caveSpawnChance >= 0.0f) {
        return std::clamp(biome->caveSpawnChance, 0.0f, 1.0f);
    }
    if (isMountainBiomePtr(biome)) {
        return 0.05f;
    }
    std::string lower;
    lower.reserve(biome->name.size());
    for (char c : biome->name) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (lower.find("plain") != std::string::npos || lower.find("meadow") != std::string::npos ||
        lower.find("grass") != std::string::npos) {
        return 0.28f;
    }
    if (lower.find("forest") != std::string::npos || lower.find("wood") != std::string::npos ||
        lower.find("taiga") != std::string::npos || lower.find("jungle") != std::string::npos) {
        return 0.24f;
    }
    if (lower.find("desert") != std::string::npos || lower.find("dune") != std::string::npos ||
        lower.find("badland") != std::string::npos || lower.find("canyon") != std::string::npos) {
        return 0.18f;
    }
    if (lower.find("swamp") != std::string::npos || lower.find("marsh") != std::string::npos ||
        lower.find("tundra") != std::string::npos || lower.find("snow") != std::string::npos) {
        return 0.16f;
    }
    return 0.22f;
}

CaveCapsule makeCapsule(const Vector3& a, const Vector3& b, float ra, float rb, bool isPit, bool isEntrance = false) {
    CaveCapsule c;
    c.a = a;
    c.b = b;
    c.ra = ra;
    c.rb = rb;
    const float maxR = std::max(ra, rb);
    c.minB = Vector3(std::min(a.x, b.x) - maxR, std::min(a.y, b.y) - maxR, std::min(a.z, b.z) - maxR);
    c.maxB = Vector3(std::max(a.x, b.x) + maxR, std::max(a.y, b.y) + maxR, std::max(a.z, b.z) + maxR);
    c.isPit = isPit;
    c.isEntrance = isEntrance;
    return c;
}

template <typename SurfFn, typename ChanceFn>
void collectCaveCapsules(double chunkMinX, double chunkMinZ, double chunkMaxX, double chunkMaxZ,
    uint64_t seedBase, SurfFn&& sampleSurf, ChanceFn&& sampleCaveChance,
    std::vector<CaveCapsule>& outCapsules, std::vector<CaveEntranceInfo>& outEntrances,
    float& outMinY, float& outMaxY) {
    outCapsules.clear();
    outEntrances.clear();
    outMinY = 0.0f;
    outMaxY = 0.0f;

    constexpr double kSearchReach = 155.0;
    const int64_t cxMin = static_cast<int64_t>(std::floor((chunkMinX - kSearchReach) / kCaveSystemCell));
    const int64_t cxMax = static_cast<int64_t>(std::floor((chunkMaxX + kSearchReach) / kCaveSystemCell));
    const int64_t czMin = static_cast<int64_t>(std::floor((chunkMinZ - kSearchReach) / kCaveSystemCell));
    const int64_t czMax = static_cast<int64_t>(std::floor((chunkMaxZ + kSearchReach) / kCaveSystemCell));

    const float qMinX = static_cast<float>(chunkMinX) - kCaveChunkPad;
    const float qMaxX = static_cast<float>(chunkMaxX) + kCaveChunkPad;
    const float qMinZ = static_cast<float>(chunkMinZ) - kCaveChunkPad;
    const float qMaxZ = static_cast<float>(chunkMaxZ) + kCaveChunkPad;

    bool anyAdded = false;
    std::vector<CaveCapsule> sysCaps;
    sysCaps.reserve(80);

    for (int64_t cz = czMin; cz <= czMax; ++cz) {
        for (int64_t cx = cxMin; cx <= cxMax; ++cx) {
            const uint64_t h0 = caveHash2D(cx, cz, seedBase);
            const float roll = caveHashFloat(h0);

            uint64_t rngState = caveSplitMix64(h0 ^ 0xA4093822299F31D0ULL);
            auto nextRand01 = [&rngState]() -> float {
                rngState = caveSplitMix64(rngState);
                return caveHashFloat(rngState);
            };

            const double mouthX = (static_cast<double>(cx) + 0.22 + 0.56 * static_cast<double>(nextRand01())) * kCaveSystemCell;
            const double mouthZ = (static_cast<double>(cz) + 0.22 + 0.56 * static_cast<double>(nextRand01())) * kCaveSystemCell;
            if (std::hypot(mouthX, mouthZ) < 36.0) continue;

            if (mouthX + kSearchReach < static_cast<double>(qMinX) ||
                mouthX - kSearchReach > static_cast<double>(qMaxX) ||
                mouthZ + kSearchReach < static_cast<double>(qMinZ) ||
                mouthZ - kSearchReach > static_cast<double>(qMaxZ)) {
                continue;
            }

            const float mx = static_cast<float>(mouthX);
            const float mz = static_cast<float>(mouthZ);
            const float spawnChance = std::clamp(sampleCaveChance(mx, mz), 0.0f, 1.0f);
            if (roll >= spawnChance) continue;

            sysCaps.clear();
            const float mouthSurfY = sampleSurf(mx, mz);

            // Probe surrounding terrain slope to pick natural entrance orientations (especially hillside drifts).
            float minH = mouthSurfY;
            float maxH = mouthSurfY;
            float bestUpYaw = nextRand01() * 2.0f * kPi;
            for (int si = 0; si < 8; ++si) {
                const float ang = static_cast<float>(si) * (0.25f * kPi);
                const float sh = sampleSurf(mx + std::cos(ang) * 11.0f, mz + std::sin(ang) * 11.0f);
                if (sh < minH) minH = sh;
                if (sh > maxH) {
                    maxH = sh;
                    bestUpYaw = ang;
                }
            }
            const float slopeDiff = maxH - minH;

            // Choose cave entrance style:
            // 0 = sloped walk-in grotto, 1 = terraced sinkhole bowl, 2 = vertical pit shaft, 3 = hillside drift
            const float styleRoll = nextRand01();
            int style = 0;
            if (slopeDiff >= 3.2f) {
                if (styleRoll < 0.62f) style = 3;
                else if (styleRoll < 0.80f) style = 0;
                else if (styleRoll < 0.92f) style = 1;
                else style = 2;
            }
            else {
                if (styleRoll < 0.36f) style = 0;
                else if (styleRoll < 0.60f) style = 1;
                else if (styleRoll < 0.84f) style = 2;
                else style = 3;
            }

            Vector3 hubCenter(mx, mouthSurfY - 14.0f, mz);
            float hubR = 5.4f;
            float mouthRadius = 5.2f;
            Vector3 mouthPos(mx, mouthSurfY, mz);

            if (style == 0) {
                // Style 0: Sloped walk-in archway grotto descending smoothly into a curved hub.
                const float yaw = bestUpYaw + (nextRand01() - 0.5f) * 1.1f;
                const float dx = std::cos(yaw);
                const float dz = std::sin(yaw);
                const float mouthR = 4.6f + 1.0f * nextRand01();
                const float midR = mouthR * 0.92f;
                const float tunnelR = 3.9f + 0.6f * nextRand01();
                hubR = tunnelR * 1.28f;
                mouthRadius = mouthR;

                const Vector3 openAirTop(mx - dx * 2.5f, mouthSurfY + 4.8f, mz - dz * 2.5f);
                const Vector3 rampStart(mx, mouthSurfY + 0.6f, mz);
                const Vector3 rampMid(mx + dx * 10.5f, mouthSurfY - 4.4f - 1.2f * nextRand01(), mz + dz * 10.5f);
                const float hEndX = mx + dx * 20.5f;
                const float hEndZ = mz + dz * 20.5f;
                const float endSurf = sampleSurf(hEndX, hEndZ);
                float endY = std::min(mouthSurfY - 10.5f - 2.5f * nextRand01(), endSurf - (hubR + kMinRoofCover));
                endY = std::max(endY, kCaveBedrockY + 12.0f);
                hubCenter = Vector3(hEndX, endY, hEndZ);

                sysCaps.push_back(makeCapsule(openAirTop, rampStart, mouthR * 1.08f, mouthR, true, true));
                sysCaps.push_back(makeCapsule(rampStart, rampMid, mouthR, midR, false, true));
                sysCaps.push_back(makeCapsule(rampMid, hubCenter, midR, hubR, false, true));
                sysCaps.push_back(makeCapsule(hubCenter, hubCenter, hubR, hubR, false, false));
            }
            else if (style == 1) {
                // Style 1: Wide terraced / curving bowl sinkhole descending along a sweeping spiral ledge.
                const float rimR = 5.8f + 1.2f * nextRand01();
                const float midR = rimR * 0.78f;
                const float turnSign = (nextRand01() < 0.5f) ? 1.0f : -1.0f;
                const float az0 = nextRand01() * 2.0f * kPi;
                const float az1 = az0 + turnSign * (0.95f + 0.45f * nextRand01());
                const float az2 = az1 + turnSign * (0.85f + 0.45f * nextRand01());
                hubR = std::max(4.8f, rimR * 0.85f);
                mouthRadius = rimR;

                const Vector3 bowlTop(mx, mouthSurfY + 5.8f, mz);
                const Vector3 bowlBase(mx, mouthSurfY - 1.2f, mz);
                const Vector3 step1(mx + std::cos(az0) * 5.2f, mouthSurfY - 5.2f, mz + std::sin(az0) * 5.2f);
                const Vector3 step2(step1.x + std::cos(az1) * 7.5f, mouthSurfY - 9.8f, step1.z + std::sin(az1) * 7.5f);
                const float hx = step2.x + std::cos(az2) * 6.8f;
                const float hz = step2.z + std::sin(az2) * 6.8f;
                const float hubSurf = sampleSurf(hx, hz);
                float hy = std::min(mouthSurfY - 14.5f - 2.5f * nextRand01(), hubSurf - (hubR + kMinRoofCover));
                hy = std::max(hy, kCaveBedrockY + 12.0f);
                hubCenter = Vector3(hx, hy, hz);

                sysCaps.push_back(makeCapsule(bowlTop, bowlBase, rimR * 1.12f, rimR * 0.96f, true, true));
                sysCaps.push_back(makeCapsule(bowlBase, step1, rimR * 0.96f, midR, true, true));
                sysCaps.push_back(makeCapsule(step1, step2, midR, midR * 0.88f, false, true));
                sysCaps.push_back(makeCapsule(step2, hubCenter, midR * 0.88f, hubR, false, true));
                sysCaps.push_back(makeCapsule(hubCenter, hubCenter, hubR, hubR, false, false));
            }
            else if (style == 2) {
                // Style 2: Classic circular vertical pit shaft with a smoothly flared funnel rim.
                const float pitR = 4.4f + 1.0f * nextRand01();
                const float pitDrop = 16.0f + 6.0f * nextRand01();
                const float shaftAz = nextRand01() * 2.0f * kPi;
                const float tiltDist = 1.8f + 2.8f * nextRand01();
                const float hubX = mx + std::cos(shaftAz) * tiltDist;
                const float hubZ = mz + std::sin(shaftAz) * tiltDist;
                const float hubSurfY = sampleSurf(hubX, hubZ);
                hubR = pitR * 1.18f;
                mouthRadius = pitR * 1.14f;
                float hubY = std::max(mouthSurfY - pitDrop, kCaveBedrockY + 12.0f);
                hubY = std::min(hubY, hubSurfY - (hubR + kMinRoofCover));

                const Vector3 pitTop(mx, mouthSurfY + 6.2f, mz);
                const Vector3 pitCollarEnd(mx, mouthSurfY - 1.8f, mz);
                hubCenter = Vector3(hubX, hubY, hubZ);
                const Vector3 shaftMid(
                    mx + (hubX - mx) * 0.45f,
                    pitCollarEnd.y + (hubCenter.y - pitCollarEnd.y) * 0.50f,
                    mz + (hubZ - mz) * 0.45f
                );

                sysCaps.push_back(makeCapsule(pitTop, pitCollarEnd, pitR * 1.18f, pitR, true, true));
                sysCaps.push_back(makeCapsule(pitCollarEnd, shaftMid, pitR, pitR * 0.96f, true, true));
                sysCaps.push_back(makeCapsule(shaftMid, hubCenter, pitR * 0.96f, hubR, true, true));
                sysCaps.push_back(makeCapsule(hubCenter, hubCenter, hubR, hubR, false, false));
            }
            else {
                // Style 3: Nearly horizontal hillside / slope drift carving straight under rising terrain.
                const float yaw = bestUpYaw + (nextRand01() - 0.5f) * 0.55f;
                const float dx = std::cos(yaw);
                const float dz = std::sin(yaw);
                const float archR = 4.2f + 0.9f * nextRand01();
                const float tunnelR = archR * 0.92f;
                hubR = tunnelR * 1.26f;
                mouthRadius = archR;

                const Vector3 outerCut(mx - dx * 3.8f, mouthSurfY + 2.8f, mz - dz * 3.8f);
                const Vector3 portalPt(mx + dx * 2.0f, mouthSurfY + 0.4f, mz + dz * 2.0f);
                const float m1X = mx + dx * 12.0f;
                const float m1Z = mz + dz * 12.0f;
                const float m1Surf = sampleSurf(m1X, m1Z);
                const float m1Y = std::min(mouthSurfY - 1.8f, m1Surf - (tunnelR + 2.4f));
                const Vector3 driftMid(m1X, m1Y, m1Z);

                const float hx = mx + dx * 23.0f;
                const float hz = mz + dz * 23.0f;
                const float hubSurf = sampleSurf(hx, hz);
                float hy = std::min(m1Y - 4.8f - 1.5f * nextRand01(), hubSurf - (hubR + kMinRoofCover));
                hy = std::max(hy, kCaveBedrockY + 12.0f);
                hubCenter = Vector3(hx, hy, hz);

                sysCaps.push_back(makeCapsule(outerCut, portalPt, archR * 1.12f, archR, true, true));
                sysCaps.push_back(makeCapsule(portalPt, driftMid, archR, tunnelR, false, true));
                sysCaps.push_back(makeCapsule(driftMid, hubCenter, tunnelR, hubR, false, true));
                sysCaps.push_back(makeCapsule(hubCenter, hubCenter, hubR, hubR, false, false));
            }

            // 2. Branch out in multiple distinct directions as smooth round cylindrical tunnels.
            auto walkBranch = [&](Vector3 startPos, float startYaw, float startPitch, float baseR,
                int numSteps, bool allowFork, float forkTurnDir) {
                Vector3 cur = startPos;
                float yaw = startYaw;
                float pitch = startPitch;
                float yawVel = 0.0f;
                float curR = baseR;

                for (int s = 0; s < numSteps; ++s) {
                    yawVel = yawVel * 0.60f + (nextRand01() - 0.5f) * 0.42f;
                    yaw += yawVel;
                    pitch = std::clamp(pitch + (nextRand01() - 0.54f) * 0.18f, -0.40f, 0.24f);

                    const float cosP = std::cos(pitch);
                    const Vector3 dir(std::cos(yaw) * cosP, std::sin(pitch), std::sin(yaw) * cosP);
                    const float stepLen = 6.5f + 2.0f * nextRand01();
                    float nextR = std::clamp(baseR + (nextRand01() - 0.5f) * 0.65f, 3.3f, 5.2f);
                    if (s == 4 || s == 9) {
                        if (nextRand01() < 0.45f) {
                            nextR = baseR * 1.42f;
                        }
                    }

                    Vector3 nxt = cur + dir * stepLen;
                    const float localSurf = sampleSurf(nxt.x, nxt.z);
                    const float maxSafeY = localSurf - (nextR + kMinRoofCover);
                    if (nxt.y > maxSafeY) {
                        nxt.y = maxSafeY;
                        pitch = std::min(pitch, -0.14f);
                    }
                    const float minSafeY = kCaveBedrockY + nextR + 3.0f;
                    if (nxt.y < minSafeY) {
                        nxt.y = minSafeY;
                        pitch = std::max(pitch, 0.12f);
                    }

                    sysCaps.push_back(makeCapsule(cur, nxt, curR, nextR, false, false));

                    if (allowFork && s == (2 + static_cast<int>(nextRand01() * 3.0f))) {
                        const float sideYaw = yaw + forkTurnDir * (0.95f + 0.45f * nextRand01());
                        const float sidePitch = std::clamp(pitch - 0.05f + (nextRand01() - 0.5f) * 0.16f, -0.35f, 0.18f);
                        const float sideR = std::max(3.2f, baseR * 0.86f);
                        const int sideSteps = 5 + static_cast<int>(nextRand01() * 4.0f);

                        Vector3 sCur = nxt;
                        float sy = sideYaw;
                        float sp = sidePitch;
                        float syVel = 0.0f;
                        float scR = nextR * 0.90f;
                        for (int k = 0; k < sideSteps; ++k) {
                            syVel = syVel * 0.58f + (nextRand01() - 0.5f) * 0.40f;
                            sy += syVel;
                            sp = std::clamp(sp + (nextRand01() - 0.52f) * 0.16f, -0.38f, 0.22f);
                            const float scP = std::cos(sp);
                            const Vector3 sDir(std::cos(sy) * scP, std::sin(sp), std::sin(sy) * scP);
                            const float sLen = 6.2f + 1.8f * nextRand01();
                            const float snR = std::clamp(sideR + (nextRand01() - 0.5f) * 0.45f, 3.1f, 4.5f);
                            Vector3 sNxt = sCur + sDir * sLen;
                            const float sSurf = sampleSurf(sNxt.x, sNxt.z);
                            const float sMaxY = sSurf - (snR + kMinRoofCover);
                            if (sNxt.y > sMaxY) {
                                sNxt.y = sMaxY;
                                sp = std::min(sp, -0.14f);
                            }
                            const float sMinY = kCaveBedrockY + snR + 3.0f;
                            if (sNxt.y < sMinY) {
                                sNxt.y = sMinY;
                                sp = std::max(sp, 0.12f);
                            }
                            sysCaps.push_back(makeCapsule(sCur, sNxt, scR, snR, false, false));
                            sCur = sNxt;
                            scR = snR;
                        }
                    }

                    cur = nxt;
                    curR = nextR;
                }
            };

            const int branchCount = (nextRand01() < 0.52f) ? 4 : 3;
            const float baseYaw = nextRand01() * 2.0f * kPi;
            const float yawStep = (2.0f * kPi) / static_cast<float>(branchCount);
            for (int bi = 0; bi < branchCount; ++bi) {
                const float bYaw = baseYaw + static_cast<float>(bi) * yawStep + (nextRand01() - 0.5f) * 0.42f;
                const float bPitch = -0.05f - 0.24f * nextRand01();
                const float bRadius = 3.7f + 0.75f * nextRand01();
                const int bSteps = 9 + static_cast<int>(nextRand01() * 6.0f);
                const float forkSide = (bi % 2 == 0) ? 1.0f : -1.0f;
                walkBranch(hubCenter, bYaw, bPitch, bRadius, bSteps, bi < 2, forkSide);
            }

            bool sysTouchesChunk = false;
            for (const auto& cap : sysCaps) {
                if (cap.maxB.x < qMinX || cap.minB.x > qMaxX ||
                    cap.maxB.z < qMinZ || cap.minB.z > qMaxZ) {
                    continue;
                }
                sysTouchesChunk = true;
                if (!anyAdded) {
                    outMinY = cap.minB.y;
                    outMaxY = cap.maxB.y;
                    anyAdded = true;
                }
                else {
                    outMinY = std::min(outMinY, cap.minB.y);
                    outMaxY = std::max(outMaxY, cap.maxB.y);
                }
                outCapsules.push_back(cap);
            }

            if (sysTouchesChunk ||
                (mouthPos.x >= qMinX - 24.0f && mouthPos.x <= qMaxX + 24.0f &&
                 mouthPos.z >= qMinZ - 24.0f && mouthPos.z <= qMaxZ + 24.0f)) {
                CaveEntranceInfo info;
                info.mouthPos = mouthPos;
                info.mouthRadius = mouthRadius;
                info.rimHeight = mouthSurfY;
                info.style = style;
                outEntrances.push_back(info);
            }
        }
    }
}

float evalCapsuleDistance(const Vector3& p, const CaveCapsule& c) {
    const float abx = c.b.x - c.a.x;
    const float aby = c.b.y - c.a.y;
    const float abz = c.b.z - c.a.z;
    const float abLenSq = abx * abx + aby * aby + abz * abz;
    float h = 0.0f;
    if (abLenSq > 1e-8f) {
        const float apx = p.x - c.a.x;
        const float apy = p.y - c.a.y;
        const float apz = p.z - c.a.z;
        h = std::clamp((apx * abx + apy * aby + apz * abz) / abLenSq, 0.0f, 1.0f);
    }
    const float dx = p.x - (c.a.x + abx * h);
    const float dy = p.y - (c.a.y + aby * h);
    const float dz = p.z - (c.a.z + abz * h);
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const float r = c.ra + (c.rb - c.ra) * h;
    return dist - r;
}

float evalCapsulesAirSdf(const Vector3& p, const std::vector<CaveCapsule>& caps, float surfY, bool withNoise) {
    if (caps.empty()) return 1e5f;
    float d1 = 1e5f;
    float d2 = 1e5f;
    for (const auto& c : caps) {
        if (p.x < c.minB.x - kCaveEvalPad || p.x > c.maxB.x + kCaveEvalPad ||
            p.y < c.minB.y - kCaveEvalPad || p.y > c.maxB.y + kCaveEvalPad ||
            p.z < c.minB.z - kCaveEvalPad || p.z > c.maxB.z + kCaveEvalPad) {
            continue;
        }
        const float d = evalCapsuleDistance(p, c);
        if (d < d1) {
            d2 = d1;
            d1 = d;
        }
        else if (d < d2) {
            d2 = d;
        }
    }
    float dCave = (d2 < 1e4f) ? smoothMin(d1, d2, kCaveSmoothK) : d1;
    // Keep entrance rims clean & smooth; rock wall micro-relief fades in deeper underground.
    if (withNoise && dCave < 2.2f) {
        const float depth = surfY - p.y;
        const float noiseGate = smoothstep(3.8f, 8.2f, depth) * smoothstep(2.2f, 1.3f, dCave);
        if (noiseGate > 0.001f) {
            const float rockTex =
                (std::sin(p.x * 0.58f + std::cos(p.z * 0.51f)) * std::cos(p.y * 0.63f + p.x * 0.29f)
               + 0.45f * std::sin(p.z * 1.07f - p.y * 0.88f + std::sin(p.x * 0.83f))) * 0.10f;
            dCave += rockTex * noiseGate;
        }
    }
    return dCave;
}

// Combines surface half-space and cave air SDF with a smooth rounded lip bevel near openings,
// while collapsing bit-for-bit to exact dSurf once dCave >= kLipFadeEnd (zero cracks at skipped-quad seams).
float combineSolidSdfExact(float dSurf, float dCave) {
    if (dCave >= kLipFadeEnd) {
        return std::min(dSurf, dCave);
    }
    const float kEff = kCaveLipBevel * (1.0f - smoothstep(kLipFadeStart, kLipFadeEnd, dCave));
    if (kEff <= 1e-4f) {
        return std::min(dSurf, dCave);
    }
    return smoothMin(dSurf, dCave, kEff);
}

// Paul Bourke Marching Cubes edge bitmasks (corners 0..7 -> edges 0..11).
constexpr int kMcEdgeTable[256] = {
    0x000, 0x109, 0x203, 0x30a, 0x406, 0x50f, 0x605, 0x70c,
    0x80c, 0x905, 0xa0f, 0xb06, 0xc0a, 0xd03, 0xe09, 0xf00,
    0x190, 0x099, 0x393, 0x29a, 0x596, 0x49f, 0x795, 0x69c,
    0x99c, 0x895, 0xb9f, 0xa96, 0xd9a, 0xc93, 0xf99, 0xe90,
    0x230, 0x339, 0x033, 0x13a, 0x636, 0x73f, 0x435, 0x53c,
    0xa3c, 0xb35, 0x83f, 0x936, 0xe3a, 0xf33, 0xc39, 0xd30,
    0x3a0, 0x2a9, 0x1a3, 0x0aa, 0x7a6, 0x6af, 0x5a5, 0x4ac,
    0xbac, 0xaa5, 0x9af, 0x8a6, 0xfaa, 0xea3, 0xda9, 0xca0,
    0x460, 0x569, 0x663, 0x76a, 0x066, 0x16f, 0x265, 0x36c,
    0xc6c, 0xd65, 0xe6f, 0xf66, 0x86a, 0x963, 0xa69, 0xb60,
    0x5f0, 0x4f9, 0x7f3, 0x6fa, 0x1f6, 0x0ff, 0x3f5, 0x2fc,
    0xdfc, 0xcf5, 0xfff, 0xef6, 0x9fa, 0x8f3, 0xbf9, 0xaf0,
    0x650, 0x759, 0x453, 0x55a, 0x256, 0x35f, 0x055, 0x15c,
    0xe5c, 0xf55, 0xc5f, 0xd56, 0xa5a, 0xb53, 0x859, 0x950,
    0x7c0, 0x6c9, 0x5c3, 0x4ca, 0x3c6, 0x2cf, 0x1c5, 0x0cc,
    0xfcc, 0xec5, 0xdcf, 0xcc6, 0xbca, 0xac3, 0x9c9, 0x8c0,
    0x8c0, 0x9c9, 0xac3, 0xbca, 0xcc6, 0xdcf, 0xec5, 0xfcc,
    0x0cc, 0x1c5, 0x2cf, 0x3c6, 0x4ca, 0x5c3, 0x6c9, 0x7c0,
    0x950, 0x859, 0xb53, 0xa5a, 0xd56, 0xc5f, 0xf55, 0xe5c,
    0x15c, 0x055, 0x35f, 0x256, 0x55a, 0x453, 0x759, 0x650,
    0xaf0, 0xbf9, 0x8f3, 0x9fa, 0xef6, 0xfff, 0xcf5, 0xdfc,
    0x2fc, 0x3f5, 0x0ff, 0x1f6, 0x6fa, 0x7f3, 0x4f9, 0x5f0,
    0xb60, 0xa69, 0x963, 0x86a, 0xf66, 0xe6f, 0xd65, 0xc6c,
    0x36c, 0x265, 0x16f, 0x066, 0x76a, 0x663, 0x569, 0x460,
    0xca0, 0xda9, 0xea3, 0xfaa, 0x8a6, 0x9af, 0xaa5, 0xbac,
    0x4ac, 0x5a5, 0x6af, 0x7a6, 0x0aa, 0x1a3, 0x2a9, 0x3a0,
    0xd30, 0xc39, 0xf33, 0xe3a, 0x936, 0x83f, 0xb35, 0xa3c,
    0x53c, 0x435, 0x73f, 0x636, 0x13a, 0x033, 0x339, 0x230,
    0xe90, 0xf99, 0xc93, 0xd9a, 0xa96, 0xb9f, 0x895, 0x99c,
    0x69c, 0x795, 0x49f, 0x596, 0x29a, 0x393, 0x099, 0x190,
    0xf00, 0xe09, 0xd03, 0xc0a, 0xb06, 0xa0f, 0x905, 0x80c,
    0x70c, 0x605, 0x50f, 0x406, 0x30a, 0x203, 0x109, 0x000
};

constexpr int8_t kMcTriTable[256][16] = {
    {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,8,3,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,1,9,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,8,3,9,8,1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,2,10,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,8,3,1,2,10,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {9,2,10,0,2,9,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {2,8,3,2,10,8,10,9,8,-1,-1,-1,-1,-1,-1,-1},
    {3,11,2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,11,2,8,11,0,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,9,0,2,3,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,11,2,1,9,11,9,8,11,-1,-1,-1,-1,-1,-1,-1},
    {3,10,1,11,10,3,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,10,1,0,8,10,8,11,10,-1,-1,-1,-1,-1,-1,-1},
    {3,9,0,3,11,9,11,10,9,-1,-1,-1,-1,-1,-1,-1},
    {9,8,10,10,8,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,7,8,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,3,0,7,3,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,1,9,8,4,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,1,9,4,7,1,7,3,1,-1,-1,-1,-1,-1,-1,-1},
    {1,2,10,8,4,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {3,4,7,3,0,4,1,2,10,-1,-1,-1,-1,-1,-1,-1},
    {9,2,10,9,0,2,8,4,7,-1,-1,-1,-1,-1,-1,-1},
    {2,10,9,2,9,7,2,7,3,7,9,4,-1,-1,-1,-1},
    {8,4,7,3,11,2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {11,4,7,11,2,4,2,0,4,-1,-1,-1,-1,-1,-1,-1},
    {9,0,1,8,4,7,2,3,11,-1,-1,-1,-1,-1,-1,-1},
    {4,7,11,9,4,11,9,11,2,9,2,1,-1,-1,-1,-1},
    {3,10,1,3,11,10,7,8,4,-1,-1,-1,-1,-1,-1,-1},
    {1,11,10,1,4,11,1,0,4,7,11,4,-1,-1,-1,-1},
    {4,7,8,9,0,11,9,11,10,11,0,3,-1,-1,-1,-1},
    {4,7,11,4,11,9,9,11,10,-1,-1,-1,-1,-1,-1,-1},
    {9,5,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {9,5,4,0,8,3,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,5,4,1,5,0,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {8,5,4,8,3,5,3,1,5,-1,-1,-1,-1,-1,-1,-1},
    {1,2,10,9,5,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {3,0,8,1,2,10,4,9,5,-1,-1,-1,-1,-1,-1,-1},
    {5,2,10,5,4,2,4,0,2,-1,-1,-1,-1,-1,-1,-1},
    {2,10,5,3,2,5,3,5,4,3,4,8,-1,-1,-1,-1},
    {9,5,4,2,3,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,11,2,0,8,11,4,9,5,-1,-1,-1,-1,-1,-1,-1},
    {0,5,4,0,1,5,2,3,11,-1,-1,-1,-1,-1,-1,-1},
    {2,1,5,2,5,8,2,8,11,4,8,5,-1,-1,-1,-1},
    {10,3,11,10,1,3,9,5,4,-1,-1,-1,-1,-1,-1,-1},
    {4,9,5,0,8,1,8,10,1,8,11,10,-1,-1,-1,-1},
    {5,4,0,5,0,11,5,11,10,11,0,3,-1,-1,-1,-1},
    {5,4,8,5,8,10,10,8,11,-1,-1,-1,-1,-1,-1,-1},
    {9,7,8,5,7,9,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {9,3,0,9,5,3,5,7,3,-1,-1,-1,-1,-1,-1,-1},
    {0,7,8,0,1,7,1,5,7,-1,-1,-1,-1,-1,-1,-1},
    {1,5,3,3,5,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {9,7,8,9,5,7,10,1,2,-1,-1,-1,-1,-1,-1,-1},
    {10,1,2,9,5,0,5,3,0,5,7,3,-1,-1,-1,-1},
    {8,0,2,8,2,5,8,5,7,10,5,2,-1,-1,-1,-1},
    {2,10,5,2,5,3,3,5,7,-1,-1,-1,-1,-1,-1,-1},
    {7,9,5,7,8,9,3,11,2,-1,-1,-1,-1,-1,-1,-1},
    {9,5,7,9,7,2,9,2,0,2,7,11,-1,-1,-1,-1},
    {2,3,11,0,1,8,1,7,8,1,5,7,-1,-1,-1,-1},
    {11,2,1,11,1,7,7,1,5,-1,-1,-1,-1,-1,-1,-1},
    {9,5,8,8,5,7,10,1,3,10,3,11,-1,-1,-1,-1},
    {5,7,0,5,0,9,7,11,0,1,0,10,11,10,0,-1},
    {11,10,0,11,0,3,10,5,0,8,0,7,5,7,0,-1},
    {11,10,5,7,11,5,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {10,6,5,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,8,3,5,10,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {9,0,1,5,10,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,8,3,1,9,8,5,10,6,-1,-1,-1,-1,-1,-1,-1},
    {1,6,5,2,6,1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,6,5,1,2,6,3,0,8,-1,-1,-1,-1,-1,-1,-1},
    {9,6,5,9,0,6,0,2,6,-1,-1,-1,-1,-1,-1,-1},
    {5,9,8,5,8,2,5,2,6,3,2,8,-1,-1,-1,-1},
    {2,3,11,10,6,5,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {11,0,8,11,2,0,10,6,5,-1,-1,-1,-1,-1,-1,-1},
    {0,1,9,2,3,11,5,10,6,-1,-1,-1,-1,-1,-1,-1},
    {5,10,6,1,9,2,9,11,2,9,8,11,-1,-1,-1,-1},
    {6,3,11,6,5,3,5,1,3,-1,-1,-1,-1,-1,-1,-1},
    {0,8,11,0,11,5,0,5,1,5,11,6,-1,-1,-1,-1},
    {3,11,6,0,3,6,0,6,5,0,5,9,-1,-1,-1,-1},
    {6,5,9,6,9,11,11,9,8,-1,-1,-1,-1,-1,-1,-1},
    {5,10,6,4,7,8,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,3,0,4,7,3,6,5,10,-1,-1,-1,-1,-1,-1,-1},
    {1,9,0,5,10,6,8,4,7,-1,-1,-1,-1,-1,-1,-1},
    {10,6,5,1,9,7,1,7,3,7,9,4,-1,-1,-1,-1},
    {6,1,2,6,5,1,4,7,8,-1,-1,-1,-1,-1,-1,-1},
    {1,2,5,5,2,6,3,0,4,3,4,7,-1,-1,-1,-1},
    {8,4,7,9,0,5,0,6,5,0,2,6,-1,-1,-1,-1},
    {7,3,9,7,9,4,3,2,9,5,9,6,2,6,9,-1},
    {3,11,2,7,8,4,10,6,5,-1,-1,-1,-1,-1,-1,-1},
    {5,10,6,4,7,2,4,2,0,2,7,11,-1,-1,-1,-1},
    {0,1,9,4,7,8,2,3,11,5,10,6,-1,-1,-1,-1},
    {9,2,1,9,11,2,9,4,11,7,11,4,5,10,6,-1},
    {8,4,7,3,11,5,3,5,1,5,11,6,-1,-1,-1,-1},
    {5,1,11,5,11,6,1,0,11,7,11,4,0,4,11,-1},
    {0,5,9,0,6,5,0,3,6,11,6,3,8,4,7,-1},
    {6,5,9,6,9,11,4,7,9,7,11,9,-1,-1,-1,-1},
    {10,4,9,6,4,10,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,10,6,4,9,10,0,8,3,-1,-1,-1,-1,-1,-1,-1},
    {10,0,1,10,6,0,6,4,0,-1,-1,-1,-1,-1,-1,-1},
    {8,3,1,8,1,6,8,6,4,6,1,10,-1,-1,-1,-1},
    {1,4,9,1,2,4,2,6,4,-1,-1,-1,-1,-1,-1,-1},
    {3,0,8,1,2,9,2,4,9,2,6,4,-1,-1,-1,-1},
    {0,2,4,4,2,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {8,3,2,8,2,4,4,2,6,-1,-1,-1,-1,-1,-1,-1},
    {10,4,9,10,6,4,11,2,3,-1,-1,-1,-1,-1,-1,-1},
    {0,8,2,2,8,11,4,9,10,4,10,6,-1,-1,-1,-1},
    {3,11,2,0,1,6,0,6,4,6,1,10,-1,-1,-1,-1},
    {6,4,1,6,1,10,4,8,1,2,1,11,8,11,1,-1},
    {9,6,4,9,3,6,9,1,3,11,6,3,-1,-1,-1,-1},
    {8,11,1,8,1,0,11,6,1,9,1,4,6,4,1,-1},
    {3,11,6,3,6,0,0,6,4,-1,-1,-1,-1,-1,-1,-1},
    {6,4,8,11,6,8,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {7,10,6,7,8,10,8,9,10,-1,-1,-1,-1,-1,-1,-1},
    {0,7,3,0,10,7,0,9,10,6,7,10,-1,-1,-1,-1},
    {10,6,7,1,10,7,1,7,8,1,8,0,-1,-1,-1,-1},
    {10,6,7,10,7,1,1,7,3,-1,-1,-1,-1,-1,-1,-1},
    {1,2,6,1,6,8,1,8,9,8,6,7,-1,-1,-1,-1},
    {2,6,9,2,9,1,6,7,9,0,9,3,7,3,9,-1},
    {7,8,0,7,0,6,6,0,2,-1,-1,-1,-1,-1,-1,-1},
    {7,3,2,6,7,2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {2,3,11,10,6,8,10,8,9,8,6,7,-1,-1,-1,-1},
    {2,0,7,2,7,11,0,9,7,6,7,10,9,10,7,-1},
    {1,8,0,1,7,8,1,10,7,6,7,10,2,3,11,-1},
    {11,2,1,11,1,7,10,6,1,6,7,1,-1,-1,-1,-1},
    {8,9,6,8,6,7,9,1,6,11,6,3,1,3,6,-1},
    {0,9,1,11,6,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {7,8,0,7,0,6,3,11,0,11,6,0,-1,-1,-1,-1},
    {7,11,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {7,6,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {3,0,8,11,7,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,1,9,11,7,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {8,1,9,8,3,1,11,7,6,-1,-1,-1,-1,-1,-1,-1},
    {10,1,2,6,11,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,2,10,3,0,8,6,11,7,-1,-1,-1,-1,-1,-1,-1},
    {2,9,0,2,10,9,6,11,7,-1,-1,-1,-1,-1,-1,-1},
    {6,11,7,2,10,3,10,8,3,10,9,8,-1,-1,-1,-1},
    {7,2,3,6,2,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {7,0,8,7,6,0,6,2,0,-1,-1,-1,-1,-1,-1,-1},
    {2,7,6,2,3,7,0,1,9,-1,-1,-1,-1,-1,-1,-1},
    {1,6,2,1,8,6,1,9,8,8,7,6,-1,-1,-1,-1},
    {10,7,6,10,1,7,1,3,7,-1,-1,-1,-1,-1,-1,-1},
    {10,7,6,1,7,10,1,8,7,1,0,8,-1,-1,-1,-1},
    {0,3,7,0,7,10,0,10,9,6,10,7,-1,-1,-1,-1},
    {7,6,10,7,10,8,8,10,9,-1,-1,-1,-1,-1,-1,-1},
    {6,8,4,11,8,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {3,6,11,3,0,6,0,4,6,-1,-1,-1,-1,-1,-1,-1},
    {8,6,11,8,4,6,9,0,1,-1,-1,-1,-1,-1,-1,-1},
    {9,4,6,9,6,3,9,3,1,11,3,6,-1,-1,-1,-1},
    {6,8,4,6,11,8,2,10,1,-1,-1,-1,-1,-1,-1,-1},
    {1,2,10,3,0,11,0,6,11,0,4,6,-1,-1,-1,-1},
    {4,11,8,4,6,11,0,2,9,2,10,9,-1,-1,-1,-1},
    {10,9,3,10,3,2,9,4,3,11,3,6,4,6,3,-1},
    {8,2,3,8,4,2,4,6,2,-1,-1,-1,-1,-1,-1,-1},
    {0,4,2,4,6,2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,9,0,2,3,4,2,4,6,4,3,8,-1,-1,-1,-1},
    {1,9,4,1,4,2,2,4,6,-1,-1,-1,-1,-1,-1,-1},
    {8,1,3,8,6,1,8,4,6,6,10,1,-1,-1,-1,-1},
    {10,1,0,10,0,6,6,0,4,-1,-1,-1,-1,-1,-1,-1},
    {4,6,3,4,3,8,6,10,3,0,3,9,10,9,3,-1},
    {10,9,4,6,10,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,9,5,7,6,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,8,3,4,9,5,11,7,6,-1,-1,-1,-1,-1,-1,-1},
    {5,0,1,5,4,0,7,6,11,-1,-1,-1,-1,-1,-1,-1},
    {11,7,6,8,3,4,3,5,4,3,1,5,-1,-1,-1,-1},
    {9,5,4,10,1,2,7,6,11,-1,-1,-1,-1,-1,-1,-1},
    {6,11,7,1,2,10,0,8,3,4,9,5,-1,-1,-1,-1},
    {7,6,11,5,4,10,4,2,10,4,0,2,-1,-1,-1,-1},
    {3,4,8,3,5,4,3,2,5,10,5,2,11,7,6,-1},
    {7,2,3,7,6,2,5,4,9,-1,-1,-1,-1,-1,-1,-1},
    {9,5,4,0,8,6,0,6,2,6,8,7,-1,-1,-1,-1},
    {3,6,2,3,7,6,1,5,0,5,4,0,-1,-1,-1,-1},
    {6,2,8,6,8,7,2,1,8,4,8,5,1,5,8,-1},
    {9,5,4,10,1,6,1,7,6,1,3,7,-1,-1,-1,-1},
    {1,6,10,1,7,6,1,0,7,8,7,0,9,5,4,-1},
    {4,0,10,4,10,5,0,3,10,6,10,7,3,7,10,-1},
    {7,6,10,7,10,8,5,4,10,4,8,10,-1,-1,-1,-1},
    {6,9,5,6,11,9,11,8,9,-1,-1,-1,-1,-1,-1,-1},
    {3,6,11,0,6,3,0,5,6,0,9,5,-1,-1,-1,-1},
    {0,11,8,0,5,11,0,1,5,5,6,11,-1,-1,-1,-1},
    {6,11,3,6,3,5,5,3,1,-1,-1,-1,-1,-1,-1,-1},
    {1,2,10,9,5,11,9,11,8,11,5,6,-1,-1,-1,-1},
    {0,11,3,0,6,11,0,9,6,5,6,9,1,2,10,-1},
    {11,8,5,11,5,6,8,0,5,10,5,2,0,2,5,-1},
    {6,11,3,6,3,5,2,10,3,10,5,3,-1,-1,-1,-1},
    {5,8,9,5,2,8,5,6,2,3,8,2,-1,-1,-1,-1},
    {9,5,6,9,6,0,0,6,2,-1,-1,-1,-1,-1,-1,-1},
    {1,5,8,1,8,0,5,6,8,3,8,2,6,2,8,-1},
    {1,5,6,2,1,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,3,6,1,6,10,3,8,6,5,6,9,8,9,6,-1},
    {10,1,0,10,0,6,9,5,0,5,6,0,-1,-1,-1,-1},
    {0,3,8,5,6,10,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {10,5,6,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {11,5,10,7,5,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {11,5,10,11,7,5,8,3,0,-1,-1,-1,-1,-1,-1,-1},
    {5,11,7,5,10,11,1,9,0,-1,-1,-1,-1,-1,-1,-1},
    {10,7,5,10,11,7,9,8,1,8,3,1,-1,-1,-1,-1},
    {11,1,2,11,7,1,7,5,1,-1,-1,-1,-1,-1,-1,-1},
    {0,8,3,1,2,7,1,7,5,7,2,11,-1,-1,-1,-1},
    {9,7,5,9,2,7,9,0,2,2,11,7,-1,-1,-1,-1},
    {7,5,2,7,2,11,5,9,2,3,2,8,9,8,2,-1},
    {2,5,10,2,3,5,3,7,5,-1,-1,-1,-1,-1,-1,-1},
    {8,2,0,8,5,2,8,7,5,10,2,5,-1,-1,-1,-1},
    {9,0,1,5,10,3,5,3,7,3,10,2,-1,-1,-1,-1},
    {9,8,2,9,2,1,8,7,2,10,2,5,7,5,2,-1},
    {1,3,5,3,7,5,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,8,7,0,7,1,1,7,5,-1,-1,-1,-1,-1,-1,-1},
    {9,0,3,9,3,5,5,3,7,-1,-1,-1,-1,-1,-1,-1},
    {9,8,7,5,9,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {5,8,4,5,10,8,10,11,8,-1,-1,-1,-1,-1,-1,-1},
    {5,0,4,5,11,0,5,10,11,11,3,0,-1,-1,-1,-1},
    {0,1,9,8,4,10,8,10,11,10,4,5,-1,-1,-1,-1},
    {10,11,4,10,4,5,11,3,4,9,4,1,3,1,4,-1},
    {2,5,1,2,8,5,2,11,8,4,5,8,-1,-1,-1,-1},
    {0,4,11,0,11,3,4,5,11,2,11,1,5,1,11,-1},
    {0,2,5,0,5,9,2,11,5,4,5,8,11,8,5,-1},
    {9,4,5,2,11,3,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {2,5,10,3,5,2,3,4,5,3,8,4,-1,-1,-1,-1},
    {5,10,2,5,2,4,4,2,0,-1,-1,-1,-1,-1,-1,-1},
    {3,10,2,3,5,10,3,8,5,4,5,8,0,1,9,-1},
    {5,10,2,5,2,4,1,9,2,9,4,2,-1,-1,-1,-1},
    {8,4,5,8,5,3,3,5,1,-1,-1,-1,-1,-1,-1,-1},
    {0,4,5,1,0,5,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {8,4,5,8,5,3,9,0,5,0,3,5,-1,-1,-1,-1},
    {9,4,5,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,11,7,4,9,11,9,10,11,-1,-1,-1,-1,-1,-1,-1},
    {0,8,3,4,9,7,9,11,7,9,10,11,-1,-1,-1,-1},
    {1,10,11,1,11,4,1,4,0,7,4,11,-1,-1,-1,-1},
    {3,1,4,3,4,8,1,10,4,7,4,11,10,11,4,-1},
    {4,11,7,9,11,4,9,2,11,9,1,2,-1,-1,-1,-1},
    {9,7,4,9,11,7,9,1,11,2,11,1,0,8,3,-1},
    {11,7,4,11,4,2,2,4,0,-1,-1,-1,-1,-1,-1,-1},
    {11,7,4,11,4,2,8,3,4,3,2,4,-1,-1,-1,-1},
    {2,9,10,2,7,9,2,3,7,7,4,9,-1,-1,-1,-1},
    {9,10,7,9,7,4,10,2,7,8,7,0,2,0,7,-1},
    {3,7,10,3,10,2,7,4,10,1,10,0,4,0,10,-1},
    {1,10,2,8,7,4,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,9,1,4,1,7,7,1,3,-1,-1,-1,-1,-1,-1,-1},
    {4,9,1,4,1,7,0,8,1,8,7,1,-1,-1,-1,-1},
    {4,0,3,7,4,3,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {4,8,7,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {9,10,8,10,11,8,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {3,0,9,3,9,11,11,9,10,-1,-1,-1,-1,-1,-1,-1},
    {0,1,10,0,10,8,8,10,11,-1,-1,-1,-1,-1,-1,-1},
    {3,1,10,11,3,10,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,2,11,1,11,9,9,11,8,-1,-1,-1,-1,-1,-1,-1},
    {3,0,9,3,9,11,1,2,9,2,11,9,-1,-1,-1,-1},
    {0,2,11,8,0,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {3,2,11,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {2,3,8,2,8,10,10,8,9,-1,-1,-1,-1,-1,-1,-1},
    {9,10,2,0,9,2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {2,3,8,2,8,10,0,1,8,1,10,8,-1,-1,-1,-1},
    {1,10,2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {1,3,8,9,1,8,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,9,1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {0,3,8,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1}
};

void separableGaussian(const std::vector<float>& src, std::vector<float>& tmp, std::vector<float>& dst,
    int padW, int outMinX, int outMaxX, int outMinZ, int outMaxZ, int radius, float sigma) {
    float kernel[17];
    const int kSize = radius * 2 + 1;
    float sum = 0.0f;
    const float invTwoSigSq = 1.0f / (2.0f * sigma * sigma);
    for (int i = -radius; i <= radius; ++i) {
        const float val = std::exp(-static_cast<float>(i * i) * invTwoSigSq);
        kernel[i + radius] = val;
        sum += val;
    }
    const float invSum = 1.0f / sum;
    for (int i = 0; i < kSize; ++i) kernel[i] *= invSum;

    for (int z = outMinZ - radius; z <= outMaxZ + radius; ++z) {
        const int row = z * padW;
        for (int x = outMinX; x <= outMaxX; ++x) {
            float acc = 0.0f;
            for (int dx = -radius; dx <= radius; ++dx) {
                acc += src[static_cast<size_t>(row + x + dx)] * kernel[dx + radius];
            }
            tmp[static_cast<size_t>(row + x)] = acc;
        }
    }

    for (int z = outMinZ; z <= outMaxZ; ++z) {
        const int row = z * padW;
        for (int x = outMinX; x <= outMaxX; ++x) {
            float acc = 0.0f;
            for (int dz = -radius; dz <= radius; ++dz) {
                acc += tmp[static_cast<size_t>((z + dz) * padW + x)] * kernel[dz + radius];
            }
            dst[static_cast<size_t>(row + x)] = acc;
        }
    }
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
    VAO(0), VBO(0), indexCount(0), surfaceVertexCount(0), caveVertexCount(0),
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
    return calculateBiomeHeightWithWeight(worldX, worldZ, biome, noise.get(), 1.0f);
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

    const bool hasEntranceBlend = m_caveEntranceBlend.size() == static_cast<size_t>(m_width) * static_cast<size_t>(m_depth);
    int caveRockMat = 0;
    int caveGroundMat = 0;
    if (hasEntranceBlend) {
        resolveCaveMaterialIndices(caveRockMat, caveGroundMat);
    }

    std::vector<BiomeBlend> biomes;
    for (int z = 0; z < m_depth; ++z) {
        float worldZ = worldOriginZ + z * m_gridSpacing;
        for (int x = 0; x < m_width; ++x) {
            int idx = z * m_width + x;
            float worldX = worldOriginX + x * m_gridSpacing;
            float height = m_heights[idx];

            if (dimension) {
                biomes = dimension->getBiomesAt(worldX, worldZ, noise, 26.0f);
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

                // Remap legacy low mountain material bands to match tall foothills-to-peaks elevation.
                int localMatIdx = 0;
                if (hasLegacyMountainMaterials(biome.get())) {
                    if (height < 18.0f) localMatIdx = 0;
                    else if (height < 76.0f) localMatIdx = 1;
                    else localMatIdx = 2;
                }
                else {
                    localMatIdx = biome->materialSet->getMaterialIndexAtHeight(height);
                }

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
                    if (localMatIdx < 0 || localMatIdx >= static_cast<int>(lookup->globalIndices.size())) continue;
                    globalIdx = lookup->globalIndices[localMatIdx];
                }
                else {
                    globalIdx = localMatIdx;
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

            if (hasEntranceBlend && m_caveEntranceBlend[static_cast<size_t>(idx)] > 0.001f) {
                const float rimT = smoothstep(0.02f, 0.88f, m_caveEntranceBlend[static_cast<size_t>(idx)]);
                if (rimT > 1e-5f) {
                    const int ids[3] = { bestMat, secondMat, caveRockMat };
                    const float ws[3] = { (1.0f - blend) * (1.0f - rimT), blend * (1.0f - rimT), rimT };
                    int uniqId[3] = { -1, -1, -1 };
                    float uniqW[3] = { 0.0f, 0.0f, 0.0f };
                    int uniqCount = 0;
                    for (int k = 0; k < 3; ++k) {
                        if (ws[k] <= 1e-6f) continue;
                        bool merged = false;
                        for (int j = 0; j < uniqCount; ++j) {
                            if (uniqId[j] == ids[k]) {
                                uniqW[j] += ws[k];
                                merged = true;
                                break;
                            }
                        }
                        if (!merged) {
                            uniqId[uniqCount] = ids[k];
                            uniqW[uniqCount] = ws[k];
                            ++uniqCount;
                        }
                    }
                    for (int a = 0; a < uniqCount; ++a) {
                        for (int b = a + 1; b < uniqCount; ++b) {
                            if (uniqW[b] > uniqW[a] + 1e-6f ||
                                (std::abs(uniqW[b] - uniqW[a]) <= 1e-6f && uniqId[b] < uniqId[a])) {
                                std::swap(uniqW[a], uniqW[b]);
                                std::swap(uniqId[a], uniqId[b]);
                            }
                        }
                    }
                    if (uniqCount == 1) {
                        bestMat = uniqId[0];
                        secondMat = uniqId[0];
                        blend = 0.0f;
                    }
                    else if (uniqCount >= 2) {
                        bestMat = uniqId[0];
                        secondMat = uniqId[1];
                        const float sumW = uniqW[0] + uniqW[1];
                        blend = (sumW > 1e-6f) ? (uniqW[1] / sumW) : 0.0f;
                        if (bestMat > secondMat) {
                            std::swap(bestMat, secondMat);
                            blend = 1.0f - blend;
                        }
                    }
                }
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
    if (biome->materialSet) {
        setMaterialSet(biome->materialSet);
    }

    const int64_t baseGx = static_cast<int64_t>(gridX) * static_cast<int64_t>(m_width - 1);
    const int64_t baseGz = static_cast<int64_t>(gridZ) * static_cast<int64_t>(m_depth - 1);
    const bool cavesOn = (dimension && dimension->cavesEnabled);

    const int surfValidPad = 1;
    const int halo = surfValidPad + kSurfBlurRadius;
    const int padW = m_width + halo * 2;
    const int padD = m_depth + halo * 2;
    const size_t padCount = static_cast<size_t>(padW) * static_cast<size_t>(padD);

    std::vector<float> rawSurf(padCount, 0.0f);
    const size_t biomeCount = dimension ? dimension->biomes.size() : 0;

    if (biomeCount <= 1) {
        std::shared_ptr<Biome> singleBiome = (biomeCount == 1 && dimension->biomes[0]) ? dimension->biomes[0] : biome;
        for (int pz = 0; pz < padD; ++pz) {
            const float worldZ = static_cast<float>(baseGz + (pz - halo)) * m_gridSpacing;
            const size_t row = static_cast<size_t>(pz * padW);
            for (int px = 0; px < padW; ++px) {
                const float worldX = static_cast<float>(baseGx + (px - halo)) * m_gridSpacing;
                rawSurf[row + static_cast<size_t>(px)] = calculateBiomeHeight(worldX, worldZ, singleBiome);
            }
        }
    }
    else {
        // Sample biome weights on an even-aligned 2-cell world grid so chunk borders stay bit-identical.
        const int64_t minGx = baseGx - halo;
        const int64_t maxGx = baseGx + (m_width - 1) + halo;
        const int64_t minGz = baseGz - halo;
        const int64_t maxGz = baseGz + (m_depth - 1) + halo;
        const int64_t cMinX = floorDiv2(minGx);
        const int64_t cMaxX = floorDiv2(maxGx) + 1;
        const int64_t cMinZ = floorDiv2(minGz);
        const int64_t cMaxZ = floorDiv2(maxGz) + 1;
        const int cW = static_cast<int>(cMaxX - cMinX + 1);
        const int cD = static_cast<int>(cMaxZ - cMinZ + 1);

        std::vector<float> coarseWeights(static_cast<size_t>(cW) * static_cast<size_t>(cD) * biomeCount, 0.0f);
        for (int cz = 0; cz < cD; ++cz) {
            const float wz = static_cast<float>((cMinZ + cz) * 2) * m_gridSpacing;
            for (int cx = 0; cx < cW; ++cx) {
                const float wx = static_cast<float>((cMinX + cx) * 2) * m_gridSpacing;
                const std::vector<BiomeBlend> blends = dimension->getBiomesAt(wx, wz, noise, 96.0f);
                const size_t baseOff = static_cast<size_t>(cz * cW + cx) * biomeCount;
                for (const auto& [b, weight] : blends) {
                    if (!b || weight <= 0.0f) continue;
                    for (size_t bi = 0; bi < biomeCount; ++bi) {
                        if (dimension->biomes[bi].get() == b.get()) {
                            coarseWeights[baseOff + bi] = weight;
                            break;
                        }
                    }
                }
            }
        }

        for (int pz = 0; pz < padD; ++pz) {
            const int64_t gz = baseGz + (pz - halo);
            const int64_t cz0 = floorDiv2(gz);
            const int lz0 = static_cast<int>(cz0 - cMinZ);
            const float tz = (gz == cz0 * 2) ? 0.0f : 0.5f;
            const float worldZ = static_cast<float>(gz) * m_gridSpacing;
            const size_t row = static_cast<size_t>(pz * padW);

            for (int px = 0; px < padW; ++px) {
                const int64_t gx = baseGx + (px - halo);
                const int64_t cx0 = floorDiv2(gx);
                const int lx0 = static_cast<int>(cx0 - cMinX);
                const float tx = (gx == cx0 * 2) ? 0.0f : 0.5f;
                const float worldX = static_cast<float>(gx) * m_gridSpacing;

                const size_t o00 = static_cast<size_t>(lz0 * cW + lx0) * biomeCount;
                const size_t o10 = o00 + biomeCount;
                const size_t o01 = static_cast<size_t>((lz0 + 1) * cW + lx0) * biomeCount;
                const size_t o11 = o01 + biomeCount;

                float totalHeight = 0.0f;
                float totalWeight = 0.0f;
                for (size_t bi = 0; bi < biomeCount; ++bi) {
                    const auto& b = dimension->biomes[bi];
                    if (!b) continue;
                    const float wx0 = coarseWeights[o00 + bi] * (1.0f - tx) + coarseWeights[o10 + bi] * tx;
                    const float wx1 = coarseWeights[o01 + bi] * (1.0f - tx) + coarseWeights[o11 + bi] * tx;
                    const float rawW = wx0 * (1.0f - tz) + wx1 * tz;
                    if (rawW <= 1e-6f) continue;
                    totalHeight += calculateBiomeHeightWithWeight(worldX, worldZ, b, noise.get(), rawW) * rawW;
                    totalWeight += rawW;
                }

                rawSurf[row + static_cast<size_t>(px)] = (totalWeight > 0.0f) ? (totalHeight / totalWeight) : 0.0f;
            }
        }
    }

    // Full-halo Gaussian blur eliminates unblurred border ridges between neighboring chunks.
    std::vector<float> blurTmp(padCount, 0.0f);
    std::vector<float> surfPad(padCount, 0.0f);
    const int svMinX = halo - surfValidPad;
    const int svMaxX = halo + (m_width - 1) + surfValidPad;
    const int svMinZ = halo - surfValidPad;
    const int svMaxZ = halo + (m_depth - 1) + surfValidPad;
    separableGaussian(rawSurf, blurTmp, surfPad, padW, svMinX, svMaxX, svMinZ, svMaxZ,
        kSurfBlurRadius, static_cast<float>(kSurfBlurRadius) * 0.5f);

    // Store compact (m_width + 2) x (m_depth + 2) surface grid covering [-1..m_width] x [-1..m_depth].
    const int spW = m_width + 2;
    const int spD = m_depth + 2;
    m_surfPadded.resize(static_cast<size_t>(spW) * static_cast<size_t>(spD));
    for (int sz = 0; sz < spD; ++sz) {
        const int pz = (sz - 1) + halo;
        for (int sx = 0; sx < spW; ++sx) {
            const int px = (sx - 1) + halo;
            m_surfPadded[static_cast<size_t>(sz * spW + sx)] = surfPad[static_cast<size_t>(pz * padW + px)];
        }
    }

    const float twoStep = 2.0f * m_gridSpacing;
    for (int z = 0; z < m_depth; ++z) {
        const int pz = z + halo;
        for (int x = 0; x < m_width; ++x) {
            const int px = x + halo;
            const size_t idx = static_cast<size_t>(z * m_width + x);
            m_heights[idx] = surfPad[static_cast<size_t>(pz * padW + px)];

            const float hL = surfPad[static_cast<size_t>(pz * padW + (px - 1))];
            const float hR = surfPad[static_cast<size_t>(pz * padW + (px + 1))];
            const float hD = surfPad[static_cast<size_t>((pz - 1) * padW + px)];
            const float hU = surfPad[static_cast<size_t>((pz + 1) * padW + px)];
            Vector3 n(hL - hR, twoStep, hD - hU);
            const float len = n.length();
            m_normals[idx] = (len > 1e-6f) ? (n * (1.0f / len)) : Vector3(0.0f, 1.0f, 0.0f);
        }
    }

    clearCaves();
    if (cavesOn) {
        const uint64_t seedBase = makeCaveSeedBase(seed);
        const double cMinX = static_cast<double>(m_originX);
        const double cMinZ = static_cast<double>(m_originZ);
        const double cMaxX = static_cast<double>(m_originX + static_cast<float>(m_width - 1) * m_gridSpacing);
        const double cMaxZ = static_cast<double>(m_originZ + static_cast<float>(m_depth - 1) * m_gridSpacing);

        collectCaveCapsules(cMinX, cMinZ, cMaxX, cMaxZ, seedBase,
            [this](float wx, float wz) { return sampleUnblurredSurfaceHeight(wx, wz); },
            [this](float wx, float wz) { return sampleBiomeCaveChanceAt(wx, wz); },
            m_caveCapsules, m_caveEntrances, m_caveMinY, m_caveMaxY);

        if (!m_caveCapsules.empty()) {
            m_hasCaves = true;
            const size_t vertCount = static_cast<size_t>(m_width) * static_cast<size_t>(m_depth);
            m_surfOpenCorner.assign(vertCount, 0u);
            m_caveEntranceBlend.assign(vertCount, 0.0f);
            bool anyBlend = false;

            for (int z = 0; z < m_depth; ++z) {
                const float wz = m_originZ + static_cast<float>(z) * m_gridSpacing;
                for (int x = 0; x < m_width; ++x) {
                    const float wx = m_originX + static_cast<float>(x) * m_gridSpacing;
                    const size_t idx = static_cast<size_t>(z * m_width + x);
                    const float surfY = m_heights[idx];

                    // Mark any vertex near the rounded lip bevel OR shallow entrance arch so Marching Cubes
                    // owns the full smooth transition with exact watertight edges to untouched surface quads.
                    const float dSurfCave = evalCapsulesAirSdf(Vector3(wx, surfY, wz), m_caveCapsules, surfY, false);
                    const float dSubCave = evalCapsulesAirSdf(Vector3(wx, surfY - 1.5f, wz), m_caveCapsules, surfY, false);
                    if (dSurfCave < kOpenCornerSurfPad || dSubCave < 1.15f) {
                        m_surfOpenCorner[idx] = 1u;
                    }

                    float rimMask = 0.0f;
                    for (const auto& ent : m_caveEntrances) {
                        const float dx = wx - ent.mouthPos.x;
                        const float dz = wz - ent.mouthPos.z;
                        const float dist = std::sqrt(dx * dx + dz * dz);
                        if (dist > ent.mouthRadius + 8.5f) continue;
                        if (std::abs(surfY - ent.rimHeight) > 10.0f) continue;
                        const float ang = std::atan2(dz, dx);
                        const float jitter = std::sin(ang * 3.0f + ent.mouthPos.x * 0.1f) * 0.75f
                            + std::cos(ang * 5.0f - ent.mouthPos.z * 0.1f) * 0.45f;
                        const float m = 1.0f - smoothstep(ent.mouthRadius + 0.6f, ent.mouthRadius + 6.2f + jitter, dist);
                        rimMask = std::max(rimMask, m);
                    }
                    if (rimMask > 0.001f) {
                        m_caveEntranceBlend[idx] = rimMask;
                        anyBlend = true;
                    }
                }
            }

            if (!anyBlend) {
                m_caveEntranceBlend.clear();
            }
        }
    }

    computeBounds();

    if (biome->materialSet) {
        setMaterialSet(biome->materialSet);
    }
}

void Terrain::clearCaves() {
    m_hasCaves = false;
    m_caveCapsules.clear();
    m_caveEntrances.clear();
    m_surfOpenCorner.clear();
    m_caveEntranceBlend.clear();
    m_caveMinY = 0.0f;
    m_caveMaxY = 0.0f;
}

float Terrain::sampleUnblurredSurfaceHeight(float worldX, float worldZ) const {
    if (!dimension) {
        return calculateBiomeHeight(worldX, worldZ, m_biome);
    }
    const std::vector<BiomeBlend> biomes = dimension->getBiomesAt(worldX, worldZ, noise, 96.0f);
    float totalHeight = 0.0f;
    float totalWeight = 0.0f;
    for (const auto& [b, weight] : biomes) {
        if (!b) continue;
        const float w = std::max(0.0f, weight);
        if (w <= 1e-6f) continue;
        totalHeight += calculateBiomeHeightWithWeight(worldX, worldZ, b, noise.get(), w) * w;
        totalWeight += w;
    }
    return (totalWeight > 0.0f) ? (totalHeight / totalWeight) : 0.0f;
}

float Terrain::sampleBiomeCaveChanceAt(float worldX, float worldZ) const {
    if (!dimension) {
        return resolveBiomeCaveSpawnChance(m_biome.get());
    }
    const std::vector<BiomeBlend> biomes = dimension->getBiomesAt(worldX, worldZ, noise, 96.0f);
    float totalChance = 0.0f;
    float totalWeight = 0.0f;
    for (const auto& [b, weight] : biomes) {
        if (!b) continue;
        const float w = std::max(0.0f, weight);
        if (w <= 1e-6f) continue;
        totalChance += resolveBiomeCaveSpawnChance(b.get()) * w;
        totalWeight += w;
    }
    return (totalWeight > 0.0f) ? (totalChance / totalWeight) : resolveBiomeCaveSpawnChance(m_biome.get());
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
                if (m_hasCaves && m_surfOpenCorner.size() == m_heights.size()) {
                    const int cgx = std::clamp(static_cast<int>(std::round(localX / m_gridSpacing)), 0, m_width - 1);
                    const int cgz = std::clamp(static_cast<int>(std::round(localZ / m_gridSpacing)), 0, m_depth - 1);
                    if (m_surfOpenCorner[static_cast<size_t>(cgz * m_width + cgx)] != 0u) continue;
                }
                if ((m_hasCaves || !m_caveEntranceBlend.empty()) && isCaveEntranceAt(worldX, worldZ)) continue;
                float height = sampleSurfPaddedAt(worldX, worldZ);

                if (height < structDef.minHeight || height > structDef.maxHeight) continue;

                float hx = sampleSurfPaddedAt(worldX + 1.0f, worldZ);
                float hz = sampleSurfPaddedAt(worldX, worldZ + 1.0f);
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
                    // Anchor structure to the lowest point across its base footprint so roots and rocks
                    // never hover above downhill terrain on slopes.
                    const float footR = std::clamp(std::max(structDef.scale.x, structDef.scale.z) * 0.62f, 0.35f, 3.2f);
                    float anchorY = height;
                    for (int si = 0; si < 8; ++si) {
                        const float ang = static_cast<float>(si) * (0.25f * kPi);
                        const float cs = std::cos(ang);
                        const float sn = std::sin(ang);
                        const float shOuter = sampleSurfPaddedAt(worldX + cs * footR, worldZ + sn * footR);
                        const float shMid = sampleSurfPaddedAt(worldX + cs * (footR * 0.5f), worldZ + sn * (footR * 0.5f));
                        anchorY = std::min(anchorY, std::min(shOuter, shMid));
                    }
                    // Guard against extreme cliff drops while ensuring full downhill contact on mountain slopes.
                    const float maxDrop = std::max(2.0f, std::max(structDef.scale.x, structDef.scale.z) * 0.85f);
                    anchorY = std::max(anchorY, height - maxDrop);

                    // Compute a safe vertical embedding offset for legacy world files where positionOffset
                    // was not serialized and defaulted to (0, 0, 0).
                    Vector3 effectiveOffset = structDef.positionOffset;
                    if (std::abs(effectiveOffset.y) < 1e-4f) {
                        std::string lowerPath = structDef.modelPath;
                        for (char& c : lowerPath) {
                            if (c == '\\') c = '/';
                            else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
                        }
                        auto applyNormYFallback = [&](float normYMin, float embedDepth) {
                            const float needed = -embedDepth + 0.25f - (0.5f + normYMin) * structDef.scale.y;
                            effectiveOffset.y = std::min(effectiveOffset.y, needed);
                        };
                        if (lowerPath.find("rock3.obj") != std::string::npos) applyNormYFallback(-0.134f, 0.40f);
                        else if (lowerPath.find("rock4.obj") != std::string::npos) applyNormYFallback(-0.214f, 0.40f);
                        else if (lowerPath.find("rock5.obj") != std::string::npos) applyNormYFallback(-0.196f, 0.40f);
                        else if (lowerPath.find("rock2.obj") != std::string::npos) applyNormYFallback(-0.482f, 0.45f);
                        else if (lowerPath.find("rock.obj") != std::string::npos) applyNormYFallback(-0.243f, 0.40f);
                        else if (lowerPath.find("bush.obj") != std::string::npos) applyNormYFallback(-0.272f, 0.22f);
                        else if (lowerPath.find("oldtree.obj") != std::string::npos) applyNormYFallback(-0.466f, 0.55f);
                    }

                    auto obj = std::make_shared<Object3D>(structDef.name, ObjectType::CUSTOM);
                    obj->modelPath = structDef.modelPath;
                    obj->scale = structDef.scale;
                    obj->modelScale = structDef.modelScale;
                    obj->position = Vector3(worldX, anchorY + structDef.scale.y * 0.5f - 0.25f, worldZ) + effectiveOffset;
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
        }
    }
    if (m_hasCaves && !m_caveCapsules.empty()) {
        minBound.y = std::min(minBound.y, m_caveMinY - 2.0f);
        maxBound.y = std::max(maxBound.y, m_caveMaxY + 2.0f);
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
    const bool useCaves = m_hasCaves && !m_caveCapsules.empty() && m_surfOpenCorner.size() == vertCount;

    int rockMat = 0;
    int groundMat = 0;
    if (useCaves) {
        resolveCaveMaterialIndices(rockMat, groundMat);
    }

    std::vector<Vertex> vertices;
    vertices.reserve(cellCount * 6u);
    std::vector<Vertex> caveVertices;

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

    // Unify material indices across each non-indexed triangle so fragment round(vMaterial) never snaps mid-triangle.
    auto pushSmoothTriangleTo = [&](std::vector<Vertex>& dst, Vertex va, Vertex vb, Vertex vc) {
        if (!(va.material1 == vb.material1 && va.material1 == vc.material1 &&
            va.material2 == vb.material2 && va.material2 == vc.material2)) {
            Vertex* verts[3] = { &va, &vb, &vc };
            int ids[6] = {};
            float totals[6] = {};
            int count = 0;
            auto addWeight = [&](int id, float w) {
                if (w <= 1e-5f) return;
                for (int i = 0; i < count; ++i) {
                    if (ids[i] == id) {
                        totals[i] += w;
                        return;
                    }
                }
                if (count < 6) {
                    ids[count] = id;
                    totals[count] = w;
                    ++count;
                }
            };

            int vm1[3] = {};
            int vm2[3] = {};
            float vw1[3] = {};
            float vw2[3] = {};
            for (int i = 0; i < 3; ++i) {
                vm1[i] = static_cast<int>(std::lround(verts[i]->material1));
                vm2[i] = static_cast<int>(std::lround(verts[i]->material2));
                const float b = std::clamp(verts[i]->material3, 0.0f, 1.0f);
                vw1[i] = 1.0f - b;
                vw2[i] = b;
                addWeight(vm1[i], vw1[i]);
                addWeight(vm2[i], vw2[i]);
            }

            if (count > 0) {
                for (int a = 0; a < count; ++a) {
                    for (int b = a + 1; b < count; ++b) {
                        if (totals[b] > totals[a] + 1e-5f ||
                            (std::abs(totals[b] - totals[a]) <= 1e-5f && ids[b] < ids[a])) {
                            std::swap(totals[a], totals[b]);
                            std::swap(ids[a], ids[b]);
                        }
                    }
                }
                const int dominantId = ids[0];
                int p0 = ids[0];
                int p1 = (count >= 2) ? ids[1] : ids[0];
                if (p0 > p1) std::swap(p0, p1);
                const float fallbackBlend = (p0 == p1 || dominantId == p0) ? 0.0f : 1.0f;

                for (int i = 0; i < 3; ++i) {
                    float w0 = 0.0f;
                    float w1 = 0.0f;
                    if (vm1[i] == p0) w0 += vw1[i];
                    else if (vm1[i] == p1) w1 += vw1[i];
                    if (vm2[i] == p0) w0 += vw2[i];
                    else if (vm2[i] == p1) w1 += vw2[i];
                    const float sum = w0 + w1;
                    verts[i]->material1 = static_cast<float>(p0);
                    verts[i]->material2 = static_cast<float>(p1);
                    verts[i]->material3 = (p0 == p1) ? 0.0f : ((sum > 1e-6f) ? (w1 / sum) : fallbackBlend);
                }
            }
        }
        dst.push_back(va);
        dst.push_back(vb);
        dst.push_back(vc);
    };

    std::vector<uint8_t> skipSurfQuad;
    if (useCaves) {
        skipSurfQuad.assign(cellCount, 0u);
    }

    for (int z = 0; z < m_depth - 1; ++z) {
        for (int x = 0; x < m_width - 1; ++x) {
            const size_t i00 = static_cast<size_t>(z * m_width + x);
            const size_t i10 = static_cast<size_t>(z * m_width + (x + 1));
            const size_t i01 = static_cast<size_t>((z + 1) * m_width + x);
            const size_t i11 = static_cast<size_t>((z + 1) * m_width + (x + 1));

            if (useCaves) {
                if (m_surfOpenCorner[i00] || m_surfOpenCorner[i10] || m_surfOpenCorner[i01] || m_surfOpenCorner[i11]) {
                    skipSurfQuad[static_cast<size_t>(z * (m_width - 1) + x)] = 1u;
                    continue;
                }
            }

            const float diffMain = std::abs(m_heights[i00] - m_heights[i11]);
            const float diffAlt = std::abs(m_heights[i10] - m_heights[i01]);
            if (diffMain + 1e-4f < diffAlt) {
                pushSmoothTriangleTo(vertices, makeSurfaceVertex(x, z), makeSurfaceVertex(x + 1, z), makeSurfaceVertex(x + 1, z + 1));
                pushSmoothTriangleTo(vertices, makeSurfaceVertex(x, z), makeSurfaceVertex(x + 1, z + 1), makeSurfaceVertex(x, z + 1));
            }
            else {
                pushSmoothTriangleTo(vertices, makeSurfaceVertex(x, z), makeSurfaceVertex(x + 1, z), makeSurfaceVertex(x, z + 1));
                pushSmoothTriangleTo(vertices, makeSurfaceVertex(x + 1, z), makeSurfaceVertex(x + 1, z + 1), makeSurfaceVertex(x, z + 1));
            }
        }
    }

    if (useCaves) {
        caveVertices.reserve(cellCount * 8u);
        std::vector<const CaveCapsule*> entranceCaps;
        for (const auto& cap : m_caveCapsules) {
            if (cap.isEntrance || cap.isPit) entranceCaps.push_back(&cap);
        }
        std::vector<CaveCapsule> colCaps;
        colCaps.reserve(m_caveCapsules.size());

        static constexpr int kEdgeVerts[12][2] = {
            {0,1},{1,2},{2,3},{3,0},
            {4,5},{5,6},{6,7},{7,4},
            {0,4},{1,5},{2,6},{3,7}
        };

        const float stepXZ = m_gridSpacing;
        const float stepY = std::max(0.5f, m_gridSpacing);
        const float invStepXZ = 1.0f / stepXZ;
        const float gradH = std::clamp(stepXZ * 0.42f, 0.25f, 0.65f);

        auto buildMcVertex = [&](const Vector3& pos) -> Vertex {
            const float localSurf = sampleSurfPaddedAt(pos.x, pos.z);
            auto evalSolidGrad = [&](float qx, float qy, float qz) -> float {
                const float sY = sampleSurfPaddedAt(qx, qz);
                const float dSurf = sY - qy;
                const float dCave = evalCapsulesAirSdf(Vector3(qx, qy, qz), colCaps, sY, true);
                return combineSolidSdfExact(dSurf, dCave);
            };
            // -grad(solidSdf) points out of solid rock directly into open cave/sky air.
            const float gx = evalSolidGrad(pos.x - gradH, pos.y, pos.z) - evalSolidGrad(pos.x + gradH, pos.y, pos.z);
            const float gy = evalSolidGrad(pos.x, pos.y - gradH, pos.z) - evalSolidGrad(pos.x, pos.y + gradH, pos.z);
            const float gz = evalSolidGrad(pos.x, pos.y, pos.z - gradH) - evalSolidGrad(pos.x, pos.y, pos.z + gradH);
            Vector3 n(gx, gy, gz);
            const float nLen = n.length();
            n = (nLen > 1e-6f) ? (n * (1.0f / nLen)) : Vector3(0.0f, 1.0f, 0.0f);

            const float depth = std::max(localSurf - pos.y, 0.0f);

            Vertex v;
            v.px = pos.x;
            v.py = pos.y;
            v.pz = pos.z;
            v.nx = n.x;
            v.ny = n.y;
            v.nz = n.z;
            v.tu = (pos.x - m_originX) * invStepXZ * invW * TEXTURE_SIZE;
            v.tv = (pos.z - m_originZ) * invStepXZ * invD * TEXTURE_SIZE;

            if (depth <= 1.25f && !m_materialWeights.empty()) {
                const float fx = std::clamp((pos.x - m_originX) * invStepXZ, 0.0f, static_cast<float>(m_width - 1));
                const float fz = std::clamp((pos.z - m_originZ) * invStepXZ, 0.0f, static_cast<float>(m_depth - 1));
                const int lx0 = std::min(static_cast<int>(std::floor(fx)), m_width - 2);
                const int lz0 = std::min(static_cast<int>(std::floor(fz)), m_depth - 2);
                const float tx = fx - static_cast<float>(lx0);
                const float tz = fz - static_cast<float>(lz0);
                const auto& mw00 = m_materialWeights[static_cast<size_t>(lz0 * m_width + lx0)];
                const auto& mw10 = m_materialWeights[static_cast<size_t>(lz0 * m_width + (lx0 + 1))];
                const auto& mw01 = m_materialWeights[static_cast<size_t>((lz0 + 1) * m_width + lx0)];
                const auto& mw11 = m_materialWeights[static_cast<size_t>((lz0 + 1) * m_width + (lx0 + 1))];
                const float b0 = mw00.matTL * (1.0f - tx) + mw10.matTL * tx;
                const float b1 = mw01.matTL * (1.0f - tx) + mw11.matTL * tx;
                v.material1 = mw00.matBL;
                v.material2 = mw00.matBR;
                v.material3 = std::clamp(b0 * (1.0f - tz) + b1 * tz, 0.0f, 1.0f);
            }
            else {
                int m1 = rockMat;
                int m2 = groundMat;
                const float floorWeight = smoothstep(0.62f, 0.90f, n.y) * smoothstep(0.8f, 3.5f, depth);
                float blend = floorWeight * 0.45f;
                if (m1 > m2) {
                    std::swap(m1, m2);
                    blend = 1.0f - blend;
                }
                v.material1 = static_cast<float>(m1);
                v.material2 = static_cast<float>(m2);
                v.material3 = blend;
            }

            // Smooth daylight enters all entrance styles (pits, walk-in slopes, terraced bowls, drifts)
            // and matches surface brightness right at the rounded rim to prevent dark ring seams from afar.
            float skyVis = 0.06f;
            float entGlow = 0.0f;
            for (const CaveCapsule* ec : entranceCaps) {
                const float d = evalCapsuleDistance(pos, *ec);
                if (d < 5.0f) {
                    const float radial = 1.0f - smoothstep(-0.5f, 4.5f, d);
                    const float shaftFade = 1.0f - smoothstep(1.2f, 22.0f, depth);
                    entGlow = std::max(entGlow, radial * (0.30f + 0.70f * shaftFade));
                }
            }
            for (const auto& ent : m_caveEntrances) {
                const float dx = pos.x - ent.mouthPos.x;
                const float dy = pos.y - ent.mouthPos.y;
                const float dz = pos.z - ent.mouthPos.z;
                const float dist3 = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist3 < ent.mouthRadius + 18.0f) {
                    const float mouthLight = 1.0f - smoothstep(ent.mouthRadius * 0.5f, ent.mouthRadius + 18.0f, dist3);
                    entGlow = std::max(entGlow, mouthLight * 0.92f);
                }
            }
            const float rimGlow = 1.0f - smoothstep(0.15f, 4.2f, depth);
            skyVis = std::clamp(std::max(rimGlow, entGlow), 0.06f, 1.0f);
            if (depth <= 0.35f && n.y >= 0.50f) {
                skyVis = 1.0f;
            }
            v.skyVisibility = skyVis;
            return v;
        };

        for (int iz = 0; iz < m_depth - 1; ++iz) {
            const float z0 = m_originZ + static_cast<float>(iz) * stepXZ;
            const float z1 = z0 + stepXZ;
            for (int ix = 0; ix < m_width - 1; ++ix) {
                const float x0 = m_originX + static_cast<float>(ix) * stepXZ;
                const float x1 = x0 + stepXZ;
                const bool skippedSurf = (skipSurfQuad[static_cast<size_t>(iz * (m_width - 1) + ix)] != 0u);

                colCaps.clear();
                float colMinY = 1e6f;
                float colMaxY = -1e6f;
                for (const auto& cap : m_caveCapsules) {
                    if (cap.maxB.x < x0 - kCaveColPad || cap.minB.x > x1 + kCaveColPad ||
                        cap.maxB.z < z0 - kCaveColPad || cap.minB.z > z1 + kCaveColPad) {
                        continue;
                    }
                    colMinY = std::min(colMinY, cap.minB.y - 2.5f);
                    colMaxY = std::max(colMaxY, cap.maxB.y + 2.5f);
                    colCaps.push_back(cap);
                }
                if (colCaps.empty()) continue;

                const float s00 = m_heights[static_cast<size_t>(iz * m_width + ix)];
                const float s10 = m_heights[static_cast<size_t>(iz * m_width + (ix + 1))];
                const float s01 = m_heights[static_cast<size_t>((iz + 1) * m_width + ix)];
                const float s11 = m_heights[static_cast<size_t>((iz + 1) * m_width + (ix + 1))];
                const float maxSurfY = std::max(std::max(s00, s10), std::max(s01, s11));
                const float minSurfY = std::min(std::min(s00, s10), std::min(s01, s11));

                const int minIy = static_cast<int>(std::floor(colMinY / stepY));
                const int maxIy = static_cast<int>(std::ceil(std::min(colMaxY, maxSurfY + 2.0f) / stepY));

                for (int iy = minIy; iy < maxIy; ++iy) {
                    const float y0 = static_cast<float>(iy) * stepY;
                    const float y1 = y0 + stepY;

                    // On non-skipped surface quads, never emit cubes overlapping the grass surface above.
                    if (!skippedSurf && y0 > minSurfY - 1.25f) continue;

                    const Vector3 p[8] = {
                        Vector3(x0, y0, z0), Vector3(x1, y0, z0), Vector3(x1, y0, z1), Vector3(x0, y0, z1),
                        Vector3(x0, y1, z0), Vector3(x1, y1, z0), Vector3(x1, y1, z1), Vector3(x0, y1, z1)
                    };
                    const float cSurf[8] = { s00, s10, s11, s01, s00, s10, s11, s01 };

                    float dc[8];
                    float val[8];
                    int cubeIndex = 0;
                    float minDc = 1e6f;
                    for (int ci = 0; ci < 8; ++ci) {
                        dc[ci] = evalCapsulesAirSdf(p[ci], colCaps, cSurf[ci], true);
                        minDc = std::min(minDc, dc[ci]);
                        val[ci] = combineSolidSdfExact(cSurf[ci] - p[ci].y, dc[ci]);
                        if (val[ci] > 0.0f) {
                            cubeIndex |= (1 << ci);
                        }
                    }

                    const int edgeMask = kMcEdgeTable[cubeIndex];
                    if (edgeMask == 0) continue;
                    // On non-skipped surface quads, ignore pure surface air/ground crossings (already drawn above).
                    if (!skippedSurf && minDc >= 0.0f) continue;

                    Vector3 edgePts[12];
                    for (int ei = 0; ei < 12; ++ei) {
                        if ((edgeMask & (1 << ei)) == 0) continue;
                        const int a = kEdgeVerts[ei][0];
                        const int b = kEdgeVerts[ei][1];
                        const float va = val[a];
                        const float vb = val[b];
                        const float denom = vb - va;
                        const float t = (std::abs(denom) > 1e-6f) ? std::clamp(-va / denom, 0.0f, 1.0f) : 0.5f;
                        edgePts[ei] = p[a] + (p[b] - p[a]) * t;
                    }

                    for (int ti = 0; kMcTriTable[cubeIndex][ti] != -1; ti += 3) {
                        const int e0 = kMcTriTable[cubeIndex][ti];
                        const int e1 = kMcTriTable[cubeIndex][ti + 1];
                        const int e2 = kMcTriTable[cubeIndex][ti + 2];
                        const Vector3& a = edgePts[e0];
                        const Vector3& b = edgePts[e1];
                        const Vector3& c = edgePts[e2];
                        const Vector3 crossCheck = (c - a).cross(b - a);
                        if (crossCheck.lengthSquared() < 1e-9f) continue;

                        Vertex va = buildMcVertex(a);
                        Vertex vb = buildMcVertex(b);
                        Vertex vc = buildMcVertex(c);

                        const Vector3 avgN(va.nx + vb.nx + vc.nx, va.ny + vb.ny + vc.ny, va.nz + vb.nz + vc.nz);
                        // Enforce consistent GL_CW winding pointing from solid rock into open air.
                        if (crossCheck.dot(avgN) < 0.0f) {
                            std::swap(vb, vc);
                        }
                        pushSmoothTriangleTo(caveVertices, va, vb, vc);
                    }
                }
            }
        }
    }

    surfaceVertexCount = static_cast<unsigned int>(vertices.size());
    caveVertexCount = static_cast<unsigned int>(caveVertices.size());
    if (!caveVertices.empty()) {
        vertices.insert(vertices.end(), caveVertices.begin(), caveVertices.end());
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

void Terrain::drawSurface() const {
    if (!VAO || surfaceVertexCount == 0) return;
    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLES, 0, surfaceVertexCount);
    glBindVertexArray(0);
}

void Terrain::drawCaves() const {
    if (!VAO || caveVertexCount == 0) return;
    glBindVertexArray(VAO);
    glDrawArrays(GL_TRIANGLES, static_cast<GLint>(surfaceVertexCount), static_cast<GLsizei>(caveVertexCount));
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

float Terrain::sampleSurfPaddedAt(float worldX, float worldZ) const {
    if (m_surfPadded.empty()) {
        return getHeightAt(worldX, worldZ);
    }
    const int spW = m_width + 2;
    const int spD = m_depth + 2;
    const float fx = (worldX - m_originX) / m_gridSpacing + 1.0f;
    const float fz = (worldZ - m_originZ) / m_gridSpacing + 1.0f;
    const float cx = std::clamp(fx, 0.0f, static_cast<float>(spW - 1));
    const float cz = std::clamp(fz, 0.0f, static_cast<float>(spD - 1));
    const int x0 = std::min(static_cast<int>(std::floor(cx)), spW - 2);
    const int z0 = std::min(static_cast<int>(std::floor(cz)), spD - 2);
    const float tx = cx - static_cast<float>(x0);
    const float tz = cz - static_cast<float>(z0);
    const float h00 = m_surfPadded[static_cast<size_t>(z0 * spW + x0)];
    const float h10 = m_surfPadded[static_cast<size_t>(z0 * spW + (x0 + 1))];
    const float h01 = m_surfPadded[static_cast<size_t>((z0 + 1) * spW + x0)];
    const float h11 = m_surfPadded[static_cast<size_t>((z0 + 1) * spW + (x0 + 1))];
    const float h0 = h00 + (h10 - h00) * tx;
    const float h1 = h01 + (h11 - h01) * tx;
    return h0 + (h1 - h0) * tz;
}

bool Terrain::hasNearbyCaveAt(float worldX, float worldZ, float pad) const {
    if (!m_hasCaves || m_caveCapsules.empty()) return false;
    for (const auto& cap : m_caveCapsules) {
        if (worldX >= cap.minB.x - pad && worldX <= cap.maxB.x + pad &&
            worldZ >= cap.minB.z - pad && worldZ <= cap.maxB.z + pad) {
            return true;
        }
    }
    return false;
}

bool Terrain::sampleTerrainSdf(float worldX, float worldY, float worldZ, float& outSdf, Vector3* outNormalIntoAir) const {
    if (m_heights.empty()) return false;
    const float surfY = sampleSurfPaddedAt(worldX, worldZ);
    const float dSurf = surfY - worldY;
    if (!m_hasCaves || m_caveCapsules.empty()) {
        outSdf = dSurf;
        if (outNormalIntoAir) {
            const float eps = 0.25f;
            const float sL = sampleSurfPaddedAt(worldX - eps, worldZ);
            const float sR = sampleSurfPaddedAt(worldX + eps, worldZ);
            const float sD = sampleSurfPaddedAt(worldX, worldZ - eps);
            const float sU = sampleSurfPaddedAt(worldX, worldZ + eps);
            Vector3 n(sL - sR, 2.0f * eps, sD - sU);
            const float len = n.length();
            *outNormalIntoAir = (len > 1e-6f) ? (n * (1.0f / len)) : Vector3(0.0f, 1.0f, 0.0f);
        }
        return true;
    }

    const Vector3 p(worldX, worldY, worldZ);
    const float dCave = evalCapsulesAirSdf(p, m_caveCapsules, surfY, true);
    outSdf = combineSolidSdfExact(dSurf, dCave);

    if (outNormalIntoAir) {
        const float eps = 0.22f;
        auto evalField = [&](float qx, float qy, float qz) -> float {
            const float s = sampleSurfPaddedAt(qx, qz);
            const float dc = evalCapsulesAirSdf(Vector3(qx, qy, qz), m_caveCapsules, s, true);
            return combineSolidSdfExact(s - qy, dc);
        };
        const float gx = evalField(worldX - eps, worldY, worldZ) - evalField(worldX + eps, worldY, worldZ);
        const float gy = evalField(worldX, worldY - eps, worldZ) - evalField(worldX, worldY + eps, worldZ);
        const float gz = evalField(worldX, worldY, worldZ - eps) - evalField(worldX, worldY, worldZ + eps);
        Vector3 n(gx, gy, gz);
        const float len = n.length();
        *outNormalIntoAir = (len > 1e-6f) ? (n * (1.0f / len)) : Vector3(0.0f, 1.0f, 0.0f);
    }
    return true;
}

CaveColumn Terrain::sampleCaveColumn(float worldX, float worldZ) const {
    CaveColumn col;
    if (m_heights.empty() || m_width < 2 || m_depth < 2) {
        return col;
    }

    const float surfY = getHeightAt(worldX, worldZ);
    col.valid = true;
    col.surfaceY = surfY;
    col.caveFloor = surfY;
    col.caveCeil = surfY;

    if (!m_hasCaves || m_caveCapsules.empty()) {
        return col;
    }

    float minColY = 1e6f;
    float maxColY = -1e6f;
    bool hitCol = false;
    for (const auto& c : m_caveCapsules) {
        if (worldX >= c.minB.x - 2.0f && worldX <= c.maxB.x + 2.0f &&
            worldZ >= c.minB.z - 2.0f && worldZ <= c.maxB.z + 2.0f) {
            minColY = std::min(minColY, c.minB.y - 2.0f);
            maxColY = std::max(maxColY, c.maxB.y + 2.0f);
            hitCol = true;
        }
    }
    if (!hitCol) return col;

    const float dSurfCave = evalCapsulesAirSdf(Vector3(worldX, surfY, worldZ), m_caveCapsules, surfY, true);
    const bool openAtSurf = dSurfCave < 0.0f;

    // Scan downward from min(surfY, maxColY) to find the top-most cavity span along (worldX, worldZ).
    const float yStart = std::min(surfY + 0.5f, maxColY);
    const float yEnd = std::max(minColY, kCaveBedrockY);
    const float scanStep = 0.5f;
    bool insideAir = openAtSurf;
    float spanTop = surfY;
    float spanBot = surfY;
    bool foundSpan = openAtSurf;

    for (float y = yStart; y >= yEnd; y -= scanStep) {
        const float sdf = combineSolidSdfExact(surfY - y, evalCapsulesAirSdf(Vector3(worldX, y, worldZ), m_caveCapsules, surfY, true));
        if (sdf < 0.0f) {
            if (!insideAir) {
                insideAir = true;
                spanTop = y;
                foundSpan = true;
            }
            spanBot = y;
        }
        else if (insideAir) {
            spanBot = y + scanStep * 0.5f;
            break;
        }
    }

    if (foundSpan) {
        col.hasCave = true;
        col.isOpen = openAtSurf;
        col.caveCeil = openAtSurf ? surfY : std::min(spanTop, surfY);
        col.caveFloor = std::min(spanBot, col.caveCeil);
    }
    return col;
}

float Terrain::getFloorHeightAt(float worldX, float worldZ, float refY) const {
    const float surfY = getHeightAt(worldX, worldZ);
    if (!m_hasCaves || !hasNearbyCaveAt(worldX, worldZ, 2.0f)) {
        return surfY;
    }

    const float yTop = std::min(refY + 0.25f, surfY + 1.0f);
    const float sdfTop = combineSolidSdfExact(surfY - yTop,
        evalCapsulesAirSdf(Vector3(worldX, yTop, worldZ), m_caveCapsules, surfY, true));

    // If refY is above intact solid ground surface, use surface height directly.
    if (refY >= surfY - 0.1f && evalCapsulesAirSdf(Vector3(worldX, surfY, worldZ), m_caveCapsules, surfY, true) >= 0.0f) {
        return surfY;
    }

    const float yMin = std::max(m_caveMinY - 2.0f, kCaveBedrockY);
    float prevY = yTop;
    float prevSdf = sdfTop;
    const float step = 0.45f;
    for (float y = yTop - step; y >= yMin; y -= step) {
        const float sdf = combineSolidSdfExact(surfY - y,
            evalCapsulesAirSdf(Vector3(worldX, y, worldZ), m_caveCapsules, surfY, true));
        if (prevSdf <= 0.0f && sdf >= 0.0f) {
            // Refine floor crossing cleanly.
            float a = y;
            float b = prevY;
            for (int it = 0; it < 4; ++it) {
                const float mid = 0.5f * (a + b);
                const float ms = combineSolidSdfExact(surfY - mid,
                    evalCapsulesAirSdf(Vector3(worldX, mid, worldZ), m_caveCapsules, surfY, true));
                if (ms >= 0.0f) a = mid;
                else b = mid;
            }
            return 0.5f * (a + b);
        }
        prevY = y;
        prevSdf = sdf;
    }
    return surfY;
}

bool Terrain::isCaveEntranceAt(float worldX, float worldZ) const {
    if (!m_hasCaves || m_caveCapsules.empty()) {
        return false;
    }
    for (const auto& ent : m_caveEntrances) {
        const float dx = worldX - ent.mouthPos.x;
        const float dz = worldZ - ent.mouthPos.z;
        const float maxR = ent.mouthRadius + 5.5f;
        if (dx * dx + dz * dz <= maxR * maxR) {
            return true;
        }
    }
    for (const auto& cap : m_caveCapsules) {
        if (!cap.isPit && !cap.isEntrance) continue;
        const float dx = worldX - cap.a.x;
        const float dz = worldZ - cap.a.z;
        const float maxR = std::max(cap.ra, cap.rb) + 4.5f;
        if (dx * dx + dz * dz <= maxR * maxR) {
            return true;
        }
    }
    if (m_caveEntranceBlend.size() == m_heights.size()) {
        const int gx = std::clamp(static_cast<int>(std::round((worldX - m_originX) / m_gridSpacing)), 0, m_width - 1);
        const int gz = std::clamp(static_cast<int>(std::round((worldZ - m_originZ) / m_gridSpacing)), 0, m_depth - 1);
        if (m_caveEntranceBlend[static_cast<size_t>(gz * m_width + gx)] > 0.15f) {
            return true;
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
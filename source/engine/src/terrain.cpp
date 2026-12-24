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
constexpr float kCaveOpenEps = 0.06f;
constexpr float kCaveBedrockY = -96.0f;
constexpr float kMinRoofCover = 3.2f;
constexpr float kPi = 3.14159265358979323846f;
constexpr double kChamberCell = 115.0;
constexpr double kEntranceCell = 155.0;

constexpr int kSurfBlurRadius = 5;
constexpr int kEntranceBlurRadius = 4;
constexpr int kCaveBlurPasses = 1;

float quinticSmoothstep(float edge0, float edge1, float x) {
    const float denom = edge1 - edge0;
    if (std::abs(denom) <= 1e-6f) return (x >= edge1) ? 1.0f : 0.0f;
    const float t = std::clamp((x - edge0) / denom, 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// True circular/cylindrical cross-section: sqrt(1 - r^2) keeps steep curved walls without flat dumpling pinch.
float cylinderProfile(float normDist) {
    const float r = std::clamp(normDist, 0.0f, 1.0f);
    return std::sqrt(std::max(0.0f, 1.0f - r * r));
}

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
    const float foothillH = std::pow(foot01, 1.25f) * 20.0f;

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
    const float peakAmp = (params.amplitude > 60.0f) ? params.amplitude : 95.0f;

    // Stage 4: subtle rocky slope relief concentrated high on mountain sides.
    const float detail = (n.noise(wx * 0.020f + 7.1f, wz * 0.020f - 4.9f) * 0.65f
        + n.noise(wx * 0.040f - 3.3f, wz * 0.040f + 9.2f) * 0.35f) * 2.4f;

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

float smoothMaxZero(float a, float b, float k) {
    if (a <= 0.0f) return std::max(b, 0.0f);
    if (b <= 0.0f) return a;
    if (k <= 1e-6f) return std::max(a, b);
    const float kk = std::min(k, std::min(a, b) * 2.0f);
    const float h = std::max(kk - std::abs(a - b), 0.0f) / std::max(kk, 1e-6f);
    return std::max(a, b) + h * h * kk * 0.25f;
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

struct CaveSeeds {
    uint64_t warpX = 0;
    uint64_t warpZ = 0;
    uint64_t t1 = 0;
    uint64_t t2 = 0;
    uint64_t t3 = 0;
    uint64_t g1 = 0;
    uint64_t g2 = 0;
    uint64_t g3 = 0;
    uint64_t width = 0;
    uint64_t region = 0;
    uint64_t depth = 0;
    uint64_t chamberGrid = 0;
    uint64_t chamberWarp = 0;
    uint64_t entranceGrid = 0;
    uint64_t entranceWobble = 0;
    uint64_t detailFloor = 0;
    uint64_t detailCeil = 0;
    uint64_t outcropGate = 0;
    uint64_t outcropDetail = 0;
};

CaveSeeds makeCaveSeeds(int seed) {
    const uint64_t base = caveSplitMix64(static_cast<uint64_t>(static_cast<uint32_t>(seed)) ^ 0x517CC1B727220A95ULL);
    CaveSeeds s;
    s.warpX = caveSplitMix64(base ^ 0x243F6A8885A308D3ULL);
    s.warpZ = caveSplitMix64(base ^ 0x13198A2E03707344ULL);
    s.t1 = caveSplitMix64(base ^ 0xA4093822299F31D0ULL);
    s.t2 = caveSplitMix64(base ^ 0x082EFA98EC4E6C89ULL);
    s.t3 = caveSplitMix64(base ^ 0x452821E638D01377ULL);
    s.g1 = caveSplitMix64(base ^ 0xBE5466CF34E90C6CULL);
    s.g2 = caveSplitMix64(base ^ 0xC0AC29B7C97C50DDULL);
    s.g3 = caveSplitMix64(base ^ 0x3F84D5B5B5470917ULL);
    s.width = caveSplitMix64(base ^ 0x9216D5D98979FB1BULL);
    s.region = caveSplitMix64(base ^ 0xD1310BA698DFB5ACULL);
    s.depth = caveSplitMix64(base ^ 0x2FFD72DBD01ADFB7ULL);
    s.chamberGrid = caveSplitMix64(base ^ 0xB8E1AFED6A267E96ULL);
    s.chamberWarp = caveSplitMix64(base ^ 0xBA7C9045F12C7F99ULL);
    s.entranceGrid = caveSplitMix64(base ^ 0x24A19947B3916CF7ULL);
    s.entranceWobble = caveSplitMix64(base ^ 0x0801F2E2858EFC16ULL);
    s.detailFloor = caveSplitMix64(base ^ 0x636920D871574E69ULL);
    s.detailCeil = caveSplitMix64(base ^ 0xA458FEA3F4933D7EULL);
    s.outcropGate = caveSplitMix64(base ^ 0x7137449123EF65CDULL);
    s.outcropDetail = caveSplitMix64(base ^ 0xB5C0FBCFEC4D3B2FULL);
    return s;
}

// Returns cylindrical tunnel vertical half-height in METERS using gradient-normalized distance
// so tunnels stay truly round everywhere instead of pinching or flattening into wide pancakes.
float sampleTunnelHalfHeight(double wx, double wz, const CaveSeeds& s) {
    const double warpX = static_cast<double>(caveFbm2D(wx * 0.0085, wz * 0.0085, 2, s.warpX)) * 18.0;
    const double warpZ = static_cast<double>(caveFbm2D(wx * 0.0085, wz * 0.0085, 2, s.warpZ)) * 18.0;
    const double px = wx + warpX;
    const double pz = wz + warpZ;

    // Gentle organic radius modulation along the winding tube while keeping a clean cylindrical shape.
    const float ribGate = smoothstep(0.50f, 0.85f, caveFbm2D(wx * 0.014 - 9.0, wz * 0.014 + 15.0, 2, s.outcropGate));
    const float ribRidge = 1.0f - std::abs(caveValueNoise2D(wx * 0.048, wz * 0.048, s.outcropDetail));
    const float ribPinch = 1.0f - ribGate * ribRidge * ribRidge * 0.14f;

    const float widthMod = (0.90f + 0.22f * (0.5f + 0.5f * caveFbm2D(wx * 0.0075 + 13.0, wz * 0.0075 - 7.0, 2, s.width))) * ribPinch;
    const float regionMod = 0.86f + 0.28f * smoothstep(-0.35f, 0.35f, caveFbm2D(wx * 0.0028, wz * 0.0028, 2, s.region));

    auto evalCylBranch = [&](double bx, double bz, double freq, uint64_t seed, float baseR, float gate, float capEnd) -> float {
        if (gate <= 0.001f) return 0.0f;
        const float cap = cylinderProfile(1.0f - smoothstep(0.0f, capEnd, gate));
        const float effR = baseR * (0.45f + 0.55f * gate) * cap;
        if (effR <= 0.15f) return 0.0f;

        const float n0 = caveFbm2D(bx * freq, bz * freq, 2, seed);
        // Fast reject far from the tunnel centerline before taking finite-difference gradients.
        if (std::abs(n0) > effR * static_cast<float>(freq) * 4.2f + 0.015f) return 0.0f;

        constexpr double eps = 0.75;
        const float nx = caveFbm2D((bx + eps) * freq, bz * freq, 2, seed);
        const float nz = caveFbm2D(bx * freq, (bz + eps) * freq, 2, seed);
        const float gx = (nx - n0) * static_cast<float>(1.0 / eps);
        const float gz = (nz - n0) * static_cast<float>(1.0 / eps);
        // Floor gradient magnitude prevents saddle points from ballooning into flattened pancake caverns.
        const float gradLen = std::max(std::sqrt(gx * gx + gz * gz), static_cast<float>(freq * 0.48));
        const float distMeters = std::abs(n0) / gradLen;
        if (distMeters >= effR) return 0.0f;
        return std::sqrt(std::max(0.0f, effR * effR - distMeters * distMeters));
    };

    // Primary winding cylindrical spine.
    const float gate1 = smoothstep(-0.14f, 0.28f, caveFbm2D(wx * 0.0052 + 41.0, wz * 0.0052 - 17.0, 2, s.g1));
    const float r1 = evalCylBranch(px, pz, 0.0088, s.t1, 5.4f * widthMod * regionMod, gate1, 0.26f);

    // Secondary intersecting cylindrical branch rotated 58 degrees.
    const float gate2 = smoothstep(0.02f, 0.38f, caveFbm2D(wx * 0.0072 - 23.0, wz * 0.0072 + 53.0, 2, s.g2));
    float r2 = 0.0f;
    if (gate2 > 0.001f) {
        const double rx = px * 0.5299 - pz * 0.8480;
        const double rz = px * 0.8480 + pz * 0.5299;
        r2 = evalCylBranch(rx + 37.5 / 0.0108, rz - 19.2 / 0.0108, 0.0108, s.t2, 4.6f * widthMod * regionMod, gate2, 0.26f);
    }

    // Tertiary narrower cylindrical side offshoots rotated -34 degrees.
    const float gate3 = smoothstep(0.14f, 0.46f, caveFbm2D(wx * 0.0095 + 11.0, wz * 0.0095 + 67.0, 2, s.g3));
    float r3 = 0.0f;
    if (gate3 > 0.001f) {
        const double qx = px * 0.8290 + pz * 0.5592;
        const double qz = -px * 0.5592 + pz * 0.8290;
        r3 = evalCylBranch(qx - 15.0 / 0.0148, qz + 29.0 / 0.0148, 0.0148, s.t3, 3.9f * widthMod, gate3, 0.28f);
    }

    return smoothMaxZero(smoothMaxZero(r1, r2, 0.75f), r3, 0.65f);
}

float sampleTunnelStrength(double wx, double wz, const CaveSeeds& s) {
    return std::clamp(sampleTunnelHalfHeight(wx, wz, s) * (1.0f / 5.2f), 0.0f, 1.0f);
}

struct CaveChamber {
    float cx = 0.0f;
    float cz = 0.0f;
    float radiusX = 16.0f;
    float radiusZ = 16.0f;
    float cosYaw = 1.0f;
    float sinYaw = 0.0f;
    float floorDrop = 5.0f;
    float ceilRise = 9.0f;
    float targetCenterY = -22.0f;
    float pullMargin = 20.0f;
    float maxRadius = 36.0f;
    float warpPhase = 0.0f;
};

struct CaveEntrance {
    float mouthX = 0.0f;
    float mouthZ = 0.0f;
    float anchorX = 0.0f;
    float anchorZ = 0.0f;
    float dirX = 1.0f;
    float dirZ = 0.0f;
    float length = 36.0f;
    float halfWidth = 5.2f;
    float pitRadius = 8.4f;
    float pitDepth = 18.0f;
    float pitFloorY = -18.0f;
    float curvePhase = 0.0f;
    float curveAmp = 1.6f;
    float mouthRefY = 0.0f;
    float anchorCenterY = -20.0f;
    float anchorFloorY = -25.0f;
    float vestRadius = 9.5f;
    float minX = 0.0f;
    float maxX = 0.0f;
    float minZ = 0.0f;
    float maxZ = 0.0f;
};

void collectChambers(double qMinX, double qMinZ, double qMaxX, double qMaxZ,
    const CaveSeeds& s, std::vector<CaveChamber>& out) {
    out.clear();
    constexpr double kSearchPad = 92.0;
    const int64_t cxMin = static_cast<int64_t>(std::floor((qMinX - kSearchPad) / kChamberCell));
    const int64_t cxMax = static_cast<int64_t>(std::floor((qMaxX + kSearchPad) / kChamberCell));
    const int64_t czMin = static_cast<int64_t>(std::floor((qMinZ - kSearchPad) / kChamberCell));
    const int64_t czMax = static_cast<int64_t>(std::floor((qMaxZ + kSearchPad) / kChamberCell));

    for (int64_t cz = czMin; cz <= czMax; ++cz) {
        for (int64_t cx = cxMin; cx <= cxMax; ++cx) {
            const uint64_t h0 = caveHash2D(cx, cz, s.chamberGrid);
            const float roll = caveHashFloat(h0);
            if (roll < 0.28f) continue;

            const uint64_t h1 = caveSplitMix64(h0);
            const uint64_t h2 = caveSplitMix64(h1);
            const uint64_t h3 = caveSplitMix64(h2);
            const uint64_t h4 = caveSplitMix64(h3);
            const uint64_t h5 = caveSplitMix64(h4);

            const double baseX = (static_cast<double>(cx) + 0.24 + 0.52 * caveHashFloat(h1)) * kChamberCell;
            const double baseZ = (static_cast<double>(cz) + 0.24 + 0.52 * caveHashFloat(h2)) * kChamberCell;
            if (baseX + 90.0 < qMinX || baseX - 90.0 > qMaxX || baseZ + 90.0 < qMinZ || baseZ - 90.0 > qMaxZ) {
                continue;
            }

            // Nudge chamber center toward the strongest nearby tunnel so rooms connect into passages.
            double bestX = baseX;
            double bestZ = baseZ;
            float bestT = sampleTunnelStrength(baseX, baseZ, s);
            for (int k = 0; k < 8; ++k) {
                const float ang = static_cast<float>(k) * (0.25f * kPi) + caveHashFloat(h3) * 0.5f;
                const double candX = baseX + std::cos(ang) * 24.0;
                const double candZ = baseZ + std::sin(ang) * 24.0;
                const float t = sampleTunnelStrength(candX, candZ, s);
                if (t > bestT) {
                    bestT = t;
                    bestX = candX;
                    bestZ = candZ;
                }
            }

            CaveChamber ch;
            ch.cx = static_cast<float>(bestX);
            ch.cz = static_cast<float>(bestZ);
            const float yaw = caveHashFloat(h3) * 2.0f * kPi;
            ch.cosYaw = std::cos(yaw);
            ch.sinYaw = std::sin(yaw);
            const float aspect = 0.76f + 0.52f * caveHashFloat(h4);
            ch.warpPhase = caveHashFloat(h5) * 2.0f * kPi;

            const float sizeT = caveHashFloat(caveSplitMix64(h5));
            const float depthT = caveHashFloat(caveSplitMix64(h5 ^ 0x55AA33CCULL));

            float baseR = 12.0f;
            if (roll < 0.62f) {
                // Grand rounded spherical/ellipsoidal cavern.
                baseR = 13.5f + 7.5f * sizeT;
                ch.floorDrop = 7.5f + 4.2f * sizeT;
                ch.ceilRise = 9.2f + 5.0f * sizeT;
                ch.targetCenterY = -26.0f - 18.0f * depthT;
                ch.pullMargin = 22.0f;
            }
            else if (roll < 0.88f) {
                // Deep descending abyssal rounded grotto.
                baseR = 12.5f + 6.5f * sizeT;
                ch.floorDrop = 8.0f + 4.5f * sizeT;
                ch.ceilRise = 9.5f + 5.2f * sizeT;
                ch.targetCenterY = -46.0f - 34.0f * depthT;
                ch.pullMargin = 34.0f;
            }
            else {
                // Mid-level rounded alcove.
                baseR = 9.0f + 4.5f * sizeT;
                ch.floorDrop = 5.2f + 2.4f * sizeT;
                ch.ceilRise = 6.2f + 2.8f * sizeT;
                ch.targetCenterY = -18.0f - 12.0f * depthT;
                ch.pullMargin = 16.0f;
            }

            ch.radiusX = baseR * aspect;
            ch.radiusZ = baseR / std::max(aspect, 0.55f);
            ch.maxRadius = std::max(ch.radiusX, ch.radiusZ) * 1.18f + ch.pullMargin;

            if (ch.cx + ch.maxRadius < static_cast<float>(qMinX) ||
                ch.cx - ch.maxRadius > static_cast<float>(qMaxX) ||
                ch.cz + ch.maxRadius < static_cast<float>(qMinZ) ||
                ch.cz - ch.maxRadius > static_cast<float>(qMaxZ)) {
                continue;
            }
            out.push_back(ch);
        }
    }
}

float evaluateAmbientDepth(double wx, double wz, float surfaceY,
    const std::vector<CaveChamber>& chambers, const CaveSeeds& s) {
    const float depthNoise = caveFbm2D(wx * 0.0040 - 5.3, wz * 0.0040 + 19.1, 3, s.depth);
    const float abyssNoise = caveFbm2D(wx * 0.0020 + 27.4, wz * 0.0020 - 14.8, 2, s.region);
    const float abyssDrop = smoothstep(-0.10f, 0.55f, abyssNoise) * 34.0f;
    const float refSurf = std::clamp(surfaceY, -12.0f, 26.0f);
    float deepCenter = -19.0f + refSurf * 0.20f + depthNoise * 18.0f - abyssDrop;

    float pullSum = 0.0f;
    float weightedTarget = 0.0f;
    float maxPull = 0.0f;
    for (const auto& ch : chambers) {
        const float dx = static_cast<float>(wx) - ch.cx;
        const float dz = static_cast<float>(wz) - ch.cz;
        const float lx = (dx * ch.cosYaw - dz * ch.sinYaw) / std::max(ch.radiusX, 1.0f);
        const float lz = (dx * ch.sinYaw + dz * ch.cosYaw) / std::max(ch.radiusZ, 1.0f);
        const float normD = std::sqrt(lx * lx + lz * lz);
        const float avgR = 0.5f * (ch.radiusX + ch.radiusZ);
        const float outerNorm = 1.0f + ch.pullMargin / std::max(avgR, 1.0f);
        if (normD >= outerNorm) continue;
        const float p = smoothstep(outerNorm, 0.30f, normD);
        weightedTarget += ch.targetCenterY * p;
        pullSum += p;
        maxPull = std::max(maxPull, p);
    }
    if (pullSum > 1e-5f) {
        const float avgTarget = weightedTarget / pullSum;
        deepCenter = deepCenter + (avgTarget - deepCenter) * maxPull;
    }

    // Softly keep underground tunnel centers beneath low valleys so only sculpted entrances breach the surface.
    deepCenter = smoothMin(deepCenter, surfaceY - 11.2f, 3.5f);
    return std::max(deepCenter, kCaveBedrockY + 5.5f);
}

template <typename SurfFn>
void collectEntrances(double qMinX, double qMinZ, double qMaxX, double qMaxZ,
    const CaveSeeds& s, SurfFn&& sampleSurf, std::vector<CaveEntrance>& out) {
    out.clear();
    constexpr double kSearchPad = 162.0;
    const int64_t cxMin = static_cast<int64_t>(std::floor((qMinX - kSearchPad) / kEntranceCell));
    const int64_t cxMax = static_cast<int64_t>(std::floor((qMaxX + kSearchPad) / kEntranceCell));
    const int64_t czMin = static_cast<int64_t>(std::floor((qMinZ - kSearchPad) / kEntranceCell));
    const int64_t czMax = static_cast<int64_t>(std::floor((qMaxZ + kSearchPad) / kEntranceCell));

    std::vector<CaveChamber> localChambers;
    for (int64_t cz = czMin; cz <= czMax; ++cz) {
        for (int64_t cx = cxMin; cx <= cxMax; ++cx) {
            const uint64_t h0 = caveHash2D(cx, cz, s.entranceGrid);
            if (caveHashFloat(h0) > 0.58f) continue;

            const uint64_t h1 = caveSplitMix64(h0);
            const uint64_t h2 = caveSplitMix64(h1);
            const uint64_t h3 = caveSplitMix64(h2);
            const uint64_t h4 = caveSplitMix64(h3);
            const uint64_t h5 = caveSplitMix64(h4);

            const double baseX = (static_cast<double>(cx) + 0.22 + 0.56 * caveHashFloat(h1)) * kEntranceCell;
            const double baseZ = (static_cast<double>(cz) + 0.22 + 0.56 * caveHashFloat(h2)) * kEntranceCell;
            if (std::hypot(baseX, baseZ) < 62.0) continue;

            // Quick reject before snapping toward tunnels.
            if (baseX + 154.0 < qMinX || baseX - 154.0 > qMaxX ||
                baseZ + 154.0 < qMinZ || baseZ - 154.0 > qMaxZ) {
                continue;
            }

            // Snap underground anchor to the strongest nearby tunnel so every entrance leads into real caves.
            double ax = baseX;
            double az = baseZ;
            float bestT = sampleTunnelStrength(baseX, baseZ, s);
            const float ringPhase = caveHashFloat(h3) * 2.0f * kPi;
            for (int ring = 1; ring <= 2; ++ring) {
                const double r = (ring == 1) ? 20.0 : 38.0;
                for (int k = 0; k < 8; ++k) {
                    const double ang = static_cast<double>(ringPhase) + static_cast<double>(k) * (0.25 * kPi) + static_cast<double>(ring) * 0.35;
                    const double candX = baseX + std::cos(ang) * r;
                    const double candZ = baseZ + std::sin(ang) * r;
                    const float t = sampleTunnelStrength(candX, candZ, s);
                    if (t > bestT) {
                        bestT = t;
                        ax = candX;
                        az = candZ;
                    }
                }
            }
            if (bestT < 0.19f) continue;
            if (std::hypot(ax, az) < 48.0) continue;

            // Max reach from anchor is maxLength (68) + margin (42) = 110m.
            if (ax + 112.0 < qMinX || ax - 112.0 > qMaxX ||
                az + 112.0 < qMinZ || az - 112.0 > qMaxZ) {
                continue;
            }

            // Choose an orientation facing away from dense tunnels and away from the origin spawn.
            const float baseYaw = caveHashFloat(h4) * 2.0f * kPi;
            float bestYaw = baseYaw;
            float bestScore = 1e9f;
            for (int k = 0; k < 6; ++k) {
                const float yaw = baseYaw + static_cast<float>(k) * (kPi / 3.0f);
                const double candMx = ax - std::cos(yaw) * 38.0;
                const double candMz = az - std::sin(yaw) * 38.0;
                const double distOrigin = std::hypot(candMx, candMz);
                float score = sampleTunnelStrength(candMx, candMz, s);
                if (distOrigin < 54.0) score += 10.0f;
                if (score < bestScore) {
                    bestScore = score;
                    bestYaw = yaw;
                }
            }

            const float dirX = std::cos(bestYaw);
            const float dirZ = std::sin(bestYaw);

            auto sampleAvgMouthY = [&](float mx, float mz) -> float {
                float sum = sampleSurf(mx, mz) * 2.0f;
                sum += sampleSurf(mx + 8.0f, mz);
                sum += sampleSurf(mx - 8.0f, mz);
                sum += sampleSurf(mx, mz + 8.0f);
                sum += sampleSurf(mx, mz - 8.0f);
                return sum * (1.0f / 6.0f);
            };

            // Place the open deep pit a clean distance from the underground tunnel anchor.
            const float halfWidth = 4.9f + 0.9f * caveHashFloat(h5);
            const float pitRadius = 7.8f + 1.8f * caveHashFloat(caveSplitMix64(h5 ^ 0x3377AA55ULL));
            const float pitDepth = 15.5f + 5.5f * caveHashFloat(caveSplitMix64(h5 ^ 0x99887766ULL));
            const float length = 26.0f + 16.0f * caveHashFloat(caveSplitMix64(h5 ^ 0x55AA1122ULL));
            const float mx = static_cast<float>(ax) - dirX * length;
            const float mz = static_cast<float>(az) - dirZ * length;
            if (std::hypot(mx, mz) < 52.0f) continue;
            if (std::hypot(0.5 * (mx + ax), 0.5 * (mz + az)) < 42.0f) continue;

            const float minX = std::min(mx, static_cast<float>(ax)) - 36.0f;
            const float maxX = std::max(mx, static_cast<float>(ax)) + 36.0f;
            const float minZ = std::min(mz, static_cast<float>(az)) - 36.0f;
            const float maxZ = std::max(mz, static_cast<float>(az)) + 36.0f;
            if (maxX < static_cast<float>(qMinX) || minX > static_cast<float>(qMaxX) ||
                maxZ < static_cast<float>(qMinZ) || minZ > static_cast<float>(qMaxZ)) {
                continue;
            }

            const float mouthRefY = sampleAvgMouthY(mx, mz);
            const float anchorSurfY = sampleSurf(static_cast<float>(ax), static_cast<float>(az));
            collectChambers(ax - 2.0, az - 2.0, ax + 2.0, az + 2.0, s, localChambers);

            // Guarantee thick rock cover above the cylindrical cave portal opening inside the pit wall.
            const float minCoverDrop = 2.0f * halfWidth + kMinRoofCover + 2.6f;
            const float maxPitFloorY = mouthRefY - std::max(pitDepth, minCoverDrop);
            const float pitFloorY = std::max(maxPitFloorY, kCaveBedrockY + 8.0f);

            float anchorCenterY = evaluateAmbientDepth(ax, az, anchorSurfY, localChambers, s);
            anchorCenterY = std::clamp(anchorCenterY, kCaveBedrockY + 6.5f, pitFloorY + halfWidth - 0.5f);
            float anchorFloorY = std::max(anchorCenterY - halfWidth, kCaveBedrockY + 4.0f);
            anchorFloorY = std::min(anchorFloorY, pitFloorY - 1.5f);
            anchorCenterY = anchorFloorY + halfWidth;

            CaveEntrance e;
            e.mouthX = mx;
            e.mouthZ = mz;
            e.anchorX = static_cast<float>(ax);
            e.anchorZ = static_cast<float>(az);
            e.dirX = dirX;
            e.dirZ = dirZ;
            e.length = length;
            e.halfWidth = halfWidth;
            e.pitRadius = pitRadius;
            e.pitDepth = std::max(mouthRefY - pitFloorY, 14.0f);
            e.pitFloorY = pitFloorY;
            e.curvePhase = caveHashFloat(caveSplitMix64(h5)) * 2.0f * kPi;
            e.curveAmp = 1.0f + 0.9f * caveHashFloat(caveSplitMix64(h5 ^ 0x11223344ULL));
            e.mouthRefY = mouthRefY;
            e.anchorFloorY = anchorFloorY;
            e.anchorCenterY = anchorCenterY;
            e.vestRadius = 8.5f + 2.2f * caveHashFloat(caveSplitMix64(h5 ^ 0xABCDEF01ULL));
            e.minX = minX;
            e.maxX = maxX;
            e.minZ = minZ;
            e.maxZ = maxZ;
            out.push_back(e);
        }
    }
}

void evaluateEntranceLocal(const CaveEntrance& e, float wx, float wz,
    float& outU, float& outV, float& outLocalHalfW) {
    const float dx = wx - e.mouthX;
    const float dz = wz - e.mouthZ;
    outU = dx * e.dirX + dz * e.dirZ;
    const float vRaw = -dx * e.dirZ + dz * e.dirX;
    const float bendFade = smoothstep(e.pitRadius * 0.5f, e.pitRadius + 10.0f, outU);
    const float bend = std::sin(outU * 0.095f + e.curvePhase) * e.curveAmp * bendFade;
    outV = vRaw - bend;
    const float portalFlare = 1.0f - smoothstep(0.0f, e.pitRadius + 4.0f, outU);
    outLocalHalfW = e.halfWidth * (1.0f + 0.12f * portalFlare);
}

void applyEntranceSurfaceSculpt(float wx, float wz, const std::vector<CaveEntrance>& entrances,
    float& ioSurfY, float& outSmoothMask, float& outMatBlend) {
    float levelWeightSum = 0.0f;
    float levelTargetSum = 0.0f;
    float maxLevelWeight = 0.0f;
    float sculptDelta = 0.0f;
    outSmoothMask = 0.0f;
    outMatBlend = 0.0f;

    for (const auto& e : entrances) {
        if (wx < e.minX || wx > e.maxX || wz < e.minZ || wz > e.maxZ) continue;
        const float dx = wx - e.mouthX;
        const float dz = wz - e.mouthZ;
        const float pDist = std::sqrt(dx * dx + dz * dz);
        const float outerR = e.pitRadius + 22.0f;
        if (pDist > outerR) continue;

        // Smooth circular halo around the sinkhole rim so edges stay rounded.
        const float rimSmooth = 1.0f - quinticSmoothstep(e.pitRadius - 2.0f, e.pitRadius + 14.0f, pDist);
        outSmoothMask = std::max(outSmoothMask, rimSmooth);

        // Gently level surrounding ground toward the pit rim reference height.
        const float lw = (1.0f - quinticSmoothstep(e.pitRadius + 2.0f, outerR, pDist)) * 0.88f;
        if (lw > 1e-4f) {
            levelWeightSum += lw;
            levelTargetSum += e.mouthRefY * lw;
            maxLevelWeight = std::max(maxLevelWeight, lw);
        }

        // Subtle sunken lip funneling gently toward the deep vertical pit edge.
        const float lipDip = 1.0f - quinticSmoothstep(e.pitRadius * 0.65f, e.pitRadius + 7.5f, pDist);
        sculptDelta -= 1.35f * lipDip;

        // Organic rock collar encircling the pit opening and fading softly into biome ground.
        const float ang = std::atan2(dz, dx);
        const float edgeJitter = (std::sin(ang * 3.0f + e.curvePhase) * 1.15f
            + std::cos(ang * 5.0f - e.curvePhase * 1.4f) * 0.65f);
        const float matMask = 1.0f - smoothstep(e.pitRadius + 1.2f, e.pitRadius + 9.0f + edgeJitter, pDist);
        outMatBlend = std::max(outMatBlend, matMask);
    }

    if (levelWeightSum > 1e-4f) {
        const float targetY = levelTargetSum / levelWeightSum;
        ioSurfY = ioSurfY + (targetY - ioSurfY) * maxLevelWeight;
    }
    ioSurfY += sculptDelta;
}

void evaluateCaveRaw(float worldX, float worldZ, float surfaceY,
    const std::vector<CaveChamber>& chambers,
    const std::vector<CaveEntrance>& entrances,
    const CaveSeeds& s,
    float& outFloorY, float& outCeilY, float& outMouthGlow, float& outMouthRel) {
    const double wx = static_cast<double>(worldX);
    const double wz = static_cast<double>(worldZ);

    const float distFromOrigin = std::sqrt(worldX * worldX + worldZ * worldZ);
    const float spawnSafe = smoothstep(22.0f, 40.0f, distFromOrigin);

    const float ambTunnelR = sampleTunnelHalfHeight(wx, wz, s);

    // Evaluate organic rounded ellipsoidal chambers and deep grottos.
    float chamberFloorDrop = 0.0f;
    float chamberCeilRise = 0.0f;
    float chamberMaskMax = 0.0f;
    for (const auto& ch : chambers) {
        const float dx = worldX - ch.cx;
        const float dz = worldZ - ch.cz;
        const float lx = (dx * ch.cosYaw - dz * ch.sinYaw) / std::max(ch.radiusX, 1.0f);
        const float lz = (dx * ch.sinYaw + dz * ch.cosYaw) / std::max(ch.radiusZ, 1.0f);
        const float normD = std::sqrt(lx * lx + lz * lz);
        if (normD >= 1.22f) continue;

        const float angWarp = std::sin(std::atan2(lz, lx) * 3.0f + ch.warpPhase) * 0.05f;
        const float noiseWarp = caveValueNoise2D(wx * 0.055 + ch.warpPhase, wz * 0.055 - ch.warpPhase, s.chamberWarp) * 0.06f;
        const float d = std::max(0.0f, normD + angWarp + noiseWarp);
        const float m = cylinderProfile(d);
        if (m <= 0.001f) continue;

        chamberMaskMax = std::max(chamberMaskMax, m);
        chamberFloorDrop = smoothMaxZero(chamberFloorDrop, ch.floorDrop * m, 0.8f);
        chamberCeilRise = smoothMaxZero(chamberCeilRise, ch.ceilRise * m, 0.8f);
    }

    const float ambCenter = evaluateAmbientDepth(wx, wz, surfaceY, chambers, s);
    // Symmetric floor/ceiling half-heights produce true cylindrical tunnel cross-sections.
    float ambFloorHalf = smoothMaxZero(ambTunnelR, chamberFloorDrop, 0.70f) * spawnSafe;
    float ambCeilHalf = smoothMaxZero(ambTunnelR, chamberCeilRise, 0.70f) * spawnSafe;
    const float ambMask = std::max(std::clamp(ambTunnelR * (1.0f / 5.0f), 0.0f, 1.0f), chamberMaskMax);

    // Combine deep open pit entrances transitioning horizontally into cylindrical cave tunnels.
    float entZoneMax = 0.0f;
    float entZoneSum = 0.0f;
    float entMidSum = 0.0f;
    float entFloorHalf = 0.0f;
    float entCeilHalf = 0.0f;
    float entOpenLift = 0.0f;
    float entOpenAllow = 0.0f;
    float entMouthQuiet = 0.0f;
    float pitCarveFloorY = surfaceY;
    float pitCarveWeight = 0.0f;
    outMouthGlow = 0.0f;
    outMouthRel = 0.0f;

    for (const auto& e : entrances) {
        if (worldX < e.minX || worldX > e.maxX || worldZ < e.minZ || worldZ > e.maxZ) continue;
        float u = 0.0f, v = 0.0f, halfW = 0.0f;
        evaluateEntranceLocal(e, worldX, worldZ, u, v, halfW);
        const float dx = worldX - e.mouthX;
        const float dz = worldZ - e.mouthZ;
        const float pDist = std::sqrt(dx * dx + dz * dz);
        if (pDist > e.pitRadius + 20.0f && (u < -e.pitRadius - 4.0f || u > e.length + 18.0f || std::abs(v) > halfW + 18.0f)) {
            continue;
        }

        // Organic wobble keeps the sinkhole pit and connecting tunnel looking carved from natural rock.
        const float rimWobble = caveValueNoise2D(wx * 0.11 + e.curvePhase, wz * 0.11 - e.curvePhase, s.entranceWobble) * 0.85f;
        const float effPitR = std::max(5.5f, e.pitRadius + rimWobble);
        const float pNorm = pDist / effPitR;

        // Steep-walled deep pit shaft plunging directly down to pitFloorY, flush at rim (pNorm == 1).
        if (pNorm < 1.0f) {
            const float shaftShape = std::pow(std::max(0.0f, 1.0f - pNorm * pNorm), 0.34f);
            const float pitY = surfaceY + (e.pitFloorY - surfaceY) * shaftShape;
            if (pitCarveWeight <= 0.0f || pitY < pitCarveFloorY) {
                pitCarveFloorY = pitY;
            }
            pitCarveWeight = 1.0f;
        }

        // Connecting cylindrical cave tunnel starting at the bottom of the pit and running to anchorX/anchorZ.
        const float av = std::abs(v);
        const float wallWobble = caveValueNoise2D(wx * 0.085, wz * 0.085, s.entranceWobble) * 0.25f * smoothstep(e.pitRadius * 0.5f, e.pitRadius + 8.0f, u);
        const float effHalfW = std::max(3.6f, halfW + wallWobble);
        const float vCyl = cylinderProfile(av / effHalfW);

        // Ramp the tunnel gently inside the pit wall so outer rim vertices stay strictly solid at surfaceY.
        const float tunnelU = smoothstep(effPitR * 0.15f, effPitR * 0.65f, u)
            * (1.0f - smoothstep(e.length - 3.0f, e.length + 7.0f, u));
        const float tunnelProfile = tunnelU * vCyl;

        // Rounded spherical vestibule joining the entrance cylinder into the ambient tunnel network.
        const float vdx = worldX - e.anchorX;
        const float vdz = worldZ - e.anchorZ;
        const float vDist = std::sqrt(vdx * vdx + vdz * vdz);
        const float vestMask = cylinderProfile(vDist / std::max(e.vestRadius, 1.0f));

        const float combinedProfile = smoothMaxZero(tunnelProfile, vestMask, 0.14f);

        const float slopeT = std::clamp(u / std::max(e.length, 1.0f), 0.0f, 1.0f);
        const float smoothT = slopeT * slopeT * (3.0f - 2.0f * slopeT);
        const float tunnelFloorY = std::max(e.pitFloorY + (e.anchorFloorY - e.pitFloorY) * smoothT, kCaveBedrockY + 2.0f);
        const float tunnelMidY = tunnelFloorY + effHalfW;
        const float tunnelHalf = effHalfW * combinedProfile;

        entFloorHalf = smoothMaxZero(entFloorHalf, tunnelHalf, 0.45f);
        entCeilHalf = smoothMaxZero(entCeilHalf, tunnelHalf, 0.45f);

        // Keep the entire pit shaft cleanly open to the sky while keeping a solid overhang over the cave portal.
        const float pitOpen = 1.0f - smoothstep(effPitR - 0.55f, effPitR + 0.50f, pDist);
        entOpenLift = std::max(entOpenLift, pitOpen);

        const float portalCoverCut = smoothstep(effPitR * 0.62f, effPitR * 0.96f, u)
            * (1.0f - smoothstep(effHalfW + 0.8f, effHalfW + 3.2f, av));
        const float pitAllowCollar = (1.0f - smoothstep(effPitR + 1.8f, effPitR + 4.5f, pDist)) * (1.0f - portalCoverCut);
        entOpenAllow = std::max(entOpenAllow, pitAllowCollar);

        // Quiet stray ambient tunnels around the pit walls so random tunnels don't slice through the pit rim.
        const float quietPit = 1.0f - smoothstep(effPitR + 3.5f, effPitR + 13.0f, pDist);
        const float quietPortalPass = smoothstep(effPitR * 0.45f, effPitR + 2.5f, u)
            * (1.0f - smoothstep(effHalfW + 2.0f, effHalfW + 6.0f, av));
        entMouthQuiet = std::max(entMouthQuiet, quietPit * (1.0f - quietPortalPass));

        const float zPit = (1.0f - smoothstep(effPitR + 3.5f, effPitR + 12.0f, pDist));
        const float zTunnel = smoothstep(effPitR * 0.20f, effPitR * 0.70f, u) * (1.0f - smoothstep(e.length - 5.0f, e.length + 12.0f, u))
            * (1.0f - smoothstep(effHalfW + 6.0f, effHalfW + 12.0f, av));
        const float zWeight = std::max(std::max(zPit, zTunnel), vestMask * 0.90f);
        if (zWeight > 1e-4f) {
            // Keep centerY flush with surfaceY on the outer pit rim ring so wall edges meet surface cleanly.
            const float tunnelActive = smoothstep(effPitR * 0.20f, effPitR * 0.75f, u)
                * (1.0f - smoothstep(effHalfW + 2.0f, effHalfW + 7.0f, av));
            const float localMid = surfaceY + (tunnelMidY - surfaceY) * std::max(tunnelActive, vestMask);
            entZoneSum += zWeight;
            entMidSum += localMid * zWeight;
            entZoneMax = std::max(entZoneMax, zWeight);
        }

        // Surface-relative smoothing around the pit rim keeps rim floor flush with surface height.
        const float relPit = 1.0f - smoothstep(effPitR + 0.5f, effPitR + 5.5f, pDist);
        outMouthRel = std::max(outMouthRel, relPit * (1.0f - portalCoverCut));

        // Daylight falls straight down into the pit and spills deep into the horizontal cave mouth.
        const float glowPit = 1.0f - smoothstep(effPitR * 0.5f, effPitR + 2.0f, pDist);
        const float glowTunnel = smoothstep(0.0f, effPitR * 0.6f, u)
            * (1.0f - smoothstep(effPitR + 4.0f, effPitR + 26.0f, u))
            * (1.0f - smoothstep(effHalfW + 1.5f, effHalfW + 4.0f, av));
        outMouthGlow = std::max(outMouthGlow, std::max(glowPit * 0.95f, glowTunnel * 0.72f));
    }

    ambFloorHalf *= (1.0f - entMouthQuiet);
    ambCeilHalf *= (1.0f - entMouthQuiet);

    float centerY = ambCenter;
    if (entZoneSum > 1e-4f) {
        const float avgEntMid = entMidSum / entZoneSum;
        centerY = centerY + (avgEntMid - centerY) * entZoneMax;
    }
    centerY = std::min(centerY, surfaceY);

    float floorHalf = smoothMaxZero(ambFloorHalf, entFloorHalf, 0.45f);
    float ceilHalf = smoothMaxZero(ambCeilHalf, entCeilHalf, 0.45f);

    const float detailWeight = smoothstep(0.20f, 0.65f, std::max(ambMask * spawnSafe, std::min(floorHalf * 0.25f, 1.0f)))
        * (1.0f - entMouthQuiet);
    const float floorDetail = (detailWeight > 0.001f)
        ? (caveFbm2D(wx * 0.044, wz * 0.044, 2, s.detailFloor) * 0.14f * detailWeight)
        : 0.0f;
    const float ceilDetail = (detailWeight > 0.001f)
        ? (caveFbm2D(wx * 0.042 + 5.2, wz * 0.042 - 8.7, 2, s.detailCeil) * 0.18f * detailWeight)
        : 0.0f;

    // Subtle rocky ribs/ledges preserve the clean cylindrical cross-section.
    const float outcropMask = smoothstep(0.45f, 0.78f,
        caveFbm2D(wx * 0.017 + 7.3, wz * 0.017 - 11.4, 2, s.outcropGate))
        * (1.0f - entMouthQuiet) * spawnSafe;
    float ceilSpur = 0.0f;
    float floorSpur = 0.0f;
    if (outcropMask > 0.001f) {
        const float cRaw = 1.0f - std::abs(caveValueNoise2D(wx * 0.068 + 3.1, wz * 0.068 - 5.7, s.outcropDetail));
        const float fRaw = 1.0f - std::abs(caveValueNoise2D(wx * 0.056 - 9.4, wz * 0.056 + 4.2, s.outcropDetail ^ 0xA5A5ULL));
        ceilSpur = outcropMask * (cRaw * cRaw * cRaw) * smoothstep(2.8f, 4.6f, ceilHalf) * 0.65f;
        floorSpur = outcropMask * (fRaw * fRaw) * smoothstep(2.6f, 4.2f, floorHalf) * 0.35f;
    }

    float floorY = centerY - floorHalf + floorDetail + floorSpur;
    float ceilY = centerY + ceilHalf + ceilDetail - ceilSpur;

    // Merge the steep open pit shaft directly into the cave floor so the pit continues seamlessly as a tunnel.
    if (pitCarveWeight > 0.001f) {
        floorY = std::min(floorY, pitCarveFloorY);
        if (entOpenLift > 0.01f) {
            ceilY = std::max(ceilY, surfaceY + 1.25f * entOpenLift);
        }
    }

    const float maxRoofY = surfaceY - kMinRoofCover * (1.0f - entOpenAllow);
    ceilY = std::min(ceilY, maxRoofY);
    ceilY += 1.25f * entOpenLift;

    floorY = std::max(floorY, kCaveBedrockY);
    floorY = std::min(floorY, surfaceY);
    if (ceilY < floorY) {
        const float mid = 0.5f * (floorY + ceilY);
        floorY = mid;
        ceilY = mid;
    }

    outFloorY = floorY;
    outCeilY = ceilY;
}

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

void separableBinomial121(std::vector<float>& grid, std::vector<float>& tmp, int w, int d, int margin) {
    for (int z = margin - 1; z <= d - margin; ++z) {
        const int row = z * w;
        for (int x = margin; x <= w - 1 - margin; ++x) {
            tmp[static_cast<size_t>(row + x)] =
                0.25f * grid[static_cast<size_t>(row + x - 1)] +
                0.50f * grid[static_cast<size_t>(row + x)] +
                0.25f * grid[static_cast<size_t>(row + x + 1)];
        }
    }
    for (int z = margin; z <= d - 1 - margin; ++z) {
        const int row = z * w;
        for (int x = margin; x <= w - 1 - margin; ++x) {
            grid[static_cast<size_t>(row + x)] =
                0.25f * tmp[static_cast<size_t>((z - 1) * w + x)] +
                0.50f * tmp[static_cast<size_t>(row + x)] +
                0.25f * tmp[static_cast<size_t>((z + 1) * w + x)];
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
                    if (height < 14.0f) localMatIdx = 0;
                    else if (height < 48.0f) localMatIdx = 1;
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
    const int cavePad = cavesOn ? (kCaveBlurPasses + 1) : 1;

    CaveSeeds seeds;
    std::vector<CaveEntrance> entrances;
    if (cavesOn) {
        seeds = makeCaveSeeds(seed);
        const int entFootprint = cavePad + kEntranceBlurRadius;
        const double qMinX = static_cast<double>(baseGx - entFootprint) * static_cast<double>(m_gridSpacing);
        const double qMinZ = static_cast<double>(baseGz - entFootprint) * static_cast<double>(m_gridSpacing);
        const double qMaxX = static_cast<double>(baseGx + (m_width - 1) + entFootprint) * static_cast<double>(m_gridSpacing);
        const double qMaxZ = static_cast<double>(baseGz + (m_depth - 1) + entFootprint) * static_cast<double>(m_gridSpacing);
        collectEntrances(qMinX, qMinZ, qMaxX, qMaxZ, seeds,
            [this](float wx, float wz) { return sampleUnblurredSurfaceHeight(wx, wz); },
            entrances);
    }

    const bool hasEntrances = !entrances.empty();
    const int surfValidPad = hasEntrances ? (cavePad + kEntranceBlurRadius) : cavePad;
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

    const size_t vertCount = static_cast<size_t>(m_width) * static_cast<size_t>(m_depth);
    std::vector<float> pendingEntranceBlend;
    bool anyEntranceBlend = false;

    if (hasEntrances) {
        std::vector<float> smoothMask(padCount, 0.0f);
        pendingEntranceBlend.assign(vertCount, 0.0f);

        for (int pz = svMinZ; pz <= svMaxZ; ++pz) {
            const int lz = pz - halo;
            const float worldZ = static_cast<float>(baseGz + lz) * m_gridSpacing;
            const size_t row = static_cast<size_t>(pz * padW);
            for (int px = svMinX; px <= svMaxX; ++px) {
                const int lx = px - halo;
                const float worldX = static_cast<float>(baseGx + lx) * m_gridSpacing;
                const size_t pIdx = row + static_cast<size_t>(px);
                float sm = 0.0f;
                float mb = 0.0f;
                applyEntranceSurfaceSculpt(worldX, worldZ, entrances, surfPad[pIdx], sm, mb);
                smoothMask[pIdx] = sm;
                if (lx >= 0 && lx < m_width && lz >= 0 && lz < m_depth && mb > 0.0f) {
                    pendingEntranceBlend[static_cast<size_t>(lz * m_width + lx)] = mb;
                    anyEntranceBlend = true;
                }
            }
        }

        // Extra localized Gaussian smoothing softens terrain slopes right around cave entrances.
        std::vector<float> entBlur(padCount, 0.0f);
        const int cvMinX = halo - cavePad;
        const int cvMaxX = halo + (m_width - 1) + cavePad;
        const int cvMinZ = halo - cavePad;
        const int cvMaxZ = halo + (m_depth - 1) + cavePad;
        separableGaussian(surfPad, blurTmp, entBlur, padW, cvMinX, cvMaxX, cvMinZ, cvMaxZ,
            kEntranceBlurRadius, 4.2f);
        for (int pz = cvMinZ; pz <= cvMaxZ; ++pz) {
            const size_t row = static_cast<size_t>(pz * padW);
            for (int px = cvMinX; px <= cvMaxX; ++px) {
                const size_t pIdx = row + static_cast<size_t>(px);
                const float w = smoothMask[pIdx];
                if (w > 0.0f) {
                    surfPad[pIdx] = surfPad[pIdx] + (entBlur[pIdx] - surfPad[pIdx]) * w;
                }
            }
        }
    }

    // Copy final surface heights and compute seamless central-difference normals from the padded halo.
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
        const int cW = m_width + cavePad * 2;
        const int cD = m_depth + cavePad * 2;
        const size_t cCount = static_cast<size_t>(cW) * static_cast<size_t>(cD);

        std::vector<CaveChamber> chambers;
        const double cqMinX = static_cast<double>(baseGx - cavePad) * static_cast<double>(m_gridSpacing);
        const double cqMinZ = static_cast<double>(baseGz - cavePad) * static_cast<double>(m_gridSpacing);
        const double cqMaxX = static_cast<double>(baseGx + (m_width - 1) + cavePad) * static_cast<double>(m_gridSpacing);
        const double cqMaxZ = static_cast<double>(baseGz + (m_depth - 1) + cavePad) * static_cast<double>(m_gridSpacing);
        collectChambers(cqMinX, cqMinZ, cqMaxX, cqMaxZ, seeds, chambers);

        std::vector<float> floorPad(cCount, 0.0f);
        std::vector<float> ceilPad(cCount, 0.0f);
        std::vector<float> mouthRelPad;
        if (hasEntrances) {
            mouthRelPad.assign(cCount, 0.0f);
        }
        std::vector<float> glowInner(vertCount, 0.0f);

        for (int cz = 0; cz < cD; ++cz) {
            const int lz = cz - cavePad;
            const int pz = lz + halo;
            const float worldZ = static_cast<float>(baseGz + lz) * m_gridSpacing;
            for (int cx = 0; cx < cW; ++cx) {
                const int lx = cx - cavePad;
                const int px = lx + halo;
                const float worldX = static_cast<float>(baseGx + lx) * m_gridSpacing;
                const float surfY = surfPad[static_cast<size_t>(pz * padW + px)];
                const size_t cIdx = static_cast<size_t>(cz * cW + cx);
                float glow = 0.0f;
                float mouthRel = 0.0f;
                evaluateCaveRaw(worldX, worldZ, surfY, chambers, entrances, seeds,
                    floorPad[cIdx], ceilPad[cIdx], glow, mouthRel);
                if (hasEntrances) {
                    mouthRelPad[cIdx] = mouthRel;
                }
                if (lx >= 0 && lx < m_width && lz >= 0 && lz < m_depth) {
                    glowInner[static_cast<size_t>(lz * m_width + lx)] = glow;
                }
            }
        }

        // Smooth tunnel floors and ceilings in world Y; blend with surface-relative smoothing at open mouths
        // so curved hillsides stay bit-exact flush with the cave floor right at the opening rim.
        std::vector<float> cTmp(cCount, 0.0f);
        if (hasEntrances) {
            std::vector<float> floorRel(cCount, 0.0f);
            std::vector<float> ceilRel(cCount, 0.0f);
            for (int cz = 0; cz < cD; ++cz) {
                const int pz = (cz - cavePad) + halo;
                for (int cx = 0; cx < cW; ++cx) {
                    const int px = (cx - cavePad) + halo;
                    const size_t cIdx = static_cast<size_t>(cz * cW + cx);
                    const float surfY = surfPad[static_cast<size_t>(pz * padW + px)];
                    floorRel[cIdx] = floorPad[cIdx] - surfY;
                    ceilRel[cIdx] = ceilPad[cIdx] - surfY;
                }
            }
            for (int pass = 1; pass <= kCaveBlurPasses; ++pass) {
                separableBinomial121(floorPad, cTmp, cW, cD, pass);
                separableBinomial121(ceilPad, cTmp, cW, cD, pass);
                separableBinomial121(floorRel, cTmp, cW, cD, pass);
                separableBinomial121(ceilRel, cTmp, cW, cD, pass);
            }
            for (int lz = -1; lz <= m_depth; ++lz) {
                const int cz = lz + cavePad;
                const int pz = lz + halo;
                for (int lx = -1; lx <= m_width; ++lx) {
                    const int cx = lx + cavePad;
                    const int px = lx + halo;
                    const size_t cIdx = static_cast<size_t>(cz * cW + cx);
                    const float w = mouthRelPad[cIdx];
                    if (w > 0.0f) {
                        const float surfY = surfPad[static_cast<size_t>(pz * padW + px)];
                        const float fRel = surfY + floorRel[cIdx];
                        const float cRel = surfY + ceilRel[cIdx];
                        floorPad[cIdx] = floorPad[cIdx] + (fRel - floorPad[cIdx]) * w;
                        ceilPad[cIdx] = ceilPad[cIdx] + (cRel - ceilPad[cIdx]) * w;
                    }
                }
            }
        }
        else {
            for (int pass = 1; pass <= kCaveBlurPasses; ++pass) {
                separableBinomial121(floorPad, cTmp, cW, cD, pass);
                separableBinomial121(ceilPad, cTmp, cW, cD, pass);
            }
        }

        // Clamp and snap topology consistently over [-1..W] x [-1..D] so normals and borders match seamlessly.
        bool anyCavity = false;
        for (int lz = -1; lz <= m_depth; ++lz) {
            const int cz = lz + cavePad;
            const int pz = lz + halo;
            for (int lx = -1; lx <= m_width; ++lx) {
                const int cx = lx + cavePad;
                const int px = lx + halo;
                const float surfY = surfPad[static_cast<size_t>(pz * padW + px)];
                const size_t cIdx = static_cast<size_t>(cz * cW + cx);

                float fY = std::max(floorPad[cIdx], kCaveBedrockY);
                float cY = std::min(ceilPad[cIdx], surfY);
                fY = std::min(fY, cY);

                const bool wasSolid = (cY - fY) <= kCaveCavityEps;
                if ((surfY - cY) <= kCaveOpenEps) {
                    cY = surfY;
                }
                if (wasSolid || (cY - fY) <= kCaveCavityEps) {
                    if (hasEntrances && mouthRelPad[cIdx] > 0.25f) {
                        cY = surfY;
                    }
                    fY = cY;
                }
                else if (lx >= 0 && lx < m_width && lz >= 0 && lz < m_depth) {
                    anyCavity = true;
                }

                floorPad[cIdx] = fY;
                ceilPad[cIdx] = cY;
            }
        }

        if (anyCavity) {
            m_hasCaves = true;
            m_caveFloor.resize(vertCount);
            m_caveCeil.resize(vertCount);
            m_caveFloorNormals.resize(vertCount);
            m_caveCeilNormals.resize(vertCount);
            m_caveSkyVis.resize(vertCount);

            for (int z = 0; z < m_depth; ++z) {
                const int cz = z + cavePad;
                const int pz = z + halo;
                for (int x = 0; x < m_width; ++x) {
                    const int cx = x + cavePad;
                    const int px = x + halo;
                    const size_t idx = static_cast<size_t>(z * m_width + x);
                    const size_t cIdx = static_cast<size_t>(cz * cW + cx);
                    const float surfY = m_heights[idx];
                    const float fY = floorPad[cIdx];
                    const float cY = ceilPad[cIdx];
                    const float roofThickness = std::max(surfY - cY, 0.0f);
                    const float depth = std::max(surfY - fY, 0.0f);
                    const float cavHeight = std::max(cY - fY, 0.0f);
                    const bool isOpen = roofThickness <= kCaveOpenEps;

                    m_caveFloor[idx] = fY;
                    m_caveCeil[idx] = cY;

                    if (isOpen) {
                        m_caveSkyVis[idx] = 1.0f;
                        if (depth > 0.0f) {
                            const float depthRock = smoothstep(0.0f, 1.15f, depth);
                            if (depthRock > 0.0f) {
                                if (pendingEntranceBlend.empty()) pendingEntranceBlend.assign(vertCount, 0.0f);
                                pendingEntranceBlend[idx] = std::max(pendingEntranceBlend[idx], depthRock);
                                anyEntranceBlend = true;
                            }
                        }
                    }
                    else {
                        const float depthFade = 1.0f - smoothstep(0.0f, 7.0f, roofThickness);
                        m_caveSkyVis[idx] = std::clamp(std::max(depthFade, glowInner[idx]), 0.06f, 1.0f);
                        if (cavHeight > kCaveCavityEps && roofThickness < 2.4f) {
                            const float browRock = 1.0f - smoothstep(0.6f, 2.4f, roofThickness);
                            if (pendingEntranceBlend.empty()) pendingEntranceBlend.assign(vertCount, 0.0f);
                            pendingEntranceBlend[idx] = std::max(pendingEntranceBlend[idx], browRock);
                            anyEntranceBlend = true;
                        }
                    }

                    const Vector3 surfNorm = m_normals[idx];

                    const float fL = floorPad[static_cast<size_t>(cz * cW + (cx - 1))];
                    const float fR = floorPad[static_cast<size_t>(cz * cW + (cx + 1))];
                    const float fD = floorPad[static_cast<size_t>((cz - 1) * cW + cx)];
                    const float fU = floorPad[static_cast<size_t>((cz + 1) * cW + cx)];
                    Vector3 fNorm(fL - fR, twoStep, fD - fU);
                    const float fLen = fNorm.length();
                    fNorm = (fLen > 1e-6f) ? (fNorm * (1.0f / fLen)) : Vector3(0.0f, 1.0f, 0.0f);

                    // Match the surface normal identically at the open-mouth rim and fade smoothly into the cave floor normal.
                    if (isOpen) {
                        if (depth <= kCaveCavityEps) {
                            fNorm = surfNorm;
                        }
                        else {
                            const float nt = smoothstep(0.0f, 2.2f, depth);
                            Vector3 bf = surfNorm * (1.0f - nt) + fNorm * nt;
                            const float bfLen = bf.length();
                            if (bfLen > 1e-6f) fNorm = bf * (1.0f / bfLen);
                        }
                    }
                    const float cL = ceilPad[static_cast<size_t>(cz * cW + (cx - 1))];
                    const float cR = ceilPad[static_cast<size_t>(cz * cW + (cx + 1))];
                    const float cD = ceilPad[static_cast<size_t>((cz - 1) * cW + cx)];
                    const float cU = ceilPad[static_cast<size_t>((cz + 1) * cW + cx)];
                    Vector3 cNorm(cR - cL, -twoStep, cU - cD);
                    const float cLen = cNorm.length();
                    cNorm = (cLen > 1e-6f) ? (cNorm * (1.0f / cLen)) : Vector3(0.0f, -1.0f, 0.0f);

                    // Wrap floor and ceiling normals smoothly into a shared inward horizontal wall normal
                    // as cavity height tapers to zero so side walls look rounded instead of pinched.
                    if (!isOpen) {
                        const float wallFade = 1.0f - smoothstep(0.0f, 4.4f, cavHeight);
                        const float underGate = smoothstep(0.30f, 1.35f, roofThickness);
                        const float wrapWeight = wallFade * underGate;
                        if (wrapWeight > 0.001f) {
                            auto sampleCh = [&](int dx, int dz) -> float {
                                const size_t ni = static_cast<size_t>((cz + dz) * cW + (cx + dx));
                                return std::max(ceilPad[ni] - floorPad[ni], 0.0f);
                            };
                            const float hTL = sampleCh(-1, -1);
                            const float hT  = sampleCh(0, -1);
                            const float hTR = sampleCh(1, -1);
                            const float hL  = sampleCh(-1, 0);
                            const float hR  = sampleCh(1, 0);
                            const float hBL = sampleCh(-1, 1);
                            const float hB  = sampleCh(0, 1);
                            const float hBR = sampleCh(1, 1);
                            // Positive gradient points from solid rock toward cave interior (inward normal).
                            const float gx = 0.5f * (hTR - hTL) + (hR - hL) + 0.5f * (hBR - hBL);
                            const float gz = 0.5f * (hBL - hTL) + (hB - hT) + 0.5f * (hBR - hTR);
                            const float gLen = std::sqrt(gx * gx + gz * gz);
                            if (gLen > 0.01f) {
                                const Vector3 wallIn(gx / gLen, 0.0f, gz / gLen);
                                const float w = wrapWeight * smoothstep(0.01f, 0.30f, gLen);
                                Vector3 bf = fNorm * (1.0f - w) + wallIn * w;
                                const float bfLen = bf.length();
                                if (bfLen > 1e-6f) fNorm = bf * (1.0f / bfLen);
                                Vector3 bc = cNorm * (1.0f - w) + wallIn * w;
                                const float bcLen = bc.length();
                                if (bcLen > 1e-6f) cNorm = bc * (1.0f / bcLen);
                            }
                        }
                    }
                    m_caveFloorNormals[idx] = fNorm;

                    // Softly round ceiling lip normals outward; keep top surface normal gentle so no crest forms.
                    if (roofThickness < 2.2f && cavHeight > 0.15f) {
                        auto sampleRt = [&](int dx, int dz) -> float {
                            const float s = surfPad[static_cast<size_t>((pz + dz) * padW + (px + dx))];
                            const float c = ceilPad[static_cast<size_t>((cz + dz) * cW + (cx + dx))];
                            return std::max(s - c, 0.0f);
                        };
                        const float rtTL = sampleRt(-1, -1);
                        const float rtT = sampleRt(0, -1);
                        const float rtTR = sampleRt(1, -1);
                        const float rtL = sampleRt(-1, 0);
                        const float rtR = sampleRt(1, 0);
                        const float rtBL = sampleRt(-1, 1);
                        const float rtB = sampleRt(0, 1);
                        const float rtBR = sampleRt(1, 1);
                        const float gradX = 0.5f * (rtTL - rtTR) + (rtL - rtR) + 0.5f * (rtBL - rtBR);
                        const float gradZ = 0.5f * (rtTL - rtBL) + (rtT - rtB) + 0.5f * (rtTR - rtBR);
                        const float gradLen = std::sqrt(gradX * gradX + gradZ * gradZ);
                        if (gradLen > 0.001f) {
                            const Vector3 lipOut(gradX / gradLen, 0.0f, gradZ / gradLen);
                            const float gradGate = isOpen
                                ? smoothstep(0.001f, 0.012f, gradLen)
                                : smoothstep(0.008f, 0.12f, gradLen);
                            const float lipStrength = gradGate * smoothstep(0.15f, 1.35f, cavHeight);
                            const float ceilT = (1.0f - smoothstep(0.0f, 2.2f, roofThickness)) * lipStrength;
                            if (ceilT > 0.0f) {
                                Vector3 bc = cNorm * (1.0f - ceilT) + lipOut * ceilT;
                                const float bcLen = bc.length();
                                if (bcLen > 1e-6f) cNorm = bc * (1.0f / bcLen);
                            }
                            const float surfT = (1.0f - smoothstep(0.0f, 0.95f, roofThickness)) * lipStrength * 0.38f;
                            if (surfT > 0.0f) {
                                Vector3 bs = surfNorm * (1.0f - surfT) + lipOut * surfT;
                                const float bsLen = bs.length();
                                if (bsLen > 1e-6f) m_normals[idx] = bs * (1.0f / bsLen);
                            }
                        }
                    }
                    m_caveCeilNormals[idx] = cNorm;
                }
            }
        }
    }

    if (anyEntranceBlend) {
        m_caveEntranceBlend = std::move(pendingEntranceBlend);
    }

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
    m_caveEntranceBlend.clear();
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
                if ((m_hasCaves || !m_caveEntranceBlend.empty()) && isCaveEntranceAt(worldX, worldZ)) continue;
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
    vertices.reserve(cellCount * 6u);
    std::vector<Vertex> caveVertices;
    if (useCaves) {
        caveVertices.reserve(cellCount * 4u);
    }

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
        const float surfY = m_heights[idx];
        const float roofThickness = std::max(surfY - m_caveCeil[idx], 0.0f);
        const float depth = std::max(surfY - m_caveFloor[idx], 0.0f);
        const bool isOpen = roofThickness <= kCaveOpenEps;

        Vertex v;
        v.px = m_originX + static_cast<float>(gx) * m_gridSpacing;
        v.py = isCeiling ? m_caveCeil[idx] : m_caveFloor[idx];
        v.pz = m_originZ + static_cast<float>(gz) * m_gridSpacing;
        v.nx = n.x;
        v.ny = n.y;
        v.nz = n.z;
        v.tu = static_cast<float>(gx) * invW * TEXTURE_SIZE;
        v.tv = static_cast<float>(gz) * invD * TEXTURE_SIZE;

        if (isOpen && depth <= 1.25f) {
            v.material1 = m_materialWeights[idx].matBL;
            v.material2 = m_materialWeights[idx].matBR;
            v.material3 = m_materialWeights[idx].matTL;
        }
        else {
            int m1 = rockMat;
            int m2 = groundMat;
            const float depthGround = smoothstep(1.25f, 4.25f, depth);
            float blend = isCeiling ? 0.0f : (smoothstep(0.80f, 0.96f, n.y) * 0.42f * depthGround);
            if (m1 > m2) {
                std::swap(m1, m2);
                blend = 1.0f - blend;
            }
            v.material1 = static_cast<float>(m1);
            v.material2 = static_cast<float>(m2);
            v.material3 = blend;
        }

        const float ceilShade = isCeiling ? (1.0f - 0.20f * smoothstep(0.0f, 3.2f, roofThickness)) : 1.0f;
        v.skyVisibility = m_caveSkyVis[idx] * ceilShade;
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

    auto emitTriangle = [&](int ax, int az, int bx, int bz, int cx, int cz) {
        if (!useCaves) {
            pushSmoothTriangleTo(vertices, makeSurfaceVertex(ax, az), makeSurfaceVertex(bx, bz), makeSurfaceVertex(cx, cz));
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
            pushSmoothTriangleTo(vertices, makeSurfaceVertex(ax, az), makeSurfaceVertex(bx, bz), makeSurfaceVertex(cx, cz));
        }

        if (anyCav) {
            if (!allOpen) {
                pushSmoothTriangleTo(caveVertices, makeCaveVertex(ax, az, true), makeCaveVertex(cx, cz, true), makeCaveVertex(bx, bz, true));
            }
            pushSmoothTriangleTo(caveVertices, makeCaveVertex(ax, az, false), makeCaveVertex(bx, bz, false), makeCaveVertex(cx, cz, false));
        }
    };

    for (int z = 0; z < m_depth - 1; ++z) {
        for (int x = 0; x < m_width - 1; ++x) {
            const size_t i00 = static_cast<size_t>(z * m_width + x);
            const size_t i10 = static_cast<size_t>(z * m_width + (x + 1));
            const size_t i01 = static_cast<size_t>((z + 1) * m_width + x);
            const size_t i11 = static_cast<size_t>((z + 1) * m_width + (x + 1));

            float diffMain = std::abs(m_heights[i00] - m_heights[i11]);
            float diffAlt = std::abs(m_heights[i10] - m_heights[i01]);
            bool useMain = (diffMain + 1e-4f < diffAlt);
            if (useCaves) {
                const bool anyCellCav =
                    (m_caveCeil[i00] - m_caveFloor[i00]) > kCaveCavityEps ||
                    (m_caveCeil[i10] - m_caveFloor[i10]) > kCaveCavityEps ||
                    (m_caveCeil[i01] - m_caveFloor[i01]) > kCaveCavityEps ||
                    (m_caveCeil[i11] - m_caveFloor[i11]) > kCaveCavityEps;
                if (anyCellCav) {
                    const bool o00 = (m_heights[i00] - m_caveCeil[i00]) <= kCaveOpenEps;
                    const bool o10 = (m_heights[i10] - m_caveCeil[i10]) <= kCaveOpenEps;
                    const bool o01 = (m_heights[i01] - m_caveCeil[i01]) <= kCaveOpenEps;
                    const bool o11 = (m_heights[i11] - m_caveCeil[i11]) <= kCaveOpenEps;
                    const int openCount = (o00 ? 1 : 0) + (o10 ? 1 : 0) + (o01 ? 1 : 0) + (o11 ? 1 : 0);
                    if (openCount == 1 || openCount == 3) {
                        // Align the quad split with the open/roofed contour so diagonal arch lips stay smooth.
                        const bool loneState = (openCount == 1);
                        useMain = !((o00 == loneState) || (o11 == loneState));
                    }
                    else if (openCount == 2 && o00 == o11 && o10 == o01) {
                        useMain = o00;
                    }
                    else {
                        diffMain += std::abs(m_caveFloor[i00] - m_caveFloor[i11])
                            + std::abs(m_caveCeil[i00] - m_caveCeil[i11]);
                        diffAlt += std::abs(m_caveFloor[i10] - m_caveFloor[i01])
                            + std::abs(m_caveCeil[i10] - m_caveCeil[i01]);
                        useMain = (diffMain + 1e-4f < diffAlt);
                    }
                }
            }

            if (useMain) {
                emitTriangle(x, z, x + 1, z, x + 1, z + 1);
                emitTriangle(x, z, x + 1, z + 1, x, z + 1);
            }
            else {
                emitTriangle(x, z, x + 1, z, x, z + 1);
                emitTriangle(x + 1, z, x + 1, z + 1, x, z + 1);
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
    const bool nearOpen = (col.surfaceY - col.caveCeil) <= kCaveOpenEps;
    col.hasCave = (col.caveCeil - col.caveFloor) > (nearOpen ? kCaveCavityEps : 0.10f);
    col.isOpen = col.hasCave && nearOpen;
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
    const bool hasCaveArrays = m_hasCaves
        && m_caveFloor.size() == m_heights.size()
        && m_caveCeil.size() == m_heights.size();
    const bool hasBlend = m_caveEntranceBlend.size() == m_heights.size();
    if (!hasCaveArrays && !hasBlend) {
        return false;
    }
    const float localX = worldX - m_originX;
    const float localZ = worldZ - m_originZ;
    const int cx = static_cast<int>(std::round(localX / m_gridSpacing));
    const int cz = static_cast<int>(std::round(localZ / m_gridSpacing));
    for (int dz = -3; dz <= 3; ++dz) {
        const int gz = cz + dz;
        if (gz < 0 || gz >= m_depth) continue;
        for (int dx = -3; dx <= 3; ++dx) {
            const int gx = cx + dx;
            if (gx < 0 || gx >= m_width) continue;
            const size_t idx = static_cast<size_t>(gz * m_width + gx);
            if (hasBlend && m_caveEntranceBlend[idx] > 0.18f) {
                return true;
            }
            if (hasCaveArrays &&
                (m_caveCeil[idx] - m_caveFloor[idx]) > 0.15f &&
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
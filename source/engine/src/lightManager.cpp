#include "lightManager.hpp"
#include "glad.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace {
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr int kTotalCells = LightManager::LIGHT_GRID_SIZE * LightManager::LIGHT_GRID_SIZE;
}

LightManager::~LightManager() {
    cleanup();
}

bool LightManager::init() {
    if (initialized) return true;

    glGenBuffers(1, &dataBuffer);
    glGenTextures(1, &dataTexture);
    glBindBuffer(GL_TEXTURE_BUFFER, dataBuffer);
    float dummyData[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    glBufferData(GL_TEXTURE_BUFFER, sizeof(dummyData), dummyData, GL_DYNAMIC_DRAW);
    dataBufferCapacity = sizeof(dummyData);
    glBindTexture(GL_TEXTURE_BUFFER, dataTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, dataBuffer);

    glGenBuffers(1, &gridBuffer);
    glGenTextures(1, &gridTexture);
    glBindBuffer(GL_TEXTURE_BUFFER, gridBuffer);
    int32_t dummyGrid[2] = { 0, 0 };
    glBufferData(GL_TEXTURE_BUFFER, sizeof(dummyGrid), dummyGrid, GL_DYNAMIC_DRAW);
    gridBufferCapacity = sizeof(dummyGrid);
    glBindTexture(GL_TEXTURE_BUFFER, gridTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RG32I, gridBuffer);

    glGenBuffers(1, &indexBuffer);
    glGenTextures(1, &indexTexture);
    glBindBuffer(GL_TEXTURE_BUFFER, indexBuffer);
    int32_t dummyIndex = 0;
    glBufferData(GL_TEXTURE_BUFFER, sizeof(dummyIndex), &dummyIndex, GL_DYNAMIC_DRAW);
    indexBufferCapacity = sizeof(dummyIndex);
    glBindTexture(GL_TEXTURE_BUFFER, indexTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R32I, indexBuffer);

    glBindTexture(GL_TEXTURE_BUFFER, 0);
    glBindBuffer(GL_TEXTURE_BUFFER, 0);

    cellBuckets.resize(kTotalCells);
    gridCells.resize(static_cast<size_t>(kTotalCells) * 2, 0);
    initialized = true;
    return true;
}

void LightManager::cleanup() {
    if (!initialized) return;
    if (dataTexture) { glDeleteTextures(1, &dataTexture); dataTexture = 0; }
    if (dataBuffer) { glDeleteBuffers(1, &dataBuffer); dataBuffer = 0; }
    if (gridTexture) { glDeleteTextures(1, &gridTexture); gridTexture = 0; }
    if (gridBuffer) { glDeleteBuffers(1, &gridBuffer); gridBuffer = 0; }
    if (indexTexture) { glDeleteTextures(1, &indexTexture); indexTexture = 0; }
    if (indexBuffer) { glDeleteBuffers(1, &indexBuffer); indexBuffer = 0; }
    dataBufferCapacity = gridBufferCapacity = indexBufferCapacity = 0;
    initialized = false;
}

void LightManager::packLight(float x0, float y0, float z0, float w0,
                             float x1, float y1, float z1, float w1,
                             float x2, float y2, float z2, float w2,
                             float x3, float y3, float z3, float w3) {
    lightData.push_back(x0); lightData.push_back(y0); lightData.push_back(z0); lightData.push_back(w0);
    lightData.push_back(x1); lightData.push_back(y1); lightData.push_back(z1); lightData.push_back(w1);
    lightData.push_back(x2); lightData.push_back(y2); lightData.push_back(z2); lightData.push_back(w2);
    lightData.push_back(x3); lightData.push_back(y3); lightData.push_back(z3); lightData.push_back(w3);
}

void LightManager::build(const std::vector<SourceLight*>& lights, const Vector3& cameraPos, float viewRange) {
    const float safeViewRange = std::max(viewRange, 32.0f);
    cellSize = std::max(6.0f, (safeViewRange * 2.0f) / static_cast<float>(LIGHT_GRID_SIZE));
    const float halfExtent = cellSize * static_cast<float>(LIGHT_GRID_SIZE) * 0.5f;
    gridOriginX = std::floor(cameraPos.x / cellSize) * cellSize - halfExtent;
    gridOriginZ = std::floor(cameraPos.z / cellSize) * cellSize - halfExtent;

    dirScratch.clear();
    localScratch.clear();

    for (const SourceLight* L : lights) {
        if (!L || !L->enabled) continue;
        if (L->type == DIRECTIONAL_LIGHT) {
            dirScratch.push_back(L);
        }
        else if (L->type == POINT_LIGHT || L->type == SPOT_LIGHT) {
            const float range = L->getEffectiveRange();
            const Vector3 pos = L->getWorldPosition();
            const Vector3 delta = pos - cameraPos;
            const float distSq = delta.lengthSquared();
            const float maxDist = safeViewRange + range;
            if (distSq > maxDist * maxDist) continue;

            LocalCandidate cand;
            cand.light = L;
            cand.position = pos;
            cand.direction = (L->type == SPOT_LIGHT) ? L->getWorldDirection() : Vector3(0.0f, -1.0f, 0.0f);
            cand.range = range;
            cand.priority = (std::max(L->intensity, 0.01f) * std::max({ L->color.x, L->color.y, L->color.z, 0.1f }))
                / (1.0f + distSq);
            localScratch.push_back(cand);
        }
    }

    // Preserve directional order so the primary celestial light stays at index 0.
    constexpr int kMaxDirectional = 16;
    if (static_cast<int>(dirScratch.size()) > kMaxDirectional) {
        dirScratch.resize(kMaxDirectional);
    }

    const int maxLocal = std::max(0, MAX_GPU_LIGHTS - static_cast<int>(dirScratch.size()));
    if (static_cast<int>(localScratch.size()) > maxLocal) {
        std::nth_element(localScratch.begin(), localScratch.begin() + maxLocal, localScratch.end(),
            [](const LocalCandidate& a, const LocalCandidate& b) { return a.priority > b.priority; });
        localScratch.resize(static_cast<size_t>(maxLocal));
    }

    // Sort remaining local lights by priority descending so any grid overflow drops the least visible lights first.
    std::sort(localScratch.begin(), localScratch.end(),
        [](const LocalCandidate& a, const LocalCandidate& b) { return a.priority > b.priority; });

    // Stable partition into contiguous [point..., spot...] slices while preserving priority inside each slice.
    auto spotBegin = std::stable_partition(localScratch.begin(), localScratch.end(),
        [](const LocalCandidate& c) { return c.light->type == POINT_LIGHT; });

    numDirLights = static_cast<int>(dirScratch.size());
    numPointLights = static_cast<int>(spotBegin - localScratch.begin());
    numSpotLights = static_cast<int>(localScratch.end() - spotBegin);

    pointShadowLights.clear();
    spotShadowLights.clear();
    constexpr float kMaxLocalShadowDistSq = 65.0f * 65.0f;
    for (int i = 0; i < numPointLights && static_cast<int>(pointShadowLights.size()) < MAX_POINT_SHADOW_LIGHTS; ++i) {
        const LocalCandidate& c = localScratch[static_cast<size_t>(i)];
        if ((c.position - cameraPos).lengthSquared() > kMaxLocalShadowDistSq) continue;
        ShadowLightEntry entry;
        entry.light = c.light;
        entry.gpuIndex = numDirLights + i;
        entry.position = c.position;
        entry.direction = c.direction;
        entry.range = c.range;
        pointShadowLights.push_back(entry);
    }
    for (int i = 0; i < numSpotLights && static_cast<int>(spotShadowLights.size()) < MAX_SPOT_SHADOW_LIGHTS; ++i) {
        const int localIdx = numPointLights + i;
        const LocalCandidate& c = localScratch[static_cast<size_t>(localIdx)];
        if ((c.position - cameraPos).lengthSquared() > kMaxLocalShadowDistSq) continue;
        ShadowLightEntry entry;
        entry.light = c.light;
        entry.gpuIndex = numDirLights + localIdx;
        entry.position = c.position;
        entry.direction = c.direction.lengthSquared() > 1e-8f ? c.direction.normalized() : Vector3(0.0f, -1.0f, 0.0f);
        entry.range = c.range;
        entry.outerCutOffDeg = std::clamp(std::max(c.light->cutOff, c.light->outerCutOff), 2.0f, 80.0f);
        spotShadowLights.push_back(entry);
    }

    mainDirectionalPresent = (numDirLights > 0);
    if (numDirLights > 0) {
        ambientColor = dirScratch[0]->color;
        Vector3 d = dirScratch[0]->getWorldDirection();
        mainLightDir = d.lengthSquared() > 1e-12f ? (-d).normalized() : Vector3(0.0f, 1.0f, 0.0f);
    }
    else {
        ambientColor = Vector3(1.0f, 1.0f, 1.0f);
        mainLightDir = Vector3(0.0f, 1.0f, 0.0f);
    }

    const int totalLights = getTotalLights();
    lightData.clear();
    lightData.reserve(static_cast<size_t>(totalLights) * FLOATS_PER_LIGHT);

    for (const SourceLight* L : dirScratch) {
        Vector3 pos = L->getWorldPosition();
        Vector3 dir = L->getWorldDirection();
        packLight(
            pos.x, pos.y, pos.z, 0.0f,
            dir.x, dir.y, dir.z, 0.0f,
            L->color.x, L->color.y, L->color.z, L->intensity,
            0.0f, 0.0f, 0.0f, 0.0f
        );
    }

    for (auto it = localScratch.begin(); it != spotBegin; ++it) {
        const SourceLight* L = it->light;
        packLight(
            it->position.x, it->position.y, it->position.z, it->range,
            0.0f, 0.0f, 0.0f, it->range * it->range,
            L->color.x, L->color.y, L->color.z, L->intensity,
            L->constant, L->linear, L->quadratic, 0.0f
        );
    }

    for (auto it = spotBegin; it != localScratch.end(); ++it) {
        const SourceLight* L = it->light;
        float cutCos = std::cos(L->cutOff * kDegToRad);
        float outerCos = std::cos(L->outerCutOff * kDegToRad);
        if (outerCos > cutCos) std::swap(cutCos, outerCos);
        packLight(
            it->position.x, it->position.y, it->position.z, it->range,
            it->direction.x, it->direction.y, it->direction.z, cutCos,
            L->color.x, L->color.y, L->color.z, L->intensity,
            L->constant, L->linear, L->quadratic, outerCos
        );
    }

    // Build 2D XZ spatial grid buckets for local lights (indices offset by numDirLights).
    if (cellBuckets.size() != static_cast<size_t>(kTotalCells)) {
        cellBuckets.resize(kTotalCells);
    }
    for (auto& bucket : cellBuckets) {
        bucket.clear();
    }

    const float invCell = 1.0f / cellSize;
    size_t totalBucketEntries = 0;

    // Insert in combined priority order (merging already-sorted point & spot ranges) so per-cell truncation keeps brightest lights.
    size_t pIdx = 0;
    size_t sIdx = static_cast<size_t>(numPointLights);
    const size_t pEnd = static_cast<size_t>(numPointLights);
    const size_t sEnd = localScratch.size();

    while (pIdx < pEnd || sIdx < sEnd) {
        size_t chosen = 0;
        if (pIdx < pEnd && (sIdx >= sEnd || localScratch[pIdx].priority >= localScratch[sIdx].priority)) {
            chosen = pIdx++;
        }
        else {
            chosen = sIdx++;
        }
        const LocalCandidate& c = localScratch[chosen];
        const int32_t gpuLightIdx = static_cast<int32_t>(numDirLights + static_cast<int>(chosen));

        int minX = static_cast<int>(std::floor((c.position.x - c.range - gridOriginX) * invCell));
        int maxX = static_cast<int>(std::floor((c.position.x + c.range - gridOriginX) * invCell));
        int minZ = static_cast<int>(std::floor((c.position.z - c.range - gridOriginZ) * invCell));
        int maxZ = static_cast<int>(std::floor((c.position.z + c.range - gridOriginZ) * invCell));

        if (maxX < 0 || minX >= LIGHT_GRID_SIZE || maxZ < 0 || minZ >= LIGHT_GRID_SIZE) {
            continue;
        }
        minX = std::clamp(minX, 0, LIGHT_GRID_SIZE - 1);
        maxX = std::clamp(maxX, 0, LIGHT_GRID_SIZE - 1);
        minZ = std::clamp(minZ, 0, LIGHT_GRID_SIZE - 1);
        maxZ = std::clamp(maxZ, 0, LIGHT_GRID_SIZE - 1);

        for (int gz = minZ; gz <= maxZ; ++gz) {
            int rowBase = gz * LIGHT_GRID_SIZE;
            for (int gx = minX; gx <= maxX; ++gx) {
                cellBuckets[static_cast<size_t>(rowBase + gx)].push_back(gpuLightIdx);
                ++totalBucketEntries;
            }
        }
    }

    // If total bucket entries exceed GL 3.3 guaranteed TBO size, compute the largest uniform per-cell cap that fits.
    size_t perCellCap = static_cast<size_t>(MAX_GPU_LIGHTS);
    if (totalBucketEntries > static_cast<size_t>(MAX_GRID_INDICES)) {
        size_t lo = 1;
        size_t hi = static_cast<size_t>(MAX_GPU_LIGHTS);
        perCellCap = static_cast<size_t>(MAX_GRID_INDICES / kTotalCells);
        while (lo <= hi) {
            size_t mid = lo + (hi - lo) / 2;
            size_t sum = 0;
            for (const auto& bucket : cellBuckets) {
                sum += std::min(bucket.size(), mid);
            }
            if (sum <= static_cast<size_t>(MAX_GRID_INDICES)) {
                perCellCap = mid;
                lo = mid + 1;
            }
            else {
                if (mid == 0) break;
                hi = mid - 1;
            }
        }
    }

    gridCells.resize(static_cast<size_t>(kTotalCells) * 2);
    lightIndices.clear();
    lightIndices.reserve(std::min(totalBucketEntries, static_cast<size_t>(MAX_GRID_INDICES)));

    for (int cell = 0; cell < kTotalCells; ++cell) {
        const auto& bucket = cellBuckets[static_cast<size_t>(cell)];
        const int32_t offset = static_cast<int32_t>(lightIndices.size());
        const size_t remaining = static_cast<size_t>(MAX_GRID_INDICES) - lightIndices.size();
        const size_t count = std::min({ bucket.size(), perCellCap, remaining });
        if (count > 0) {
            lightIndices.insert(lightIndices.end(), bucket.begin(), bucket.begin() + static_cast<std::ptrdiff_t>(count));
        }
        gridCells[static_cast<size_t>(cell) * 2] = offset;
        gridCells[static_cast<size_t>(cell) * 2 + 1] = static_cast<int32_t>(count);
    }
}

void LightManager::uploadAndBind(const Shader& shader, unsigned int dataUnit, unsigned int gridUnit, unsigned int indexUnit) {
    if (!initialized && !init()) return;

    // 1. Light data TBO (GL_RGBA32F)
    const size_t dataBytes = std::max(lightData.size() * sizeof(float), size_t(4 * sizeof(float)));
    glBindBuffer(GL_TEXTURE_BUFFER, dataBuffer);
    if (dataBytes > dataBufferCapacity) {
        glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(dataBytes), nullptr, GL_DYNAMIC_DRAW);
        dataBufferCapacity = dataBytes;
    }
    if (!lightData.empty()) {
        glBufferSubData(GL_TEXTURE_BUFFER, 0, static_cast<GLsizeiptr>(lightData.size() * sizeof(float)), lightData.data());
    }
    glActiveTexture(GL_TEXTURE0 + dataUnit);
    glBindTexture(GL_TEXTURE_BUFFER, dataTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, dataBuffer);

    // 2. Grid cell TBO (GL_RG32I)
    const size_t gridBytes = std::max(gridCells.size() * sizeof(int32_t), size_t(2 * sizeof(int32_t)));
    glBindBuffer(GL_TEXTURE_BUFFER, gridBuffer);
    if (gridBytes > gridBufferCapacity) {
        glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(gridBytes), nullptr, GL_DYNAMIC_DRAW);
        gridBufferCapacity = gridBytes;
    }
    if (!gridCells.empty()) {
        glBufferSubData(GL_TEXTURE_BUFFER, 0, static_cast<GLsizeiptr>(gridCells.size() * sizeof(int32_t)), gridCells.data());
    }
    glActiveTexture(GL_TEXTURE0 + gridUnit);
    glBindTexture(GL_TEXTURE_BUFFER, gridTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_RG32I, gridBuffer);

    // 3. Light index list TBO (GL_R32I)
    const size_t indexBytes = std::max(lightIndices.size() * sizeof(int32_t), sizeof(int32_t));
    glBindBuffer(GL_TEXTURE_BUFFER, indexBuffer);
    if (indexBytes > indexBufferCapacity) {
        glBufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(indexBytes), nullptr, GL_DYNAMIC_DRAW);
        indexBufferCapacity = indexBytes;
    }
    if (!lightIndices.empty()) {
        glBufferSubData(GL_TEXTURE_BUFFER, 0, static_cast<GLsizeiptr>(lightIndices.size() * sizeof(int32_t)), lightIndices.data());
    }
    glActiveTexture(GL_TEXTURE0 + indexUnit);
    glBindTexture(GL_TEXTURE_BUFFER, indexTexture);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R32I, indexBuffer);

    glBindBuffer(GL_TEXTURE_BUFFER, 0);

    shader.setUniform("lightDataTex", static_cast<int>(dataUnit));
    shader.setUniform("lightGridTex", static_cast<int>(gridUnit));
    shader.setUniform("lightIndexTex", static_cast<int>(indexUnit));
    shader.setUniform("numDirLights", numDirLights);
    shader.setUniform("numPointLights", numPointLights);
    shader.setUniform("numTotalLights", getTotalLights());
    shader.setUniform("lightGridOrigin", gridOriginX, gridOriginZ);
    shader.setUniform("lightGridInvCellSize", 1.0f / std::max(cellSize, 1e-4f));
    shader.setUniform("lightGridSize", LIGHT_GRID_SIZE);
    shader.setUniform("ambientLightColor", ambientColor);
}

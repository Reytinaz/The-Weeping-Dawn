#include "targetArch.hpp"
#include "chunkManager.hpp"
#include "engine.hpp"
#include "dimensionManager.hpp"
#include "biome.hpp"
#include <cfloat>
#include <cmath>
#include <algorithm>

static bool isChunkModified(const std::shared_ptr<Terrain>& chunk) {
    if (!chunk) return false;
    if (chunk->dirty) return true;
    for (const auto& obj : chunk->objects) {
        if (obj && obj->hierarchyDirty) return true;
    }
    return false;
}

ChunkManager::ChunkManager(int chunkSize, float gridSpacing, float heightScale, float viewDistance)
    : noise(nullptr), engine(nullptr), seed(0),
    chunkSize(chunkSize), gridSpacing(gridSpacing), heightScale(heightScale),
    viewDistance(static_cast<int>(viewDistance * 125)) {
}

ChunkManager::~ChunkManager() {
    shutdown();
}

void ChunkManager::ensureWorkersStartedLocked() {
    if (workersStarted) return;
    workersStarted = true;
    stopWorkers = false;
    unsigned int hw = std::thread::hardware_concurrency();
    unsigned int count = (hw > 2) ? std::min(hw - 1, 4u) : 2u;
    workers.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        workers.emplace_back(&ChunkManager::workerLoop, this);
    }
}

void ChunkManager::shutdown() {
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        stopWorkers = true;
        generationId++;
        pendingTasks.clear();
        readyChunks.clear();
        pendingIDs.clear();
        activeRequiredIDs.clear();
    }
    taskCV.notify_all();
    for (auto& w : workers) {
        if (w.joinable()) w.join();
    }
    workers.clear();
    workersStarted = false;
}

void ChunkManager::workerLoop() {
    while (true) {
        ChunkTask task;
        {
            std::unique_lock<std::mutex> lock(queueMutex);
            taskCV.wait(lock, [this]() { return stopWorkers || !pendingTasks.empty(); });
            if (stopWorkers) break;

            task = std::move(pendingTasks.back());
            pendingTasks.pop_back();

            if (task.generation != generationId || activeRequiredIDs.find(task.id) == activeRequiredIDs.end()) {
                pendingIDs.erase(task.id);
                continue;
            }
        }

        processTask(task);
    }
}

void ChunkManager::processTask(const ChunkTask& task) {
    if (!task.dimension || !task.noise || !engine) {
        std::lock_guard<std::mutex> lock(queueMutex);
        pendingIDs.erase(task.id);
        return;
    }

    auto chunk = std::make_shared<Terrain>(task.gridX, task.gridZ, chunkSize, chunkSize, gridSpacing, heightScale);
    chunk->noise = task.noise;
    chunk->setDimension(task.dimension);

    float chunkWorldSize = (chunkSize - 1) * gridSpacing;
    float chunkCenterX = (task.gridX + 0.5f) * chunkWorldSize;
    float chunkCenterZ = (task.gridZ + 0.5f) * chunkWorldSize;
    auto biome = task.dimension->getBiomeAt(chunkCenterX, chunkCenterZ, task.noise);
    if (!biome) {
        biome = BiomePresets::createPlainsBiome();
    }

    chunk->generateWithBiome(biome, static_cast<int>(task.seed));
    chunk->generateMaterials(task.noise, 0.2f);

    bool foundSaved = false;
    engine->worldManagment.loadChunkObjects(task.worldPath, task.dimension->name, task.gridX, task.gridZ, chunk->objects, foundSaved);
    if (!foundSaved) {
        chunk->generateStructures(task.seed, *engine);
        chunk->dirty = false;
    }

    std::lock_guard<std::mutex> lock(queueMutex);
    if (stopWorkers || task.generation != generationId || activeRequiredIDs.find(task.id) == activeRequiredIDs.end()) {
        pendingIDs.erase(task.id);
        return;
    }
    readyChunks.push_back(ReadyChunk{ std::move(chunk), task.generation });
}

void ChunkManager::setNoiseParams(float baseFreq, int octaves, float persistence) {
    this->baseFreq = baseFreq;
    this->octaves = octaves;
    this->persistence = persistence;
}

void ChunkManager::clear() {
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        generationId++;
        pendingTasks.clear();
        readyChunks.clear();
        pendingIDs.clear();
        activeRequiredIDs.clear();
    }
    if (thisDim) {
        thisDim->chunks.clear();
    }
}

void ChunkManager::update(const Vector3& cameraPos, float viewDistance) {
    if (!noise || !engine || !thisDim) return;
    thisDim->ensureMergedMaterialCache();

    float chunkWorldSize = (chunkSize - 1) * gridSpacing;
    int viewDistChunks = std::max(1, static_cast<int>(std::ceil(viewDistance * 125.0f / chunkWorldSize)));

    int camChunkX = static_cast<int>(std::floor(cameraPos.x / chunkWorldSize));
    int camChunkZ = static_cast<int>(std::floor(cameraPos.z / chunkWorldSize));

    std::unordered_set<int64_t> requiredIDs;
    int side = viewDistChunks * 2 + 1;
    requiredIDs.reserve(static_cast<size_t>(side * side));
    for (int z = camChunkZ - viewDistChunks; z <= camChunkZ + viewDistChunks; ++z) {
        for (int x = camChunkX - viewDistChunks; x <= camChunkX + viewDistChunks; ++x) {
            requiredIDs.insert(makeID(x, z));
        }
    }

    // Unload out-of-range chunks, saving only if modified.
    for (auto it = thisDim->chunks.begin(); it != thisDim->chunks.end(); ) {
        if (requiredIDs.find(it->first) == requiredIDs.end()) {
            auto& chunk = it->second;
            if (isChunkModified(chunk) && !engine->currentWorldPath.empty()) {
                engine->worldManagment.saveChunk(engine->currentWorldPath, thisDim->name, chunk);
            }
            for (auto& obj : chunk->objects) {
                engine->unregisterInstance(obj);
            }
            chunk->objects.clear();
            it = thisDim->chunks.erase(it);
        }
        else {
            ++it;
        }
    }

    // Cancel stale queued tasks and enqueue newly required chunks prioritized by distance to camera.
    bool addedTasks = false;
    uint64_t currentGen = 0;
    {
        std::lock_guard<std::mutex> lock(queueMutex);
        currentGen = generationId;
        activeRequiredIDs = requiredIDs;

        pendingTasks.erase(
            std::remove_if(pendingTasks.begin(), pendingTasks.end(), [&](const ChunkTask& t) {
                if (t.generation != generationId || requiredIDs.find(t.id) == requiredIDs.end()) {
                    pendingIDs.erase(t.id);
                    return true;
                }
                return false;
            }),
            pendingTasks.end()
        );

        for (int z = camChunkZ - viewDistChunks; z <= camChunkZ + viewDistChunks; ++z) {
            for (int x = camChunkX - viewDistChunks; x <= camChunkX + viewDistChunks; ++x) {
                int64_t id = makeID(x, z);
                if (thisDim->chunks.find(id) != thisDim->chunks.end()) continue;
                if (pendingIDs.find(id) != pendingIDs.end()) continue;

                pendingIDs.insert(id);
                ChunkTask task;
                task.id = id;
                task.gridX = x;
                task.gridZ = z;
                int dx = x - camChunkX;
                int dz = z - camChunkZ;
                task.distSq = dx * dx + dz * dz;
                task.generation = generationId;
                task.seed = seed;
                task.worldPath = engine->currentWorldPath;
                task.dimension = thisDim;
                task.noise = noise;
                pendingTasks.push_back(std::move(task));
                addedTasks = true;
            }
        }

        if (addedTasks) {
            for (auto& t : pendingTasks) {
                int dx = t.gridX - camChunkX;
                int dz = t.gridZ - camChunkZ;
                t.distSq = dx * dx + dz * dz;
            }
            // Closest chunks sit at the back for O(1) pop_back.
            std::sort(pendingTasks.begin(), pendingTasks.end(), [](const ChunkTask& a, const ChunkTask& b) {
                return a.distSq > b.distSq;
            });
            ensureWorkersStartedLocked();
        }
    }
    if (addedTasks) {
        taskCV.notify_all();
    }

    // Upload a bounded number of ready chunks per frame on the OpenGL thread.
    size_t processedThisFrame = 0;
    while (processedThisFrame < maxChunksPerFrame) {
        std::shared_ptr<Terrain> chunk;
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            while (!readyChunks.empty()) {
                ReadyChunk candidate = std::move(readyChunks.front());
                readyChunks.pop_front();
                if (!candidate.terrain) continue;
                if (candidate.generation != currentGen || requiredIDs.find(candidate.terrain->id) == requiredIDs.end()) {
                    pendingIDs.erase(candidate.terrain->id);
                    continue;
                }
                chunk = std::move(candidate.terrain);
                break;
            }
        }
        if (!chunk) break;

        chunk->buildBuffers();

        if (!chunk->getDiffuseTexture()) {
            if (chunk->getTexturePath().empty()) {
                if (!defaultTextureAttempted) {
                    defaultTextureAttempted = true;
                    auto tex = std::make_shared<Texture>();
                    if (tex->loadFromFile("assets/images/terrain/grass.jpg", true)) {
                        defaultTerrainTexture = std::move(tex);
                    }
                }
                if (defaultTerrainTexture) {
                    chunk->setDiffuseTexture(defaultTerrainTexture);
                }
            }
            else {
                chunk->setDiffuseTexture(chunk->getTexturePath());
            }
        }

        for (auto& rootInst : chunk->objects) {
            if (!rootInst) continue;
            engine->scene.workspace->addChild(rootInst);
            engine->registerInstance(rootInst, false);
            rootInst->clearHierarchyDirty(true);
        }
        chunk->dirty = false;

        thisDim->chunks[chunk->id] = chunk;
        {
            std::lock_guard<std::mutex> lock(queueMutex);
            pendingIDs.erase(chunk->id);
        }
        processedThisFrame++;
    }
}

std::vector<std::shared_ptr<Terrain>> ChunkManager::getVisibleChunks() const {
    std::vector<std::shared_ptr<Terrain>> result;
    if (!thisDim) return result;
    result.reserve(thisDim->chunks.size());
    for (const auto& pair : thisDim->chunks) {
        result.push_back(pair.second);
    }
    return result;
}

std::shared_ptr<Terrain> ChunkManager::getChunkAt(float worldX, float worldZ) {
    if (!thisDim) return nullptr;
    float chunkWorldSize = (chunkSize - 1) * gridSpacing;
    int gridX = static_cast<int>(std::floor(worldX / chunkWorldSize));
    int gridZ = static_cast<int>(std::floor(worldZ / chunkWorldSize));
    int64_t id = makeID(gridX, gridZ);

    auto it = thisDim->chunks.find(id);
    if (it != thisDim->chunks.end())
        return it->second;
    return nullptr;
}

float ChunkManager::getHeightAt(float worldX, float worldZ) const {
    if (!thisDim || thisDim->chunks.empty()) return 0.0f;

    float chunkWorldSize = (chunkSize - 1) * gridSpacing;
    int gridX = static_cast<int>(std::floor(worldX / chunkWorldSize));
    int gridZ = static_cast<int>(std::floor(worldZ / chunkWorldSize));
    auto direct = thisDim->chunks.find(makeID(gridX, gridZ));
    if (direct != thisDim->chunks.end() && direct->second) {
        return direct->second->getHeightAt(worldX, worldZ);
    }

    float minDist = FLT_MAX;
    std::shared_ptr<Terrain> closestChunk = nullptr;
    for (const auto& [id, chunk] : thisDim->chunks) {
        float centerX = chunk->m_originX + (chunk->getWidth() - 1) * chunk->getGridSpacing() * 0.5f;
        float centerZ = chunk->m_originZ + (chunk->getDepth() - 1) * chunk->getGridSpacing() * 0.5f;
        float dx = worldX - centerX;
        float dz = worldZ - centerZ;
        float dist = dx * dx + dz * dz;
        if (dist < minDist) {
            minDist = dist;
            closestChunk = chunk;
        }
    }

    return closestChunk ? closestChunk->getHeightAt(worldX, worldZ) : 0.0f;
}

std::shared_ptr<Terrain> ChunkManager::findChunkContaining(float worldX, float worldZ) const {
    if (!thisDim || thisDim->chunks.empty()) return nullptr;

    float chunkWorldSize = (chunkSize - 1) * gridSpacing;
    int gridX = static_cast<int>(std::floor(worldX / chunkWorldSize));
    int gridZ = static_cast<int>(std::floor(worldZ / chunkWorldSize));
    auto direct = thisDim->chunks.find(makeID(gridX, gridZ));
    if (direct != thisDim->chunks.end() && direct->second && direct->second->containsPoint(worldX, worldZ)) {
        return direct->second;
    }

    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dz == 0) continue;
            auto it = thisDim->chunks.find(makeID(gridX + dx, gridZ + dz));
            if (it != thisDim->chunks.end() && it->second && it->second->containsPoint(worldX, worldZ)) {
                return it->second;
            }
        }
    }

    if (direct != thisDim->chunks.end() && direct->second) {
        return direct->second;
    }
    return nullptr;
}

CaveColumn ChunkManager::sampleCaveColumn(float worldX, float worldZ) const {
    CaveColumn empty;
    auto chunk = findChunkContaining(worldX, worldZ);
    if (!chunk) return empty;
    return chunk->sampleCaveColumn(worldX, worldZ);
}

bool ChunkManager::hasNearbyCaveAt(float worldX, float worldZ, float pad) const {
    auto chunk = findChunkContaining(worldX, worldZ);
    if (!chunk) return false;
    return chunk->hasNearbyCaveAt(worldX, worldZ, pad);
}

bool ChunkManager::sampleTerrainSdf(const Vector3& worldPos, float& outSdf, Vector3& outNormalIntoAir) const {
    if (!thisDim || thisDim->chunks.empty()) return false;

    if (auto chunk = findChunkContaining(worldPos.x, worldPos.z)) {
        if (chunk->sampleTerrainSdf(worldPos.x, worldPos.y, worldPos.z, outSdf, &outNormalIntoAir)) {
            return true;
        }
    }

    constexpr float kEps = 0.25f;
    float surfY = getHeightAt(worldPos.x, worldPos.z);
    outSdf = surfY - worldPos.y;
    float hL = getHeightAt(worldPos.x - kEps, worldPos.z);
    float hR = getHeightAt(worldPos.x + kEps, worldPos.z);
    float hD = getHeightAt(worldPos.x, worldPos.z - kEps);
    float hU = getHeightAt(worldPos.x, worldPos.z + kEps);
    Vector3 n(hL - hR, 2.0f * kEps, hD - hU);
    float len = n.length();
    outNormalIntoAir = (len > 1e-6f) ? (n * (1.0f / len)) : Vector3(0.0f, 1.0f, 0.0f);
    return true;
}

float ChunkManager::getFloorHeightAt(float worldX, float worldZ, float refY) const {
    if (auto chunk = findChunkContaining(worldX, worldZ)) {
        return chunk->getFloorHeightAt(worldX, worldZ, refY);
    }
    return getHeightAt(worldX, worldZ);
}

void ChunkManager::getWorldBounds(Vector3& worldMin, Vector3& worldMax) const {
    if (!thisDim || thisDim->chunks.empty()) {
        worldMin = Vector3(-100, -100, -100);
        worldMax = Vector3(100, 100, 100);
        return;
    }
    worldMin = Vector3(FLT_MAX, FLT_MAX, FLT_MAX);
    worldMax = Vector3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const auto& pair : thisDim->chunks) {
        const auto& chunk = pair.second;
        if (!chunk) continue;
        Vector3 chunkMin, chunkMax;
        chunk->getWorldBounds(chunkMin, chunkMax);
        worldMin.x = std::min(worldMin.x, chunkMin.x);
        worldMin.y = std::min(worldMin.y, chunkMin.y);
        worldMin.z = std::min(worldMin.z, chunkMin.z);
        worldMax.x = std::max(worldMax.x, chunkMax.x);
        worldMax.y = std::max(worldMax.y, chunkMax.y);
        worldMax.z = std::max(worldMax.z, chunkMax.z);
    }
}
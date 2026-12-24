#ifndef CHUNK_MNG_HPP
#define CHUNK_MNG_HPP

#include "terrain.hpp"
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <cstdint>

class Engine;
class Dimension;

class ChunkManager {
public:
    ChunkManager(int chunkSize, float gridSpacing, float heightScale, float viewDistance);
    ~ChunkManager();

    ChunkManager(const ChunkManager&) = delete;
    ChunkManager& operator=(const ChunkManager&) = delete;

    void update(const Vector3& cameraPos, float viewDistance);
    std::vector<std::shared_ptr<Terrain>> getVisibleChunks() const;
    std::shared_ptr<Terrain> getChunkAt(float worldX, float worldZ);
    float getHeightAt(float worldX, float worldZ) const;
    CaveColumn sampleCaveColumn(float worldX, float worldZ) const;
    float getFloorHeightAt(float worldX, float worldZ, float refY) const;
    bool hasNearbyCaveAt(float worldX, float worldZ, float pad = 1.5f) const;
    bool sampleTerrainSdf(const Vector3& worldPos, float& outSdf, Vector3& outNormalIntoAir) const;
    void getWorldBounds(Vector3& worldMin, Vector3& worldMax) const;
    void setNoiseParams(float baseFreq, int octaves, float persistence);
    void clear();
    void shutdown();

    size_t maxChunksPerFrame = 2;
    std::shared_ptr<PerlinNoise> noise;
    Engine* engine;
    std::shared_ptr<Dimension> thisDim;
    unsigned int seed;

    int chunkSize;
    float gridSpacing;
    float heightScale;
    int viewDistance;
private:
    struct ChunkTask {
        int64_t id = 0;
        int gridX = 0;
        int gridZ = 0;
        int distSq = 0;
        uint64_t generation = 0;
        unsigned int seed = 0;
        std::string worldPath;
        std::shared_ptr<Dimension> dimension;
        std::shared_ptr<PerlinNoise> noise;
    };

    struct ReadyChunk {
        std::shared_ptr<Terrain> terrain;
        uint64_t generation = 0;
    };

    std::mutex queueMutex;
    std::condition_variable taskCV;
    std::vector<std::thread> workers;
    std::vector<ChunkTask> pendingTasks;
    std::deque<ReadyChunk> readyChunks;
    std::unordered_set<int64_t> pendingIDs;
    std::unordered_set<int64_t> activeRequiredIDs;
    uint64_t generationId = 0;
    bool workersStarted = false;
    bool stopWorkers = false;

    std::shared_ptr<Texture> defaultTerrainTexture;
    bool defaultTextureAttempted = false;

    float baseFreq = 0.05f;
    int octaves = 4;
    float persistence = 0.5f;

    std::shared_ptr<Terrain> findChunkContaining(float worldX, float worldZ) const;
    void ensureWorkersStartedLocked();
    void workerLoop();
    void processTask(const ChunkTask& task);

    static int64_t makeID(int gridX, int gridZ) {
        return (static_cast<int64_t>(gridX) << 32) | static_cast<uint32_t>(gridZ);
    }
};
#endif
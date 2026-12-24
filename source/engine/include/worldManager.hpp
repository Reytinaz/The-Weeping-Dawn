#ifndef WORLD_MANAGER_HPP
#define WORLD_MANAGER_HPP

#include "nlohmann/json.hpp"
#include "physics.hpp"
#include "Object3D.hpp"
#include "Container.hpp"
#include "dimensionManager.hpp"
#include <fstream>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <cstdint>

using json = nlohmann::json;
class Engine;

struct WorldInfo {
    std::string id;
    std::string name;
    std::string path;
    int seed = 0;
    int version = 1;
    int64_t createdAt = 0;
    int64_t lastPlayedAt = 0;
};

class WorldManager {
public:
    WorldManager() = default;
    ~WorldManager();

    WorldManager(const WorldManager&) = delete;
    WorldManager& operator=(const WorldManager&) = delete;

    std::vector<std::shared_ptr<Instance>>* getChunkObjetcs(const std::string& worldPath, const std::string& dimensionName, std::shared_ptr<Terrain>& chunk);
    bool loadChunkObjects(const std::string& worldPath, const std::string& dimensionName, int gridX, int gridZ,
        std::vector<std::shared_ptr<Instance>>& outObjects, bool& outFound);
    bool saveChunk(const std::string& filename, const std::string& dimensionName, std::shared_ptr<Terrain> chunk);
    std::shared_ptr<Terrain> loadChunk(const std::string& worldPath, const std::string& dimensionName, std::shared_ptr<PerlinNoise> noise, int gridX, int gridZ, float noiseParams[3], ChunkManager& cm);
    bool save(const std::string& filename, const std::map<std::string, std::shared_ptr<Dimension>>& dimensions);
    bool load(const std::string& filename, std::map<std::string, std::shared_ptr<Dimension>>& dimensions,
        std::shared_ptr<PerlinNoise> perlinNoise, ChunkManager& cm);
    bool createNewWorld(const std::string& filename,
        const std::string& worldName,
        int seed);
    std::vector<std::shared_ptr<Dimension>> getDimensions();

    void flushPendingSaves();
    void clearCache(const std::string& worldPath = "");

    int getWorldSeed(const std::string& filepath);
    std::string getWorldName(const std::string& filepath);
    std::vector<WorldInfo> listWorlds(const std::string& dir = "assets/data/worlds") const;
    bool deleteWorld(const std::string& filepath, const std::string& worldsRoot = "assets/data/worlds");

private:
    struct CachedChunk {
        json data;
        bool persistedOnDisk = false;
        uint64_t version = 0;
    };

    struct PendingWrite {
        std::string filePath;
        std::string worldKey;
        std::string dimensionName;
        std::string chunkKey;
        std::string payload;
        uint64_t version = 0;
    };

    using ChunkMap = std::unordered_map<std::string, CachedChunk>;
    using DimensionCache = std::unordered_map<std::string, ChunkMap>;
    using MissingMap = std::unordered_map<std::string, std::unordered_set<std::string>>;

    std::mutex stateMutex;
    std::condition_variable writeCV;
    std::condition_variable flushCV;
    std::thread writerThread;
    bool writerStarted = false;
    bool stopWriter = false;
    bool isWriting = false;
    uint64_t nextWriteVersion = 1;

    std::unordered_map<std::string, DimensionCache> chunkCache;
    std::unordered_map<std::string, MissingMap> missingChunks;
    std::deque<PendingWrite> writeQueue;

    void ensureWriterStartedLocked();
    void enqueueWriteLocked(PendingWrite&& write);
    void writerLoop();
};

#endif
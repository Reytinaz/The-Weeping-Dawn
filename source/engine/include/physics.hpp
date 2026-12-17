#ifndef PHYSICS_HPP
#define PHYSICS_HPP

#include "Object3D.hpp"
#include "chunkManager.hpp"
#include <cstdint>
#include <unordered_map>
#include <vector>

struct RaycastHit {
    bool hit = false;
    float distance = 0.0f;
    Vector3 point;
    Vector3 normal;
    std::shared_ptr<Object3D> object;
};

class Physics {
public:
    Physics() = default;
    ~Physics() = default;

    void addObject(std::shared_ptr<Object3D> obj);
    void removeObject(std::shared_ptr<Object3D> obj);
    void clear();
    void wakeAll();
    void resetAccumulator() { accumulator = 0.0f; }

    // Steps simulation using a fixed timestep accumulator.
    void update(float deltaTime);
    // Runs exactly one simulation step of duration dt (clamped to safe range).
    void stepOnce(float dt);

    void setChunkManager(ChunkManager* chunkManage);
    std::vector<std::shared_ptr<Object3D>>& getObjects() { return objects; }
    const std::vector<std::shared_ptr<Object3D>>& getObjects() const { return objects; }

    bool raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
                 RaycastHit& outHit, const std::vector<std::shared_ptr<Object3D>>& ignoreList) const;
    bool raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
                 Vector3& hitPoint, std::shared_ptr<Object3D>& hitObject,
                 std::vector<std::shared_ptr<Object3D>> ignoreList);
    bool raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
                 Vector3& hitPoint, std::shared_ptr<Object3D>& hitObject);

    size_t getActiveBodyCount() const { return activeBodyCount; }
    size_t getSleepingBodyCount() const { return sleepingBodyCount; }
    size_t getContactCount() const { return lastContactCount; }

    Vector3 gravity = Vector3(0.0f, -9.81f, 0.0f);
    float fixedTimeStep = 1.0f / 60.0f;
    int maxSubSteps = 4;
    int velocityIterations = 8;
    float broadphaseCellSize = 4.0f;

private:
    struct OBB {
        Vector3 center;
        Vector3 axes[3];
        Vector3 halfSize;
    };

    struct BodyProxy {
        Object3D* obj = nullptr;
        OBB obb;
        Vector3 aabbMin;
        Vector3 aabbMax;
        float invMass = 0.0f;
        Vector3 invInertiaLocal;
        bool isStatic = true;
        bool isSleeping = false;
        bool isChild = false;
        bool inContact = false;
        bool dirtyTransform = false;
    };

    struct ContactConstraint {
        size_t idxA = 0;
        size_t idxB = 0;
        Vector3 normal; // points from A toward B
        Vector3 ra;
        Vector3 rb;
        float penetration = 0.0f;
        float restitution = 0.0f;
        float friction = 0.5f;
        float normalMass = 0.0f;
        float restitutionBias = 0.0f;
        float accumulatedNormalImpulse = 0.0f;
        Vector3 accumulatedTangentImpulse;
    };

    std::vector<std::shared_ptr<Object3D>> objects;
    ChunkManager* chunkManager = nullptr;
    float accumulator = 0.0f;

    // Reusable per-step scratch buffers to minimize heap allocations.
    std::vector<BodyProxy> proxies;
    std::vector<ContactConstraint> contacts;
    std::unordered_map<int64_t, std::vector<size_t>> spatialGrid;
    std::vector<size_t> largeBodies;
    std::vector<uint32_t> pairStamps;
    uint32_t currentStamp = 1;

    size_t activeBodyCount = 0;
    size_t sleepingBodyCount = 0;
    size_t lastContactCount = 0;

    static void extractOBB(const Object3D* obj, OBB& outObb);
    static void computeAABB(const OBB& obb, Vector3& outMin, Vector3& outMax);
    static Vector3 applyInvInertiaWorld(const BodyProxy& body, const Vector3& v);
    static void computeMassProperties(BodyProxy& proxy);
    static void activateProxy(BodyProxy& proxy);
    static bool testOBBvsOBB(const OBB& a, const OBB& b, Vector3& outNormal, float& outPenetration, Vector3& outContactPoint);
    void buildBroadphaseAndContacts();
    void testCandidatePair(size_t i, size_t j);
    void resolveTerrainContacts(float dt);
    void solveVelocities();
    void solvePositions();
};

#endif
#include "physics.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr float kMaxLinearSpeed = 50.0f;
constexpr float kMaxAngularSpeed = 25.0f;
constexpr float kSleepLinearThresholdSq = 0.06f * 0.06f;
constexpr float kSleepAngularThresholdSq = 0.08f * 0.08f;
constexpr float kSleepTimeRequired = 0.55f;
constexpr float kRestitutionVelocityThreshold = -0.8f;
constexpr float kPenetrationSlop = 0.005f;
constexpr float kPositionCorrectionPercent = 0.65f;
constexpr float kMaxPositionCorrection = 0.25f;

int64_t hashCell(int cx, int cy, int cz) {
    const uint64_t ux = static_cast<uint64_t>(static_cast<int64_t>(cx)) & 0x1FFFFFULL;
    const uint64_t uy = static_cast<uint64_t>(static_cast<int64_t>(cy)) & 0x1FFFFFULL;
    const uint64_t uz = static_cast<uint64_t>(static_cast<int64_t>(cz)) & 0x1FFFFFULL;
    return static_cast<int64_t>((ux << 42) | (uy << 21) | uz);
}

bool aabbOverlap(const Vector3& minA, const Vector3& maxA, const Vector3& minB, const Vector3& maxB) {
    return (minA.x <= maxB.x && maxA.x >= minB.x) &&
           (minA.y <= maxB.y && maxA.y >= minB.y) &&
           (minA.z <= maxB.z && maxA.z >= minB.z);
}

void projectOBB(const Vector3& axis, const Vector3& center, const Vector3 axes[3], const Vector3& halfSize, float& outMin, float& outMax) {
    float p = axis.dot(center);
    float e = std::abs(axis.dot(axes[0])) * halfSize.x
            + std::abs(axis.dot(axes[1])) * halfSize.y
            + std::abs(axis.dot(axes[2])) * halfSize.z;
    outMin = p - e;
    outMax = p + e;
}

Vector3 averageSupportPoint(const Vector3& center, const Vector3 axes[3], const Vector3& halfSize, const Vector3& dir) {
    float bestProj = -std::numeric_limits<float>::max();
    Vector3 corners[8];
    float projs[8];

    int idx = 0;
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sy = -1; sy <= 1; sy += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                Vector3 c = center
                    + axes[0] * (halfSize.x * static_cast<float>(sx))
                    + axes[1] * (halfSize.y * static_cast<float>(sy))
                    + axes[2] * (halfSize.z * static_cast<float>(sz));
                float p = c.dot(dir);
                corners[idx] = c;
                projs[idx] = p;
                if (p > bestProj) bestProj = p;
                ++idx;
            }
        }
    }

    Vector3 sum(0.0f, 0.0f, 0.0f);
    int count = 0;
    constexpr float kTieEps = 1e-3f;
    for (int i = 0; i < 8; ++i) {
        if (projs[i] >= bestProj - kTieEps) {
            sum += corners[i];
            ++count;
        }
    }
    return (count > 0) ? (sum / static_cast<float>(count)) : center;
}

Vector3 clampPointToOBB(const Vector3& p, const Vector3& center, const Vector3 axes[3], const Vector3& halfSize) {
    Vector3 d = p - center;
    float lx = std::clamp(d.dot(axes[0]), -halfSize.x, halfSize.x);
    float ly = std::clamp(d.dot(axes[1]), -halfSize.y, halfSize.y);
    float lz = std::clamp(d.dot(axes[2]), -halfSize.z, halfSize.z);
    return center + axes[0] * lx + axes[1] * ly + axes[2] * lz;
}

bool hasObject3DParent(const Object3D* obj) {
    if (!obj) return false;
    auto p = obj->parent.lock();
    while (p) {
        if (std::dynamic_pointer_cast<Object3D>(p)) return true;
        p = p->parent.lock();
    }
    return false;
}

void clampVectorLength(Vector3& v, float maxLen) {
    float lenSq = v.lengthSquared();
    if (lenSq > maxLen * maxLen) {
        v *= (maxLen / std::sqrt(lenSq));
    }
}
} // namespace

void Physics::addObject(std::shared_ptr<Object3D> obj) {
    if (obj && std::find(objects.begin(), objects.end(), obj) == objects.end()) {
        obj->wakeUp();
        objects.push_back(std::move(obj));
    }
}

void Physics::removeObject(std::shared_ptr<Object3D> obj) {
    auto newEnd = std::remove(objects.begin(), objects.end(), obj);
    if (newEnd != objects.end()) {
        objects.erase(newEnd, objects.end());
        wakeAll();
    }
}

void Physics::clear() {
    objects.clear();
    proxies.clear();
    contacts.clear();
    spatialGrid.clear();
    largeBodies.clear();
    accumulator = 0.0f;
    activeBodyCount = 0;
    sleepingBodyCount = 0;
    lastContactCount = 0;
}

void Physics::wakeAll() {
    for (auto& obj : objects) {
        if (obj) obj->wakeUp();
    }
}

void Physics::setChunkManager(ChunkManager* terr) {
    chunkManager = terr;
}

void Physics::extractOBB(const Object3D* obj, OBB& outObb) {
    Matrix4 world = obj->getWorldTransform();
    const float* d = world.ptr();

    // Colliders follow Object3D::scale (via getWorldTransform); modelScale is visual-only.
    outObb.center = Vector3(d[12], d[13], d[14]);

    Vector3 col0(d[0], d[1], d[2]);
    Vector3 col1(d[4], d[5], d[6]);
    Vector3 col2(d[8], d[9], d[10]);

    float sx = col0.length();
    float sy = col1.length();
    float sz = col2.length();

    outObb.axes[0] = (sx > 1e-6f) ? (col0 / sx) : Vector3(1.0f, 0.0f, 0.0f);
    outObb.axes[1] = (sy > 1e-6f) ? (col1 / sy) : Vector3(0.0f, 1.0f, 0.0f);
    outObb.axes[2] = (sz > 1e-6f) ? (col2 / sz) : Vector3(0.0f, 0.0f, 1.0f);

    outObb.halfSize = Vector3(
        std::max(sx * 0.5f, 1e-3f),
        std::max(sy * 0.5f, 1e-3f),
        std::max(sz * 0.5f, 1e-3f)
    );
}

void Physics::computeAABB(const OBB& obb, Vector3& outMin, Vector3& outMax) {
    Vector3 ext(
        std::abs(obb.axes[0].x) * obb.halfSize.x + std::abs(obb.axes[1].x) * obb.halfSize.y + std::abs(obb.axes[2].x) * obb.halfSize.z,
        std::abs(obb.axes[0].y) * obb.halfSize.x + std::abs(obb.axes[1].y) * obb.halfSize.y + std::abs(obb.axes[2].y) * obb.halfSize.z,
        std::abs(obb.axes[0].z) * obb.halfSize.x + std::abs(obb.axes[1].z) * obb.halfSize.y + std::abs(obb.axes[2].z) * obb.halfSize.z
    );
    outMin = obb.center - ext;
    outMax = obb.center + ext;
}

Vector3 Physics::applyInvInertiaWorld(const BodyProxy& body, const Vector3& v) {
    if (body.invMass <= 0.0f) return Vector3(0.0f, 0.0f, 0.0f);
    const Vector3& ii = body.invInertiaLocal;
    if (ii.x <= 0.0f && ii.y <= 0.0f && ii.z <= 0.0f) return Vector3(0.0f, 0.0f, 0.0f);
    return body.obb.axes[0] * (v.dot(body.obb.axes[0]) * ii.x)
         + body.obb.axes[1] * (v.dot(body.obb.axes[1]) * ii.y)
         + body.obb.axes[2] * (v.dot(body.obb.axes[2]) * ii.z);
}

void Physics::computeMassProperties(BodyProxy& proxy) {
    Object3D* obj = proxy.obj;
    if (!obj || obj->isStatic || proxy.isChild) {
        proxy.invMass = 0.0f;
        proxy.invInertiaLocal = Vector3(0.0f, 0.0f, 0.0f);
        proxy.isStatic = true;
        proxy.isSleeping = false;
        return;
    }

    proxy.isStatic = false;
    float safeMass = std::max(obj->mass, 1e-4f);
    proxy.invMass = 1.0f / safeMass;

    if (obj->lockRotation) {
        proxy.invInertiaLocal = Vector3(0.0f, 0.0f, 0.0f);
    }
    else {
        float w = proxy.obb.halfSize.x * 2.0f;
        float h = proxy.obb.halfSize.y * 2.0f;
        float d = proxy.obb.halfSize.z * 2.0f;
        float ix = safeMass * (h * h + d * d) / 12.0f;
        float iy = safeMass * (w * w + d * d) / 12.0f;
        float iz = safeMass * (w * w + h * h) / 12.0f;
        proxy.invInertiaLocal = Vector3(
            ix > 1e-6f ? 1.0f / ix : 0.0f,
            iy > 1e-6f ? 1.0f / iy : 0.0f,
            iz > 1e-6f ? 1.0f / iz : 0.0f
        );
    }
}

void Physics::activateProxy(BodyProxy& proxy) {
    if (proxy.obj && !proxy.obj->isStatic && !proxy.isChild) {
        proxy.obj->wakeUp();
        proxy.isSleeping = false;
    }
    computeMassProperties(proxy);
}

bool Physics::raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
                      RaycastHit& outHit, const std::vector<std::shared_ptr<Object3D>>& ignoreList) const {
    outHit = RaycastHit{};
    if (maxDistance <= 0.0f) return false;
    float dirLenSq = direction.lengthSquared();
    if (dirLenSq <= 1e-12f) return false;
    Vector3 dir = direction * (1.0f / std::sqrt(dirLenSq));

    float closestDist = maxDistance;
    bool hitAny = false;

    for (const auto& obj : objects) {
        if (!obj || !obj->canRaycast) continue;
        if (!ignoreList.empty() && std::find(ignoreList.begin(), ignoreList.end(), obj) != ignoreList.end()) {
            continue;
        }

        OBB obb;
        extractOBB(obj.get(), obb);

        // Quick bounding-sphere reject before local-space slab test.
        Vector3 toCenter = obb.center - origin;
        float radiusSq = obb.halfSize.lengthSquared();
        float proj = toCenter.dot(dir);
        if (proj < 0.0f && toCenter.lengthSquared() > radiusSq) continue;
        float perpSq = toCenter.lengthSquared() - proj * proj;
        if (perpSq > radiusSq) continue;

        float tMin = 0.0f;
        float tMax = closestDist;
        int hitAxis = -1;
        float hitSign = 1.0f;
        bool inside = true;
        bool missed = false;

        const float halfArr[3] = { obb.halfSize.x, obb.halfSize.y, obb.halfSize.z };

        for (int i = 0; i < 3; ++i) {
            const Vector3& axis = obb.axes[i];
            float e = axis.dot(toCenter);
            float f = axis.dot(dir);
            float h = halfArr[i];

            if (std::abs(e) > h) inside = false;

            if (std::abs(f) > 1e-6f) {
                float invF = 1.0f / f;
                float t1 = (e - h) * invF;
                float t2 = (e + h) * invF;
                float sign = -1.0f;
                if (t1 > t2) {
                    std::swap(t1, t2);
                    sign = 1.0f;
                }
                if (t1 > tMin) {
                    tMin = t1;
                    hitAxis = i;
                    hitSign = sign;
                }
                tMax = std::min(tMax, t2);
                if (tMin > tMax) {
                    missed = true;
                    break;
                }
            }
            else if (std::abs(e) > h) {
                missed = true;
                break;
            }
        }

        if (!missed && tMin <= tMax && tMin >= 0.0f && tMin < closestDist) {
            closestDist = tMin;
            outHit.hit = true;
            outHit.distance = tMin;
            outHit.point = origin + dir * tMin;
            outHit.normal = (hitAxis >= 0 && !inside) ? (obb.axes[hitAxis] * hitSign) : -dir;
            outHit.object = obj;
            hitAny = true;
        }
    }

    return hitAny;
}

bool Physics::raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
                      Vector3& hitPoint, std::shared_ptr<Object3D>& hitObject,
                      std::vector<std::shared_ptr<Object3D>> ignoreList) {
    RaycastHit hit;
    if (raycast(origin, direction, maxDistance, hit, ignoreList)) {
        hitPoint = hit.point;
        hitObject = hit.object;
        return true;
    }
    return false;
}

bool Physics::raycast(const Vector3& origin, const Vector3& direction, float maxDistance,
                      Vector3& hitPoint, std::shared_ptr<Object3D>& hitObject) {
    static const std::vector<std::shared_ptr<Object3D>> emptyIgnore;
    RaycastHit hit;
    if (raycast(origin, direction, maxDistance, hit, emptyIgnore)) {
        hitPoint = hit.point;
        hitObject = hit.object;
        return true;
    }
    return false;
}

bool Physics::testOBBvsOBB(const OBB& a, const OBB& b, Vector3& outNormal, float& outPenetration, Vector3& outContactPoint) {
    Vector3 axes[15];
    int axisCount = 0;

    for (int i = 0; i < 3; ++i) axes[axisCount++] = a.axes[i];
    for (int i = 0; i < 3; ++i) axes[axisCount++] = b.axes[i];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            Vector3 c = a.axes[i].cross(b.axes[j]);
            float lenSq = c.lengthSquared();
            if (lenSq > 1e-8f) {
                axes[axisCount++] = c * (1.0f / std::sqrt(lenSq));
            }
        }
    }

    float bestOverlap = std::numeric_limits<float>::max();
    float bestWeighted = std::numeric_limits<float>::max();
    Vector3 bestAxis(0.0f, 1.0f, 0.0f);
    int bestAxisIndex = 0;
    const Vector3 centerDelta = b.center - a.center;

    for (int i = 0; i < axisCount; ++i) {
        const Vector3& axis = axes[i];
        float minA, maxA, minB, maxB;
        projectOBB(axis, a.center, a.axes, a.halfSize, minA, maxA);
        projectOBB(axis, b.center, b.axes, b.halfSize, minB, maxB);

        if (maxA < minB || maxB < minA) {
            return false;
        }

        float overlap = std::min(maxA, maxB) - std::max(minA, minB);
        // Slightly prefer face axes (0..5) over edge-edge axes (6..14) to prevent stacking jitter.
        float weighted = (i >= 6) ? (overlap * 1.03f + 0.002f) : overlap;
        if (weighted < bestWeighted) {
            bestWeighted = weighted;
            bestOverlap = overlap;
            bestAxis = (centerDelta.dot(axis) < 0.0f) ? -axis : axis;
            bestAxisIndex = i;
        }
    }

    outNormal = bestAxis;
    outPenetration = bestOverlap;

    if (bestAxisIndex < 3) {
        // Face of A is reference; deepest averaged vertex of B along -normal, clamped to A.
        Vector3 supB = averageSupportPoint(b.center, b.axes, b.halfSize, -bestAxis);
        outContactPoint = clampPointToOBB(supB, a.center, a.axes, a.halfSize);
    }
    else if (bestAxisIndex < 6) {
        // Face of B is reference; deepest averaged vertex of A along +normal, clamped to B.
        Vector3 supA = averageSupportPoint(a.center, a.axes, a.halfSize, bestAxis);
        outContactPoint = clampPointToOBB(supA, b.center, b.axes, b.halfSize);
    }
    else {
        Vector3 supA = averageSupportPoint(a.center, a.axes, a.halfSize, bestAxis);
        Vector3 supB = averageSupportPoint(b.center, b.axes, b.halfSize, -bestAxis);
        Vector3 clampedA = clampPointToOBB(supA, b.center, b.axes, b.halfSize);
        Vector3 clampedB = clampPointToOBB(supB, a.center, a.axes, a.halfSize);
        outContactPoint = (clampedA + clampedB) * 0.5f;
    }

    return true;
}

void Physics::testCandidatePair(size_t i, size_t j) {
    if (i == j) return;
    if (i > j) std::swap(i, j);

    BodyProxy& pa = proxies[i];
    BodyProxy& pb = proxies[j];

    const bool aInactive = pa.isStatic || pa.isSleeping;
    const bool bInactive = pb.isStatic || pb.isSleeping;
    if (aInactive && bInactive) return;

    if (!aabbOverlap(pa.aabbMin, pa.aabbMax, pb.aabbMin, pb.aabbMax)) return;

    Vector3 normal;
    float penetration = 0.0f;
    Vector3 contactPoint;
    if (!testOBBvsOBB(pa.obb, pb.obb, normal, penetration, contactPoint)) return;

    if (pa.isSleeping && !pb.isStatic && !pb.isSleeping) {
        activateProxy(pa);
    }
    if (pb.isSleeping && !pa.isStatic && !pa.isSleeping) {
        activateProxy(pb);
    }

    if (pa.invMass <= 0.0f && pb.invMass <= 0.0f) return;

    pa.inContact = true;
    pb.inContact = true;

    ContactConstraint c;
    c.idxA = i;
    c.idxB = j;
    c.normal = normal;
    c.ra = contactPoint - pa.obb.center;
    c.rb = contactPoint - pb.obb.center;
    c.penetration = penetration;
    const bool skipWallFriction = std::abs(normal.y) < 0.7f &&
        ((!pa.isStatic && pa.obj->ignoreWallFriction) ||
         (!pb.isStatic && pb.obj->ignoreWallFriction));
    c.friction = skipWallFriction
        ? 0.0f
        : std::sqrt(std::max(0.0f, pa.obj->friction) * std::max(0.0f, pb.obj->friction));
    c.restitution = std::min(std::clamp(pa.obj->restitution, 0.0f, 1.0f),
                             std::clamp(pb.obj->restitution, 0.0f, 1.0f));

    Vector3 raCrossN = c.ra.cross(normal);
    Vector3 rbCrossN = c.rb.cross(normal);
    float angA = applyInvInertiaWorld(pa, raCrossN).cross(c.ra).dot(normal);
    float angB = applyInvInertiaWorld(pb, rbCrossN).cross(c.rb).dot(normal);
    float kNormal = pa.invMass + pb.invMass + std::max(0.0f, angA) + std::max(0.0f, angB);
    c.normalMass = (kNormal > 1e-8f) ? (1.0f / kNormal) : 0.0f;

    Vector3 velA = pa.obj->velocity + pa.obj->angularVelocity.cross(c.ra);
    Vector3 velB = pb.obj->velocity + pb.obj->angularVelocity.cross(c.rb);
    float vn = (velB - velA).dot(normal);
    c.restitutionBias = (vn < kRestitutionVelocityThreshold) ? (-c.restitution * vn) : 0.0f;

    contacts.push_back(c);
}

void Physics::buildBroadphaseAndContacts() {
    contacts.clear();
    const size_t n = proxies.size();
    if (n < 2) return;

    std::vector<uint8_t> queued(n, 0);
    std::vector<uint8_t> processed(n, 0);
    std::vector<size_t> worklist;
    worklist.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (!proxies[i].isStatic && !proxies[i].isSleeping) {
            queued[i] = 1;
            worklist.push_back(i);
        }
    }
    if (worklist.empty()) return;

    auto visitNeighbor = [&](size_t i, size_t j) {
        if (i == j || processed[j]) return;
        const bool jWasSleeping = proxies[j].isSleeping;
        testCandidatePair(i, j);
        if (jWasSleeping && !proxies[j].isSleeping && !queued[j]) {
            queued[j] = 1;
            worklist.push_back(j);
        }
    };

    // For very small scenes, a direct AABB loop skips hash overhead completely.
    if (n <= 24) {
        for (size_t wi = 0; wi < worklist.size(); ++wi) {
            const size_t i = worklist[wi];
            for (size_t j = 0; j < n; ++j) {
                visitNeighbor(i, j);
            }
            processed[i] = 1;
        }
        return;
    }

    for (auto& kv : spatialGrid) {
        kv.second.clear();
    }
    largeBodies.clear();

    const float cellSize = std::max(broadphaseCellSize, 1.0f);
    const float invCell = 1.0f / cellSize;
    const float largeThreshold = cellSize * 4.0f;

    for (size_t i = 0; i < n; ++i) {
        const BodyProxy& p = proxies[i];
        Vector3 span = p.aabbMax - p.aabbMin;
        if (span.x > largeThreshold || span.y > largeThreshold || span.z > largeThreshold) {
            largeBodies.push_back(i);
            continue;
        }
        int minX = static_cast<int>(std::floor(p.aabbMin.x * invCell));
        int maxX = static_cast<int>(std::floor(p.aabbMax.x * invCell));
        int minY = static_cast<int>(std::floor(p.aabbMin.y * invCell));
        int maxY = static_cast<int>(std::floor(p.aabbMax.y * invCell));
        int minZ = static_cast<int>(std::floor(p.aabbMin.z * invCell));
        int maxZ = static_cast<int>(std::floor(p.aabbMax.z * invCell));

        for (int cz = minZ; cz <= maxZ; ++cz) {
            for (int cy = minY; cy <= maxY; ++cy) {
                for (int cx = minX; cx <= maxX; ++cx) {
                    spatialGrid[hashCell(cx, cy, cz)].push_back(i);
                }
            }
        }
    }

    if (pairStamps.size() < n) {
        pairStamps.assign(n, 0);
        currentStamp = 1;
    }

    // Query cells overlapped by awake dynamic bodies (and any sleeping bodies woken during this substep).
    for (size_t wi = 0; wi < worklist.size(); ++wi) {
        const size_t i = worklist[wi];
        const BodyProxy& p = proxies[i];

        ++currentStamp;
        if (currentStamp == 0) {
            std::fill(pairStamps.begin(), pairStamps.end(), 0);
            currentStamp = 1;
        }
        pairStamps[i] = currentStamp;

        for (size_t largeIdx : largeBodies) {
            if (pairStamps[largeIdx] == currentStamp) continue;
            pairStamps[largeIdx] = currentStamp;
            visitNeighbor(i, largeIdx);
        }

        Vector3 span = p.aabbMax - p.aabbMin;
        if (span.x > largeThreshold || span.y > largeThreshold || span.z > largeThreshold) {
            // Large dynamic body tests all other bodies once.
            for (size_t j = 0; j < n; ++j) {
                if (pairStamps[j] == currentStamp) continue;
                pairStamps[j] = currentStamp;
                visitNeighbor(i, j);
            }
            processed[i] = 1;
            continue;
        }

        int minX = static_cast<int>(std::floor(p.aabbMin.x * invCell));
        int maxX = static_cast<int>(std::floor(p.aabbMax.x * invCell));
        int minY = static_cast<int>(std::floor(p.aabbMin.y * invCell));
        int maxY = static_cast<int>(std::floor(p.aabbMax.y * invCell));
        int minZ = static_cast<int>(std::floor(p.aabbMin.z * invCell));
        int maxZ = static_cast<int>(std::floor(p.aabbMax.z * invCell));

        for (int cz = minZ; cz <= maxZ; ++cz) {
            for (int cy = minY; cy <= maxY; ++cy) {
                for (int cx = minX; cx <= maxX; ++cx) {
                    auto it = spatialGrid.find(hashCell(cx, cy, cz));
                    if (it == spatialGrid.end()) continue;
                    for (size_t j : it->second) {
                        if (pairStamps[j] == currentStamp) continue;
                        pairStamps[j] = currentStamp;
                        visitNeighbor(i, j);
                    }
                }
            }
        }
        processed[i] = 1;
    }
}

void Physics::solveVelocities() {
    if (contacts.empty()) return;

    const int iters = std::max(velocityIterations, 1);
    for (int iter = 0; iter < iters; ++iter) {
        for (auto& c : contacts) {
            BodyProxy& pa = proxies[c.idxA];
            BodyProxy& pb = proxies[c.idxB];
            Object3D* a = pa.obj;
            Object3D* b = pb.obj;

            // Normal impulse
            Vector3 velA = a->velocity + a->angularVelocity.cross(c.ra);
            Vector3 velB = b->velocity + b->angularVelocity.cross(c.rb);
            Vector3 vRel = velB - velA;
            float vn = vRel.dot(c.normal);

            float lambda = (c.restitutionBias - vn) * c.normalMass;
            float oldNormal = c.accumulatedNormalImpulse;
            c.accumulatedNormalImpulse = std::max(0.0f, oldNormal + lambda);
            float deltaNormal = c.accumulatedNormalImpulse - oldNormal;

            if (std::abs(deltaNormal) > 1e-8f) {
                Vector3 impulse = c.normal * deltaNormal;
                if (pa.invMass > 0.0f) {
                    a->velocity -= impulse * pa.invMass;
                    a->angularVelocity -= applyInvInertiaWorld(pa, c.ra.cross(impulse));
                }
                if (pb.invMass > 0.0f) {
                    b->velocity += impulse * pb.invMass;
                    b->angularVelocity += applyInvInertiaWorld(pb, c.rb.cross(impulse));
                }
            }

            // Coulomb friction impulse
            if (c.friction > 1e-5f && c.accumulatedNormalImpulse > 0.0f) {
                velA = a->velocity + a->angularVelocity.cross(c.ra);
                velB = b->velocity + b->angularVelocity.cross(c.rb);
                vRel = velB - velA;
                Vector3 vt = vRel - c.normal * vRel.dot(c.normal);
                float vtLenSq = vt.lengthSquared();
                if (vtLenSq > 1e-10f) {
                    Vector3 tangent = vt * (1.0f / std::sqrt(vtLenSq));
                    Vector3 raCrossT = c.ra.cross(tangent);
                    Vector3 rbCrossT = c.rb.cross(tangent);
                    float angA = applyInvInertiaWorld(pa, raCrossT).cross(c.ra).dot(tangent);
                    float angB = applyInvInertiaWorld(pb, rbCrossT).cross(c.rb).dot(tangent);
                    float kTangent = pa.invMass + pb.invMass + std::max(0.0f, angA) + std::max(0.0f, angB);
                    if (kTangent > 1e-8f) {
                        float jt = -vt.dot(tangent) / kTangent;
                        Vector3 oldTangent = c.accumulatedTangentImpulse;
                        Vector3 newTangent = oldTangent + tangent * jt;
                        float maxFriction = c.friction * c.accumulatedNormalImpulse;
                        float newLenSq = newTangent.lengthSquared();
                        if (newLenSq > maxFriction * maxFriction) {
                            newTangent *= (maxFriction / std::sqrt(newLenSq));
                        }
                        Vector3 deltaTangent = newTangent - oldTangent;
                        c.accumulatedTangentImpulse = newTangent;

                        if (pa.invMass > 0.0f) {
                            a->velocity -= deltaTangent * pa.invMass;
                            a->angularVelocity -= applyInvInertiaWorld(pa, c.ra.cross(deltaTangent));
                        }
                        if (pb.invMass > 0.0f) {
                            b->velocity += deltaTangent * pb.invMass;
                            b->angularVelocity += applyInvInertiaWorld(pb, c.rb.cross(deltaTangent));
                        }
                    }
                }
            }
        }
    }
}

void Physics::solvePositions() {
    for (const auto& c : contacts) {
        BodyProxy& pa = proxies[c.idxA];
        BodyProxy& pb = proxies[c.idxB];
        float invMassSum = pa.invMass + pb.invMass;
        if (invMassSum <= 0.0f) continue;

        float depth = c.penetration - kPenetrationSlop;
        if (depth <= 0.0f) continue;

        float corrMag = std::min(depth * kPositionCorrectionPercent, kMaxPositionCorrection) / invMassSum;
        if (pa.invMass > 0.0f) {
            pa.obj->position -= c.normal * (corrMag * pa.invMass);
        }
        if (pb.invMass > 0.0f) {
            pb.obj->position += c.normal * (corrMag * pb.invMass);
        }
    }
}

void Physics::resolveTerrainContacts(float dt) {
    if (!chunkManager) return;
    constexpr float kSampleEps = 0.25f;
    constexpr float kTerrainFriction = 0.7f;

    auto applyFloorContact = [&](BodyProxy& p, Object3D* obj, float floorY, float bottomY, const Vector3& normal) {
        float penetration = floorY - bottomY;
        obj->position.y += penetration;
        p.inContact = true;

        float vn = obj->velocity.dot(normal);
        if (vn < 0.0f) {
            float e = (vn < kRestitutionVelocityThreshold) ? std::clamp(obj->restitution, 0.0f, 1.0f) : 0.0f;
            float jn = -(1.0f + e) * vn;
            obj->velocity += normal * jn;

            Vector3 vt = obj->velocity - normal * obj->velocity.dot(normal);
            float vtLen = vt.length();
            if (vtLen > 1e-5f) {
                const bool skipCliffFriction = obj->ignoreWallFriction && normal.y < 0.7f;
                float mu = skipCliffFriction
                    ? 0.0f
                    : std::sqrt(std::max(0.0f, obj->friction) * kTerrainFriction);
                float maxDrop = mu * jn;
                float newSpeed = std::max(0.0f, vtLen - maxDrop);
                Vector3 vNorm = normal * obj->velocity.dot(normal);
                obj->velocity = vNorm + vt * (newSpeed / vtLen);
            }
        }

        if (!obj->lockRotation) {
            float spinDamp = std::exp(-8.0f * dt);
            obj->angularVelocity.x *= spinDamp;
            obj->angularVelocity.z *= spinDamp;
        }
    };

    for (auto& p : proxies) {
        if (p.invMass <= 0.0f || p.isSleeping) continue;
        Object3D* obj = p.obj;

        float halfX = std::abs(p.obb.axes[0].x) * p.obb.halfSize.x
                    + std::abs(p.obb.axes[1].x) * p.obb.halfSize.y
                    + std::abs(p.obb.axes[2].x) * p.obb.halfSize.z;
        float halfY = std::abs(p.obb.axes[0].y) * p.obb.halfSize.x
                    + std::abs(p.obb.axes[1].y) * p.obb.halfSize.y
                    + std::abs(p.obb.axes[2].y) * p.obb.halfSize.z;
        float halfZ = std::abs(p.obb.axes[0].z) * p.obb.halfSize.x
                    + std::abs(p.obb.axes[1].z) * p.obb.halfSize.y
                    + std::abs(p.obb.axes[2].z) * p.obb.halfSize.z;
        const float bodyRadius = std::clamp(std::max(halfX, halfZ), 0.28f, 0.55f);
        const float prevX = obj->position.x - obj->velocity.x * dt;
        const float prevY = obj->position.y - obj->velocity.y * dt;
        const float prevZ = obj->position.z - obj->velocity.z * dt;
        float bottomY = obj->position.y - halfY;
        float topY = obj->position.y + halfY;

        CaveColumn col = chunkManager->sampleCaveColumn(obj->position.x, obj->position.z);

        // If a body moving inside a cave or entrance stepped into a solid rock cheek, push it back out.
        if (col.valid && !col.hasCave && (topY < col.surfaceY - 0.35f || bottomY < col.surfaceY - 0.85f)) {
            CaveColumn prevCol = chunkManager->sampleCaveColumn(prevX, prevZ);
            if (prevCol.valid && prevCol.hasCave &&
                (prevCol.isOpen || obj->position.y < prevCol.caveCeil + 0.25f) &&
                bottomY < col.surfaceY - 0.85f) {
                obj->position.x = prevX;
                obj->position.z = prevZ;
                obj->velocity.x = 0.0f;
                obj->velocity.z = 0.0f;
                col = prevCol;
            }
        }

        bool inCave = col.valid && col.hasCave &&
            (col.isOpen || (obj->position.y + halfY * 0.35f < col.caveCeil + 0.15f));

        if (!inCave && col.valid && col.hasCave && bottomY < col.caveCeil + 0.15f &&
            (col.surfaceY - bottomY) > 0.25f) {
            CaveColumn prevCol = chunkManager->sampleCaveColumn(prevX, prevZ);
            if (prevCol.valid && prevCol.hasCave &&
                (prevCol.isOpen || (prevY + halfY * 0.35f < prevCol.caveCeil + 0.15f) ||
                 (prevY - halfY) < prevCol.caveCeil - 0.05f)) {
                inCave = true;
            }
        }

        if (!inCave) {
            float terrainY = col.valid ? col.surfaceY : chunkManager->getHeightAt(obj->position.x, obj->position.z);
            if (bottomY >= terrainY) continue;

            float hL = chunkManager->getHeightAt(obj->position.x - kSampleEps, obj->position.z);
            float hR = chunkManager->getHeightAt(obj->position.x + kSampleEps, obj->position.z);
            float hD = chunkManager->getHeightAt(obj->position.x, obj->position.z - kSampleEps);
            float hU = chunkManager->getHeightAt(obj->position.x, obj->position.z + kSampleEps);
            Vector3 normal = Vector3(hL - hR, 2.0f * kSampleEps, hD - hU).normalized();
            if (normal.lengthSquared() < 1e-6f) normal = Vector3(0.0f, 1.0f, 0.0f);

            applyFloorContact(p, obj, terrainY, bottomY, normal);
            continue;
        }

        // Prevent walking sideways into tapering cave walls, solid entrance cheeks, or overhanging arch lips.
        const float bodyHeight = halfY * 2.0f;
        const float minHeadroom = bodyHeight + 0.05f;
        constexpr float kDiag = 0.70710678f;
        static constexpr float kRingOffsets[8][2] = {
            { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f },
            { kDiag, kDiag }, { -kDiag, kDiag }, { kDiag, -kDiag }, { -kDiag, -kDiag }
        };

        const float refBottomY = obj->position.y - halfY;
        const float refTopY = obj->position.y + halfY;
        const float solidStepLimit = col.isOpen ? 1.05f : 0.60f;
        float pushX = 0.0f;
        float pushZ = 0.0f;
        int blockedCount = 0;
        for (int k = 0; k < 8; ++k) {
            const float sx = obj->position.x + kRingOffsets[k][0] * bodyRadius;
            const float sz = obj->position.z + kRingOffsets[k][1] * bodyRadius;
            CaveColumn sc = chunkManager->sampleCaveColumn(sx, sz);
            bool blocked = false;
            if (sc.valid) {
                if (!sc.hasCave) {
                    blocked = (sc.surfaceY - refBottomY) > solidStepLimit;
                }
                else if (!sc.isOpen) {
                    const float clearance = sc.caveCeil - sc.caveFloor;
                    blocked = (clearance < minHeadroom) ||
                              (refBottomY < sc.caveCeil - 0.15f && refTopY > sc.caveCeil + 0.30f &&
                               (sc.caveCeil - col.caveFloor) < minHeadroom);
                }
            }
            if (blocked) {
                pushX -= kRingOffsets[k][0];
                pushZ -= kRingOffsets[k][1];
                ++blockedCount;
            }
        }
        if (blockedCount > 0) {
            float pLen = std::sqrt(pushX * pushX + pushZ * pushZ);
            if (pLen > 1e-4f) {
                float nx = pushX / pLen;
                float nz = pushZ / pLen;
                float vnHoriz = obj->velocity.x * nx + obj->velocity.z * nz;
                float inwardSpeed = std::max(0.0f, -vnHoriz);
                float push = std::clamp(inwardSpeed * dt + 0.008f, 0.008f, 0.18f);
                obj->position.x += nx * push;
                obj->position.z += nz * push;
                if (vnHoriz < 0.0f) {
                    obj->velocity.x -= nx * vnHoriz;
                    obj->velocity.z -= nz * vnHoriz;
                }
                CaveColumn updated = chunkManager->sampleCaveColumn(obj->position.x, obj->position.z);
                if (updated.valid && updated.hasCave) col = updated;
            }
            p.inContact = true;
        }

        if (!col.isOpen && (col.caveCeil - col.caveFloor) < minHeadroom) {
            constexpr float kWallEps = 0.6f;
            auto clearanceAt = [&](float sx, float sz) -> float {
                CaveColumn sc = chunkManager->sampleCaveColumn(sx, sz);
                if (!sc.valid || !sc.hasCave) return -1.0f;
                return sc.isOpen ? 100.0f : (sc.caveCeil - sc.caveFloor);
            };
            float gx = clearanceAt(obj->position.x + kWallEps, obj->position.z)
                     - clearanceAt(obj->position.x - kWallEps, obj->position.z);
            float gz = clearanceAt(obj->position.x, obj->position.z + kWallEps)
                     - clearanceAt(obj->position.x, obj->position.z - kWallEps);
            float gLen = std::sqrt(gx * gx + gz * gz);
            if (gLen > 1e-5f) {
                float nx = gx / gLen;
                float nz = gz / gLen;
                float deficit = minHeadroom - (col.caveCeil - col.caveFloor);
                float push = std::clamp(deficit * 0.65f, 0.03f, 0.45f);
                obj->position.x += nx * push;
                obj->position.z += nz * push;
                float vnHoriz = obj->velocity.x * nx + obj->velocity.z * nz;
                if (vnHoriz < 0.0f) {
                    obj->velocity.x -= nx * vnHoriz;
                    obj->velocity.z -= nz * vnHoriz;
                }
                CaveColumn updated = chunkManager->sampleCaveColumn(obj->position.x, obj->position.z);
                if (updated.valid && updated.hasCave) col = updated;
            }
            if (!col.isOpen && (col.caveCeil - col.caveFloor) < bodyHeight - 0.05f) {
                CaveColumn prevCol = chunkManager->sampleCaveColumn(prevX, prevZ);
                if (prevCol.valid && prevCol.hasCave &&
                    (prevCol.isOpen || (prevCol.caveCeil - prevCol.caveFloor) >= bodyHeight - 0.05f)) {
                    obj->position.x = prevX;
                    obj->position.z = prevZ;
                    obj->velocity.x = 0.0f;
                    obj->velocity.z = 0.0f;
                    col = prevCol;
                }
            }
            p.inContact = true;
        }

        // Cave floor collision.
        bottomY = obj->position.y - halfY;
        if (bottomY < col.caveFloor) {
            auto floorAt = [&](float sx, float sz) -> float {
                CaveColumn sc = chunkManager->sampleCaveColumn(sx, sz);
                if (sc.valid && sc.hasCave) return sc.caveFloor;
                return col.caveFloor;
            };
            float fL = floorAt(obj->position.x - kSampleEps, obj->position.z);
            float fR = floorAt(obj->position.x + kSampleEps, obj->position.z);
            float fD = floorAt(obj->position.x, obj->position.z - kSampleEps);
            float fU = floorAt(obj->position.x, obj->position.z + kSampleEps);
            Vector3 normal = Vector3(fL - fR, 2.0f * kSampleEps, fD - fU).normalized();
            if (normal.lengthSquared() < 1e-6f) normal = Vector3(0.0f, 1.0f, 0.0f);
            applyFloorContact(p, obj, col.caveFloor, bottomY, normal);
        }

        // Cave ceiling collision when under a roof (avoid snapping head down under the open sky at the entrance lip).
        bool hasRoof = !col.isOpen;
        float minCeil = col.caveCeil;
        const float curBottomY = obj->position.y - halfY;
        const float ceilProbe = bodyRadius * 0.55f;
        for (int k = 0; k < 4; ++k) {
            CaveColumn sc = chunkManager->sampleCaveColumn(
                obj->position.x + kRingOffsets[k][0] * ceilProbe,
                obj->position.z + kRingOffsets[k][1] * ceilProbe);
            if (sc.valid && sc.hasCave && !sc.isOpen && sc.caveCeil > curBottomY + 0.25f) {
                if (!col.isOpen || sc.caveCeil < col.surfaceY - 0.35f) {
                    if (!hasRoof || sc.caveCeil < minCeil) {
                        minCeil = sc.caveCeil;
                        hasRoof = true;
                    }
                }
            }
        }
        if (hasRoof) {
            topY = obj->position.y + halfY;
            if (topY > minCeil) {
                float ceilPen = topY - minCeil;
                obj->position.y = std::max(obj->position.y - ceilPen, col.caveFloor + halfY);
                auto ceilAt = [&](float sx, float sz) -> float {
                    CaveColumn sc = chunkManager->sampleCaveColumn(sx, sz);
                    if (sc.valid && sc.hasCave) return sc.caveCeil;
                    return minCeil;
                };
                float cL = ceilAt(obj->position.x - kSampleEps, obj->position.z);
                float cR = ceilAt(obj->position.x + kSampleEps, obj->position.z);
                float cD = ceilAt(obj->position.x, obj->position.z - kSampleEps);
                float cU = ceilAt(obj->position.x, obj->position.z + kSampleEps);
                Vector3 ceilNorm = Vector3(cR - cL, -2.0f * kSampleEps, cU - cD).normalized();
                if (ceilNorm.lengthSquared() < 1e-6f) ceilNorm = Vector3(0.0f, -1.0f, 0.0f);
                float vn = obj->velocity.dot(ceilNorm);
                if (vn < 0.0f) {
                    obj->velocity -= ceilNorm * vn;
                }
                if (obj->velocity.y > 0.0f) {
                    obj->velocity.y = 0.0f;
                }
                p.inContact = true;
            }
        }
    }
}

void Physics::stepOnce(float dt) {
    dt = std::clamp(dt, 1e-5f, 0.05f);

    // Purge any null pointers if present.
    objects.erase(std::remove(objects.begin(), objects.end(), nullptr), objects.end());

    const size_t n = objects.size();
    proxies.clear();
    proxies.reserve(n);

    // 1. Build proxies and integrate awake dynamic bodies.
    for (const auto& objPtr : objects) {
        Object3D* obj = objPtr.get();
        BodyProxy p;
        p.obj = obj;
        p.isChild = hasObject3DParent(obj);
        p.isStatic = obj->isStatic || p.isChild;

        if (!p.isStatic) {
            // Wake automatically if external code injected velocity or angular velocity.
            if (obj->isSleeping &&
                (obj->velocity.lengthSquared() > kSleepLinearThresholdSq * 2.0f ||
                 obj->angularVelocity.lengthSquared() > kSleepAngularThresholdSq * 2.0f)) {
                obj->wakeUp();
            }

            p.isSleeping = obj->isSleeping;
            if (!p.isSleeping) {
                if (obj->useGravity) {
                    obj->velocity += gravity * dt;
                }
                const float linDamp = std::exp(-std::max(obj->linearDamping, 0.0f) * dt);
                const float angDamp = std::exp(-std::max(obj->angularDamping, 0.0f) * dt);
                obj->velocity *= linDamp;
                if (obj->lockRotation) {
                    obj->angularVelocity = Vector3(0.0f, 0.0f, 0.0f);
                }
                else {
                    obj->angularVelocity *= angDamp;
                }

                clampVectorLength(obj->velocity, kMaxLinearSpeed);
                clampVectorLength(obj->angularVelocity, kMaxAngularSpeed);

                obj->position += obj->velocity * dt;
                if (!obj->lockRotation) {
                    obj->rotation += obj->angularVelocity * dt;
                }
            }
        }

        extractOBB(obj, p.obb);
        computeAABB(p.obb, p.aabbMin, p.aabbMax);

        if (!p.isStatic && !p.isSleeping) {
            computeMassProperties(p);
        }
        else {
            p.invMass = 0.0f;
            p.invInertiaLocal = Vector3(0.0f, 0.0f, 0.0f);
        }

        proxies.push_back(p);
    }

    // 2. Broadphase + narrowphase contact generation.
    buildBroadphaseAndContacts();
    lastContactCount = contacts.size();

    // 3. Sequential impulse velocity solver.
    solveVelocities();

    // 4. Split positional correction (avoids injecting bounce energy into resting stacks).
    solvePositions();

    // 5. Terrain heightfield resolution.
    resolveTerrainContacts(dt);

    // 6. Sleep state update & telemetry counts.
    activeBodyCount = 0;
    sleepingBodyCount = 0;
    for (const auto& p : proxies) {
        if (p.isStatic) continue;
        Object3D* obj = p.obj;
        if (obj->lockRotation) {
            obj->angularVelocity = Vector3(0.0f, 0.0f, 0.0f);
        }
        clampVectorLength(obj->velocity, kMaxLinearSpeed);
        clampVectorLength(obj->angularVelocity, kMaxAngularSpeed);

        if (!p.isSleeping) {
            float linSq = obj->velocity.lengthSquared();
            float angSq = obj->angularVelocity.lengthSquared();
            if (p.inContact && linSq < kSleepLinearThresholdSq && angSq < kSleepAngularThresholdSq) {
                obj->sleepTimer += dt;
                if (obj->sleepTimer >= kSleepTimeRequired) {
                    obj->velocity = Vector3(0.0f, 0.0f, 0.0f);
                    obj->angularVelocity = Vector3(0.0f, 0.0f, 0.0f);
                    obj->isSleeping = true;
                }
            }
            else {
                obj->sleepTimer = 0.0f;
            }
        }

        if (obj->isSleeping) {
            ++sleepingBodyCount;
        }
        else {
            ++activeBodyCount;
        }
    }
}

void Physics::update(float deltaTime) {
    if (deltaTime <= 0.0f) return;
    const float clamped = std::clamp(deltaTime, 0.0f, 0.1f);
    const float step = std::max(fixedTimeStep, 1.0f / 240.0f);
    accumulator += clamped;

    int steps = 0;
    const int limit = std::max(maxSubSteps, 1);
    while (accumulator >= step - 1e-6f && steps < limit) {
        stepOnce(step);
        accumulator = std::max(0.0f, accumulator - step);
        ++steps;
    }
    if (steps == limit) {
        accumulator = 0.0f;
    }
}
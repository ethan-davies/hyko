#include "hyko/Navigation3D.h"

#include "hyko/AssetPath.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"

#include <DetourCrowd.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <DetourNavMeshQuery.h>
#include <Recast.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hyko {
namespace {

constexpr char kNavMagic[8] = {'H', 'Y', 'K', 'O', 'N', 'A', 'V', '1'};
constexpr float kPolyPickExt[3] = {2.0f, 4.0f, 2.0f};

struct OffMeshLink {
    glm::vec3 start{0.0f};
    glm::vec3 end{0.0f};
    float radius = 0.3f;
    bool bidirectional = true;
};

std::optional<MeshData> LoadMeshData(const std::string& path, MeshPrimitive primitive) {
    if (path.empty()) {
        return MeshData::Primitive(primitive);
    }
    const std::filesystem::path resolved = AssetPath(path);
    std::optional<MeshData> loaded = MeshData::TryLoad(resolved.empty() ? std::filesystem::path(path) : resolved);
    if (!loaded) {
        loaded = MeshData::TryLoad(path);
    }
    if (!loaded) {
        Warn("Navigation3D: could not load mesh '{}'", path);
        return MeshData::Primitive(primitive);
    }
    return loaded;
}

void AppendTransformedMesh(
    const MeshData& mesh,
    const glm::mat4& world,
    const glm::vec3& offset,
    std::vector<float>& verts,
    std::vector<int>& tris) {
    const std::size_t base = verts.size() / 3;
    for (const MeshVertex& vertex : mesh.vertices) {
        const glm::vec3 local = vertex.position + offset;
        const glm::vec4 worldPos = world * glm::vec4(local, 1.0f);
        verts.push_back(worldPos.x);
        verts.push_back(worldPos.y);
        verts.push_back(worldPos.z);
    }
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const std::uint32_t i0 = mesh.indices[i];
        const std::uint32_t i1 = mesh.indices[i + 1];
        const std::uint32_t i2 = mesh.indices[i + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size() || i2 >= mesh.vertices.size()) {
            continue;
        }
        // Recast treats upward-facing triangles as walkable (winding-based).
        // Hyko plane/cube winds may face either way after transforms, so pick the
        // orientation whose geometric normal has the larger +Y component.
        const glm::vec3 a = glm::vec3(world * glm::vec4(mesh.vertices[i0].position + offset, 1.0f));
        const glm::vec3 b = glm::vec3(world * glm::vec4(mesh.vertices[i1].position + offset, 1.0f));
        const glm::vec3 c = glm::vec3(world * glm::vec4(mesh.vertices[i2].position + offset, 1.0f));
        const glm::vec3 normal = glm::cross(b - a, c - a);
        tris.push_back(static_cast<int>(base + i0));
        if (normal.y >= 0.0f) {
            tris.push_back(static_cast<int>(base + i1));
            tris.push_back(static_cast<int>(base + i2));
        } else {
            tris.push_back(static_cast<int>(base + i2));
            tris.push_back(static_cast<int>(base + i1));
        }
    }
}

bool CollectGeometry(
    const Scene& scene,
    std::vector<float>& verts,
    std::vector<int>& tris,
    std::vector<OffMeshLink>& links) {
    verts.clear();
    tris.clear();
    links.clear();

    for (const Entity& entity : scene.Entities()) {
        if (!scene.IsActiveInHierarchy(entity.id) || !entity.transform) {
            continue;
        }
        if (entity.offMeshLink3D) {
            const OffMeshLink3DComponent& link = *entity.offMeshLink3D;
            const Scene::WorldTransform pose = scene.GetWorldTransform(entity.id);
            OffMeshLink out;
            out.start = pose.position + pose.rotation * (link.startOffset * pose.scale);
            if (link.endEntity != kNullEntity) {
                const Entity* endEntity = scene.Find(link.endEntity);
                if (endEntity != nullptr && endEntity->transform) {
                    const Scene::WorldTransform endPose = scene.GetWorldTransform(link.endEntity);
                    out.end = endPose.position;
                } else {
                    out.end = pose.position + pose.rotation * (link.endOffset * pose.scale);
                }
            } else {
                out.end = pose.position + pose.rotation * (link.endOffset * pose.scale);
            }
            out.radius = std::max(link.radius, 0.05f);
            out.bidirectional = link.bidirectional;
            links.push_back(out);
        }

        const bool hasMeshCollider = entity.meshCollider3D.has_value();
        const bool hasStaticMesh = entity.mesh.has_value() &&
            (!entity.rigidbody3D || entity.rigidbody3D->type == BodyType::Static);
        if (!hasMeshCollider && !hasStaticMesh) {
            continue;
        }

        MeshPrimitive primitive = MeshPrimitive::Cube;
        std::string path;
        glm::vec3 offset{0.0f};
        if (hasMeshCollider) {
            primitive = entity.meshCollider3D->primitive;
            path = entity.meshCollider3D->meshPath;
            offset = entity.meshCollider3D->offset;
        } else {
            primitive = entity.mesh->primitive;
            path = entity.mesh->meshPath;
        }
        const std::optional<MeshData> mesh = LoadMeshData(path, primitive);
        if (!mesh || mesh->indices.size() < 3) {
            continue;
        }
        const Scene::WorldTransform pose = scene.GetWorldTransform(entity.id);
        const glm::mat4 world = pose.matrix;
        AppendTransformedMesh(*mesh, world, offset, verts, tris);
    }

    return !verts.empty() && !tris.empty();
}

}  // namespace

struct Navigation3D::Impl {
    dtNavMesh* navMesh = nullptr;
    dtNavMeshQuery* query = nullptr;
    dtCrowd* crowd = nullptr;
    std::vector<std::uint8_t> navData;
    std::unordered_map<EntityId, int> agentIndex;
    float agentRadius = 0.3f;
    float agentHeight = 1.8f;

    void ResetCrowd() {
        if (crowd != nullptr) {
            dtFreeCrowd(crowd);
            crowd = nullptr;
        }
        agentIndex.clear();
        if (navMesh == nullptr) {
            return;
        }
        crowd = dtAllocCrowd();
        if (crowd == nullptr) {
            return;
        }
        crowd->init(128, agentRadius, navMesh);
    }

    void ClearMesh() {
        if (crowd != nullptr) {
            dtFreeCrowd(crowd);
            crowd = nullptr;
        }
        if (query != nullptr) {
            dtFreeNavMeshQuery(query);
            query = nullptr;
        }
        if (navMesh != nullptr) {
            dtFreeNavMesh(navMesh);
            navMesh = nullptr;
        }
        agentIndex.clear();
    }

    void Clear() {
        ClearMesh();
        navData.clear();
    }

    bool InitFromBytes(const std::uint8_t* bytes, int size) {
        if (bytes == nullptr || size <= 0) {
            return false;
        }
        std::vector<std::uint8_t> kept(bytes, bytes + size);
        unsigned char* copy = static_cast<unsigned char*>(dtAlloc(size, DT_ALLOC_PERM));
        if (copy == nullptr) {
            return false;
        }
        std::memcpy(copy, bytes, static_cast<std::size_t>(size));

        ClearMesh();
        navMesh = dtAllocNavMesh();
        if (navMesh == nullptr) {
            dtFree(copy);
            return false;
        }
        if (dtStatusFailed(navMesh->init(copy, size, DT_TILE_FREE_DATA))) {
            dtFree(copy);
            ClearMesh();
            return false;
        }
        navData = std::move(kept);
        query = dtAllocNavMeshQuery();
        if (query == nullptr || dtStatusFailed(query->init(navMesh, 2048))) {
            Clear();
            return false;
        }
        ResetCrowd();
        return crowd != nullptr;
    }
};

Navigation3D::Navigation3D()
    : m_Impl(std::make_unique<Impl>()) {}

Navigation3D::~Navigation3D() {
    if (m_Impl) {
        m_Impl->Clear();
    }
}

void Navigation3D::Clear() {
    m_Impl->Clear();
}

bool Navigation3D::HasMesh() const {
    return m_Impl->navMesh != nullptr;
}

bool Navigation3D::Bake(const Scene& scene, const NavMeshBakeSettings& settings) {
    std::vector<float> verts;
    std::vector<int> tris;
    std::vector<OffMeshLink> links;
    if (!CollectGeometry(scene, verts, tris, links)) {
        Warn("Navigation3D: no geometry to bake");
        return false;
    }

    const float cellSize = std::max(settings.cellSize, 0.05f);
    const float cellHeight = std::max(settings.cellHeight, 0.05f);
    const float agentHeight = std::max(settings.agentHeight, 0.1f);
    const float agentRadius = std::max(settings.agentRadius, 0.05f);
    const float agentMaxClimb = std::max(settings.stepHeight, 0.01f);
    const float agentMaxSlope = std::clamp(settings.maxSlopeDegrees, 1.0f, 90.0f);

    rcConfig cfg{};
    std::memset(&cfg, 0, sizeof(cfg));
    cfg.cs = cellSize;
    cfg.ch = cellHeight;
    cfg.walkableSlopeAngle = agentMaxSlope;
    cfg.walkableHeight = static_cast<int>(std::ceil(agentHeight / cellHeight));
    cfg.walkableClimb = static_cast<int>(std::floor(agentMaxClimb / cellHeight));
    cfg.walkableRadius = static_cast<int>(std::ceil(agentRadius / cellSize));
    cfg.maxEdgeLen = static_cast<int>(12.0f / cellSize);
    cfg.maxSimplificationError = 1.3f;
    cfg.minRegionArea = static_cast<int>(rcSqr(8));
    cfg.mergeRegionArea = static_cast<int>(rcSqr(20));
    cfg.maxVertsPerPoly = 6;
    cfg.detailSampleDist = cellSize * 6.0f;
    cfg.detailSampleMaxError = cellHeight;

    rcCalcBounds(verts.data(), static_cast<int>(verts.size() / 3), cfg.bmin, cfg.bmax);
    rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);

    rcContext ctx(false);
    rcHeightfield* solid = rcAllocHeightfield();
    if (solid == nullptr ||
        !rcCreateHeightfield(
            &ctx,
            *solid,
            cfg.width,
            cfg.height,
            cfg.bmin,
            cfg.bmax,
            cfg.cs,
            cfg.ch)) {
        rcFreeHeightField(solid);
        Warn("Navigation3D: failed to create heightfield");
        return false;
    }

    std::vector<unsigned char> triAreas(tris.size() / 3, 0);
    rcMarkWalkableTriangles(
        &ctx,
        cfg.walkableSlopeAngle,
        verts.data(),
        static_cast<int>(verts.size() / 3),
        tris.data(),
        static_cast<int>(tris.size() / 3),
        triAreas.data());
    if (!rcRasterizeTriangles(
            &ctx,
            verts.data(),
            static_cast<int>(verts.size() / 3),
            tris.data(),
            triAreas.data(),
            static_cast<int>(tris.size() / 3),
            *solid,
            cfg.walkableClimb)) {
        rcFreeHeightField(solid);
        Warn("Navigation3D: rasterize failed");
        return false;
    }

    rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *solid);
    rcFilterLedgeSpans(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid);
    rcFilterWalkableLowHeightSpans(&ctx, cfg.walkableHeight, *solid);

    rcCompactHeightfield* chf = rcAllocCompactHeightfield();
    if (chf == nullptr || !rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *solid, *chf)) {
        rcFreeCompactHeightfield(chf);
        rcFreeHeightField(solid);
        Warn("Navigation3D: compact heightfield failed");
        return false;
    }
    rcFreeHeightField(solid);
    solid = nullptr;

    if (!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf)) {
        rcFreeCompactHeightfield(chf);
        Warn("Navigation3D: erode failed");
        return false;
    }
    if (!rcBuildDistanceField(&ctx, *chf) || !rcBuildRegions(&ctx, *chf, 0, cfg.minRegionArea, cfg.mergeRegionArea)) {
        rcFreeCompactHeightfield(chf);
        Warn("Navigation3D: regions failed");
        return false;
    }

    rcContourSet* cset = rcAllocContourSet();
    if (cset == nullptr ||
        !rcBuildContours(&ctx, *chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *cset)) {
        rcFreeContourSet(cset);
        rcFreeCompactHeightfield(chf);
        Warn("Navigation3D: contours failed");
        return false;
    }

    rcPolyMesh* pmesh = rcAllocPolyMesh();
    if (pmesh == nullptr || !rcBuildPolyMesh(&ctx, *cset, cfg.maxVertsPerPoly, *pmesh)) {
        rcFreePolyMesh(pmesh);
        rcFreeContourSet(cset);
        rcFreeCompactHeightfield(chf);
        Warn("Navigation3D: polymesh failed");
        return false;
    }

    rcPolyMeshDetail* dmesh = rcAllocPolyMeshDetail();
    if (dmesh == nullptr ||
        !rcBuildPolyMeshDetail(&ctx, *pmesh, *chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *dmesh)) {
        rcFreePolyMeshDetail(dmesh);
        rcFreePolyMesh(pmesh);
        rcFreeContourSet(cset);
        rcFreeCompactHeightfield(chf);
        Warn("Navigation3D: detail mesh failed");
        return false;
    }
    rcFreeCompactHeightfield(chf);
    rcFreeContourSet(cset);

    for (int i = 0; i < pmesh->npolys; ++i) {
        if (pmesh->areas[i] == RC_WALKABLE_AREA) {
            pmesh->areas[i] = 0;
        }
        pmesh->flags[i] = 1;
    }

    dtNavMeshCreateParams params{};
    std::memset(&params, 0, sizeof(params));
    params.verts = pmesh->verts;
    params.vertCount = pmesh->nverts;
    params.polys = pmesh->polys;
    params.polyAreas = pmesh->areas;
    params.polyFlags = pmesh->flags;
    params.polyCount = pmesh->npolys;
    params.nvp = pmesh->nvp;
    params.detailMeshes = dmesh->meshes;
    params.detailVerts = dmesh->verts;
    params.detailVertsCount = dmesh->nverts;
    params.detailTris = dmesh->tris;
    params.detailTriCount = dmesh->ntris;

    std::vector<float> offVerts;
    std::vector<float> offRads;
    std::vector<unsigned char> offDirs;
    std::vector<unsigned char> offAreas;
    std::vector<unsigned short> offFlags;
    std::vector<unsigned int> offUserIds;
    if (!links.empty()) {
        offVerts.resize(links.size() * 6);
        offRads.resize(links.size());
        offDirs.resize(links.size());
        offAreas.resize(links.size());
        offFlags.resize(links.size());
        offUserIds.resize(links.size());
        for (std::size_t i = 0; i < links.size(); ++i) {
            offVerts[i * 6 + 0] = links[i].start.x;
            offVerts[i * 6 + 1] = links[i].start.y;
            offVerts[i * 6 + 2] = links[i].start.z;
            offVerts[i * 6 + 3] = links[i].end.x;
            offVerts[i * 6 + 4] = links[i].end.y;
            offVerts[i * 6 + 5] = links[i].end.z;
            offRads[i] = links[i].radius;
            offDirs[i] = links[i].bidirectional ? DT_OFFMESH_CON_BIDIR : 0;
            offAreas[i] = 0;
            offFlags[i] = 1;
            offUserIds[i] = static_cast<unsigned int>(i + 1);
        }
        params.offMeshConVerts = offVerts.data();
        params.offMeshConRad = offRads.data();
        params.offMeshConDir = offDirs.data();
        params.offMeshConAreas = offAreas.data();
        params.offMeshConFlags = offFlags.data();
        params.offMeshConUserID = offUserIds.data();
        params.offMeshConCount = static_cast<int>(links.size());
    }

    params.walkableHeight = agentHeight;
    params.walkableRadius = agentRadius;
    params.walkableClimb = agentMaxClimb;
    rcVcopy(params.bmin, pmesh->bmin);
    rcVcopy(params.bmax, pmesh->bmax);
    params.cs = cfg.cs;
    params.ch = cfg.ch;
    params.buildBvTree = true;

    if (pmesh->nverts <= 0 || pmesh->npolys <= 0) {
        Warn("Navigation3D: bake produced no walkable polygons");
        rcFreePolyMeshDetail(dmesh);
        rcFreePolyMesh(pmesh);
        return false;
    }

    const int polyCount = pmesh->npolys;
    const int vertCount = pmesh->nverts;
    unsigned char* navData = nullptr;
    int navDataSize = 0;
    if (!dtCreateNavMeshData(&params, &navData, &navDataSize) || navData == nullptr || navDataSize <= 0) {
        Warn("Navigation3D: could not create Detour data (verts={}, polys={})", vertCount, polyCount);
        rcFreePolyMeshDetail(dmesh);
        rcFreePolyMesh(pmesh);
        return false;
    }
    rcFreePolyMeshDetail(dmesh);
    rcFreePolyMesh(pmesh);

    m_Impl->agentRadius = agentRadius;
    m_Impl->agentHeight = agentHeight;
    const bool ok = m_Impl->InitFromBytes(navData, navDataSize);
    dtFree(navData);
    if (!ok) {
        Warn("Navigation3D: navmesh init failed");
    }
    return ok;
}

bool Navigation3D::Save(const std::filesystem::path& path) const {
    if (m_Impl->navData.empty()) {
        return false;
    }
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(kNavMagic, 8);
    const std::uint32_t size = static_cast<std::uint32_t>(m_Impl->navData.size());
    out.write(reinterpret_cast<const char*>(&size), sizeof(size));
    out.write(reinterpret_cast<const char*>(&m_Impl->agentRadius), sizeof(float));
    out.write(reinterpret_cast<const char*>(&m_Impl->agentHeight), sizeof(float));
    out.write(reinterpret_cast<const char*>(m_Impl->navData.data()), static_cast<std::streamsize>(m_Impl->navData.size()));
    return static_cast<bool>(out);
}

bool Navigation3D::Load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }
    char magic[8]{};
    in.read(magic, 8);
    if (std::memcmp(magic, kNavMagic, 8) != 0) {
        return false;
    }
    std::uint32_t size = 0;
    in.read(reinterpret_cast<char*>(&size), sizeof(size));
    float radius = 0.3f;
    float height = 1.8f;
    in.read(reinterpret_cast<char*>(&radius), sizeof(float));
    in.read(reinterpret_cast<char*>(&height), sizeof(float));
    if (!in || size == 0 || size > 64u * 1024u * 1024u) {
        return false;
    }
    std::vector<std::uint8_t> data(size);
    in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
    if (!in) {
        return false;
    }

    m_Impl->agentRadius = radius;
    m_Impl->agentHeight = height;
    return m_Impl->InitFromBytes(data.data(), static_cast<int>(size));
}

std::vector<glm::vec3> Navigation3D::FindPath(const glm::vec3& start, const glm::vec3& goal) const {
    std::vector<glm::vec3> path;
    if (m_Impl->query == nullptr || m_Impl->navMesh == nullptr) {
        return path;
    }

    const float startPos[3] = {start.x, start.y, start.z};
    const float goalPos[3] = {goal.x, goal.y, goal.z};
    dtQueryFilter filter;
    filter.setIncludeFlags(0xffff);
    filter.setExcludeFlags(0);

    dtPolyRef startRef = 0;
    dtPolyRef goalRef = 0;
    float nearestStart[3]{};
    float nearestGoal[3]{};
    if (dtStatusFailed(m_Impl->query->findNearestPoly(startPos, kPolyPickExt, &filter, &startRef, nearestStart)) ||
        startRef == 0) {
        return path;
    }
    if (dtStatusFailed(m_Impl->query->findNearestPoly(goalPos, kPolyPickExt, &filter, &goalRef, nearestGoal)) ||
        goalRef == 0) {
        return path;
    }

    static constexpr int kMaxPolys = 256;
    dtPolyRef polys[kMaxPolys];
    int polyCount = 0;
    if (dtStatusFailed(m_Impl->query->findPath(startRef, goalRef, nearestStart, nearestGoal, &filter, polys, &polyCount, kMaxPolys)) ||
        polyCount == 0) {
        return path;
    }

    float straight[kMaxPolys * 3];
    unsigned char straightFlags[kMaxPolys];
    dtPolyRef straightPolys[kMaxPolys];
    int straightCount = 0;
    if (dtStatusFailed(m_Impl->query->findStraightPath(
            nearestStart,
            nearestGoal,
            polys,
            polyCount,
            straight,
            straightFlags,
            straightPolys,
            &straightCount,
            kMaxPolys,
            0)) ||
        straightCount <= 0) {
        return path;
    }

    path.reserve(static_cast<std::size_t>(straightCount));
    for (int i = 0; i < straightCount; ++i) {
        path.emplace_back(straight[i * 3], straight[i * 3 + 1], straight[i * 3 + 2]);
    }
    return path;
}

bool Navigation3D::ClosestPoint(const glm::vec3& point, glm::vec3& out) const {
    if (m_Impl->query == nullptr) {
        return false;
    }
    const float pos[3] = {point.x, point.y, point.z};
    dtQueryFilter filter;
    filter.setIncludeFlags(0xffff);
    dtPolyRef ref = 0;
    float nearest[3]{};
    if (dtStatusFailed(m_Impl->query->findNearestPoly(pos, kPolyPickExt, &filter, &ref, nearest)) || ref == 0) {
        return false;
    }
    out = glm::vec3(nearest[0], nearest[1], nearest[2]);
    return true;
}

void Navigation3D::SyncAgents(Scene& scene) {
    if (m_Impl->crowd == nullptr) {
        return;
    }

    std::unordered_map<EntityId, int> next;
    for (const Entity& entity : scene.Entities()) {
        if (!entity.navAgent3D || !entity.transform || !scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const NavAgent3DComponent& agent = *entity.navAgent3D;
        const auto existing = m_Impl->agentIndex.find(entity.id);
        int index = existing != m_Impl->agentIndex.end() ? existing->second : -1;
        if (index < 0 || m_Impl->crowd->getAgent(index) == nullptr || !m_Impl->crowd->getAgent(index)->active) {
            dtCrowdAgentParams params{};
            params.radius = std::max(agent.radius, 0.05f);
            params.height = std::max(agent.height, 0.1f);
            params.maxAcceleration = std::max(agent.acceleration, 0.1f);
            params.maxSpeed = std::max(agent.speed, 0.0f);
            params.collisionQueryRange = params.radius * 12.0f;
            params.pathOptimizationRange = params.radius * 30.0f;
            params.separationWeight = agent.crowdAvoidance ? 2.0f : 0.0f;
            params.updateFlags = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;
            if (agent.crowdAvoidance) {
                params.updateFlags = static_cast<unsigned char>(
                    params.updateFlags | DT_CROWD_OBSTACLE_AVOIDANCE | DT_CROWD_SEPARATION);
            }
            params.obstacleAvoidanceType = 3;
            const float pos[3] = {
                entity.transform->position.x,
                entity.transform->position.y,
                entity.transform->position.z};
            index = m_Impl->crowd->addAgent(pos, &params);
        } else {
            dtCrowdAgentParams params = m_Impl->crowd->getAgent(index)->params;
            params.radius = std::max(agent.radius, 0.05f);
            params.height = std::max(agent.height, 0.1f);
            params.maxAcceleration = std::max(agent.acceleration, 0.1f);
            params.maxSpeed = std::max(agent.speed, 0.0f);
            params.separationWeight = agent.crowdAvoidance ? 2.0f : 0.0f;
            m_Impl->crowd->updateAgentParameters(index, &params);
        }
        if (index >= 0) {
            next[entity.id] = index;
            Entity* mutableEntity = scene.Find(entity.id);
            if (mutableEntity != nullptr && mutableEntity->navAgent3D) {
                mutableEntity->navAgent3D->crowdIndex = index;
            }
        }
    }

    for (const auto& [id, index] : m_Impl->agentIndex) {
        if (!next.contains(id) && index >= 0) {
            m_Impl->crowd->removeAgent(index);
        }
    }
    m_Impl->agentIndex = std::move(next);
}

void Navigation3D::RequestMove(EntityId id, const glm::vec3& destination) {
    if (m_Impl->crowd == nullptr || m_Impl->query == nullptr) {
        return;
    }
    const auto it = m_Impl->agentIndex.find(id);
    if (it == m_Impl->agentIndex.end()) {
        return;
    }
    const float goal[3] = {destination.x, destination.y, destination.z};
    dtQueryFilter filter;
    filter.setIncludeFlags(0xffff);
    dtPolyRef targetRef = 0;
    float nearest[3]{};
    if (dtStatusFailed(m_Impl->query->findNearestPoly(goal, kPolyPickExt, &filter, &targetRef, nearest)) ||
        targetRef == 0) {
        return;
    }
    m_Impl->crowd->requestMoveTarget(it->second, targetRef, nearest);
}

void Navigation3D::ClearMove(EntityId id) {
    if (m_Impl->crowd == nullptr) {
        return;
    }
    const auto it = m_Impl->agentIndex.find(id);
    if (it == m_Impl->agentIndex.end()) {
        return;
    }
    m_Impl->crowd->resetMoveTarget(it->second);
}

void Navigation3D::Update(Scene& scene, float dt) {
    if (!(dt > 0.0f) || !std::isfinite(dt) || m_Impl->crowd == nullptr) {
        return;
    }
    SyncAgents(scene);

    for (const Entity& entity : scene.Entities()) {
        if (!entity.navAgent3D || !entity.navAgent3D->hasDestination) {
            continue;
        }
        RequestMove(entity.id, entity.navAgent3D->destination);
    }

    m_Impl->crowd->update(dt, nullptr);

    for (auto& [id, index] : m_Impl->agentIndex) {
        Entity* entity = scene.Find(id);
        if (entity == nullptr || !entity->transform || !entity->navAgent3D) {
            continue;
        }
        const dtCrowdAgent* agent = m_Impl->crowd->getAgent(index);
        if (agent == nullptr || !agent->active) {
            continue;
        }
        entity->transform->position = glm::vec3(agent->npos[0], agent->npos[1], agent->npos[2]);
        ClearPoseSmoothing(*entity->transform);

        const glm::vec3 vel(agent->vel[0], agent->vel[1], agent->vel[2]);
        if (glm::length(glm::vec2(vel.x, vel.z)) > 0.05f) {
            const float yaw = std::atan2(vel.x, vel.z);
            entity->transform->rotation = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        }

        if (entity->navAgent3D->hasDestination) {
            const float stop = std::max(entity->navAgent3D->stoppingDistance, 0.05f);
            if (glm::distance(entity->transform->position, entity->navAgent3D->destination) <= stop) {
                entity->navAgent3D->hasDestination = false;
                ClearMove(id);
            }
        }
    }
}

void Navigation3D::DrawDebug(DebugDraw& debug, const glm::vec4& color) const {
    if (m_Impl->navMesh == nullptr) {
        return;
    }
    const dtNavMesh* mesh = m_Impl->navMesh;
    for (int i = 0; i < mesh->getMaxTiles(); ++i) {
        const dtMeshTile* tile = mesh->getTile(i);
        if (tile == nullptr || tile->header == nullptr) {
            continue;
        }
        for (int j = 0; j < tile->header->polyCount; ++j) {
            const dtPoly* poly = &tile->polys[j];
            if (poly->getType() == DT_POLYTYPE_OFFMESH_CONNECTION) {
                continue;
            }
            const dtPolyDetail* detail = &tile->detailMeshes[j];
            for (unsigned int k = 0; k < detail->triCount; ++k) {
                const unsigned char* t = &tile->detailTris[(detail->triBase + k) * 4];
                glm::vec3 verts[3];
                for (int m = 0; m < 3; ++m) {
                    if (t[m] < poly->vertCount) {
                        const float* v = &tile->verts[poly->verts[t[m]] * 3];
                        verts[m] = glm::vec3(v[0], v[1], v[2]);
                    } else {
                        const float* v = &tile->detailVerts[(detail->vertBase + t[m] - poly->vertCount) * 3];
                        verts[m] = glm::vec3(v[0], v[1], v[2]);
                    }
                }
                debug.Line(verts[0], verts[1], color, 0.0f);
                debug.Line(verts[1], verts[2], color, 0.0f);
                debug.Line(verts[2], verts[0], color, 0.0f);
            }
        }
    }
}

bool BakeNavMeshToSidecar(Scene& scene, const std::filesystem::path& scenePath, Navigation3D& navigation) {
    NavMeshBakeSettings settings = scene.NavMeshBake();
    if (!navigation.Bake(scene, settings)) {
        return false;
    }
    std::filesystem::path outPath = scenePath;
    outPath.replace_extension(".navmesh");
    if (!navigation.Save(outPath)) {
        return false;
    }
    settings.assetPath = outPath.filename().generic_string();
    scene.SetNavMeshBake(settings);
    return true;
}

bool LoadNavMeshForScene(
    const Scene& scene,
    const std::filesystem::path& scenePath,
    Navigation3D& navigation) {
    const NavMeshBakeSettings& settings = scene.NavMeshBake();
    std::filesystem::path path;
    if (!settings.assetPath.empty()) {
        path = scenePath.parent_path() / settings.assetPath;
        if (!std::filesystem::is_regular_file(path)) {
            path = AssetPath(settings.assetPath);
        }
    }
    if (path.empty() || !std::filesystem::is_regular_file(path)) {
        path = scenePath;
        path.replace_extension(".navmesh");
    }
    if (!std::filesystem::is_regular_file(path)) {
        return false;
    }
    return navigation.Load(path);
}

}  // namespace hyko

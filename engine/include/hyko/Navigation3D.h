#pragma once

#include "hyko/Components.h"
#include "hyko/DebugDraw.h"
#include "hyko/EntityId.h"
#include "hyko/Scene.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace hyko {

// Recast/Detour navmesh: bake from static geometry, query paths, drive crowd agents.
class Navigation3D {
public:
    Navigation3D();
    ~Navigation3D();

    Navigation3D(const Navigation3D&) = delete;
    Navigation3D& operator=(const Navigation3D&) = delete;

    void Clear();
    bool HasMesh() const;

    // Builds a navmesh from MeshCollider3D / static MeshComponent geometry and off-mesh links.
    bool Bake(const Scene& scene, const NavMeshBakeSettings& settings);
    bool Save(const std::filesystem::path& path) const;
    bool Load(const std::filesystem::path& path);

    std::vector<glm::vec3> FindPath(const glm::vec3& start, const glm::vec3& goal) const;
    bool ClosestPoint(const glm::vec3& point, glm::vec3& out) const;

    // Crowd agent control. Indices are stored on NavAgent3DComponent::crowdIndex.
    void SyncAgents(Scene& scene);
    void RequestMove(EntityId id, const glm::vec3& destination);
    void ClearMove(EntityId id);
    void Update(Scene& scene, float dt);

    // Appends Detour poly edges for editor overlays.
    void DrawDebug(DebugDraw& debug, const glm::vec4& color) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

// Convenience: bake, write sidecar next to `scenePath`, and update settings.assetPath.
bool BakeNavMeshToSidecar(
    Scene& scene,
    const std::filesystem::path& scenePath,
    Navigation3D& navigation);

// Loads bake.assetPath relative to the scene file, or `<scene>.navmesh` as a fallback.
bool LoadNavMeshForScene(
    const Scene& scene,
    const std::filesystem::path& scenePath,
    Navigation3D& navigation);

}  // namespace hyko

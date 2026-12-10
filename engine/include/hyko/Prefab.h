#pragma once

#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec2.hpp>

#include <filesystem>
#include <string_view>
#include <unordered_map>

namespace hyko {

// Writes the entity and its descendants. Ids in the file stay stable across saves.
// Nested prefab roots are stored as references. After a successful save the source
// hierarchy is linked to the asset and other instances in the scene are updated.
// False when the entity is missing or the file cannot be written.
bool SavePrefab(
    Scene& scene,
    EntityId root,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    std::string_view assetId = {});

// Copies the prefab into the scene and links the new hierarchy to the asset.
// The root's position becomes `position`. Child offsets stay local to their parents.
// `assetId` is the project-relative id stored on the instance. Empty uses `path`.
// Returns the new root, or kNullEntity.
EntityId InstantiatePrefab(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec2& position,
    std::string_view assetId = {});

// Rewrites each instance's overrides by diffing it against its prefab file.
void CapturePrefabOverrides(Scene& scene, const SceneAssetLookup& assets);

// Reloads every linked instance from its prefab, reapplies overrides, and keeps
// entities the user added on the instance.
void SyncPrefabInstances(Scene& scene, const SceneAssetLookup& assets);

// Writes this instance back to its prefab, then updates every instance of that asset.
bool ApplyPrefab(Scene& scene, EntityId entity, const SceneAssetLookup& assets);
// Drops this instance's overrides, added entities, and removed-entity records.
bool RevertPrefab(Scene& scene, EntityId entity, const SceneAssetLookup& assets);
// Bakes one override into the prefab file. `instanceRoot` is the instance that owns it.
bool ApplyPrefabOverride(
    Scene& scene,
    EntityId instanceRoot,
    EntityId localId,
    std::string_view path,
    const SceneAssetLookup& assets);
// Drops one override and reloads that field from the prefab.
bool RevertPrefabOverride(
    Scene& scene,
    EntityId instanceRoot,
    EntityId localId,
    std::string_view path,
    const SceneAssetLookup& assets);

// Nearest prefab instance root, walking from `entity` through its parents.
EntityId PrefabRoot(const Scene& scene, EntityId entity);
// The prefab instance that contains `entity`'s nearest prefab, or kNullEntity.
EntityId OuterPrefabRoot(const Scene& scene, EntityId entity);

// Rewrites script and joint entity ids through `remap`.
// Unmapped non-zero ids become kNullEntity when `zeroUnmapped` is set.
void RemapEntityReferences(
    Entity& entity,
    const std::unordered_map<EntityId, EntityId>& remap,
    bool zeroUnmapped);

}  // namespace hyko

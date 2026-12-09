#pragma once

#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec2.hpp>

#include <filesystem>

namespace hyko {

// Writes the entity and its descendants. Ids in the file are local to the prefab.
// False when the entity is missing or the file cannot be written.
bool SavePrefab(
    const Scene& scene,
    EntityId root,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets);

// Copies the prefab into the scene. The root's position becomes `position`.
// Child offsets stay local to their parents. Returns the new root, or kNullEntity.
EntityId InstantiatePrefab(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec2& position);

}  // namespace hyko

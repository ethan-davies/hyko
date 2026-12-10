#pragma once

#include "hyko/Prefab.h"

#include <nlohmann/json.hpp>

#include <string>
#include <unordered_set>
#include <vector>

namespace hyko {

struct LoadedPrefab {
    int version = 1;
    EntityId root = kNullEntity;
    EntityId nextLocalId = 1;
    std::vector<Entity> entities;
};

std::filesystem::path ResolvePrefabPath(const std::string& asset, const SceneAssetLookup& assets);
std::string CanonicalPrefabKey(const std::filesystem::path& path);
bool LoadPrefabFile(const std::filesystem::path& path, const SceneAssetLookup& assets, LoadedPrefab& out);
bool IsNestedPrefabRecord(const LoadedPrefab& file, const Entity& entity);

bool StampEntity(
    Entity& destination,
    const Entity& templateEntity,
    const std::vector<PrefabOverride>& overrides,
    const std::unordered_map<EntityId, EntityId>& localToScene,
    const SceneAssetLookup& assets);

void DiffPrefabEntity(
    const Entity& templateEntity,
    const Entity& instanceEntity,
    const std::unordered_map<EntityId, EntityId>& sceneToLocal,
    EntityId localId,
    std::vector<PrefabOverride>& out);

nlohmann::json NestedStateJson(const PrefabLink& link);
bool ParseNestedState(const std::string& text, PrefabLink& out);
bool OverrideValueIsExternal(const PrefabOverride& over);
bool PatchPrefabFile(const std::filesystem::path& path, EntityId localId, const PrefabOverride& over);

bool PrefabJsonEqual(const nlohmann::json& left, const nlohmann::json& right);

void CapturePrefabRoot(Scene& scene, EntityId root, const SceneAssetLookup& assets);

bool SyncPrefabRoot(
    Scene& scene,
    EntityId root,
    const SceneAssetLookup& assets,
    std::vector<std::string>& visiting,
    std::unordered_set<EntityId>* done);

void CapturePrefabOverridesExcept(Scene& scene, EntityId skip, const SceneAssetLookup& assets);

}  // namespace hyko

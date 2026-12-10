#include "hyko/Prefab.h"

#include "scene/PrefabInternal.h"

#include "hyko/Log.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
namespace {

struct DirectMembers {
    std::unordered_map<EntityId, EntityId> localToScene;
    std::vector<EntityId> added;
    std::vector<EntityId> addedNested;
};

void CollectDirect(const Scene& scene, EntityId root, DirectMembers& out) {
    const Entity* rootEntity = scene.Find(root);
    if (rootEntity == nullptr) {
        return;
    }
    if (rootEntity->prefab.localId != kNullEntity) {
        out.localToScene.emplace(rootEntity->prefab.localId, root);
    }
    std::unordered_set<EntityId> seen;
    const auto walk = [&](auto&& self, EntityId id) -> void {
        if (!seen.insert(id).second) {
            return;
        }
        for (EntityId child : scene.Children(id)) {
            const Entity* entity = scene.Find(child);
            if (entity == nullptr) {
                continue;
            }
            if (!entity->prefab.asset.empty()) {
                if (entity->prefab.outerLocalId != kNullEntity) {
                    out.localToScene.emplace(entity->prefab.outerLocalId, child);
                } else {
                    out.addedNested.push_back(child);
                }
                continue;
            }
            if (entity->prefab.localId != kNullEntity) {
                out.localToScene.emplace(entity->prefab.localId, child);
                self(self, child);
                continue;
            }
            out.added.push_back(child);
        }
    };
    walk(walk, root);
}

int PrefabDepth(const Scene& scene, EntityId entity) {
    int depth = 0;
    int guard = 0;
    while (entity != kNullEntity && guard < 64) {
        const Entity* found = scene.Find(entity);
        if (found == nullptr) {
            break;
        }
        if (!found->prefab.asset.empty()) {
            ++depth;
        }
        entity = found->parent;
        ++guard;
    }
    return depth;
}

std::vector<EntityId> PrefabRoots(const Scene& scene) {
    std::vector<EntityId> roots;
    for (const Entity& entity : scene.Entities()) {
        if (!entity.prefab.asset.empty()) {
            roots.push_back(entity.id);
        }
    }
    return roots;
}

void SortOverrides(std::vector<PrefabOverride>& overrides) {
    std::sort(overrides.begin(), overrides.end(), [](const PrefabOverride& left, const PrefabOverride& right) {
        if (left.localId != right.localId) {
            return left.localId < right.localId;
        }
        if (left.path != right.path) {
            return left.path < right.path;
        }
        return left.removed < right.removed;
    });
    overrides.erase(
        std::unique(
            overrides.begin(),
            overrides.end(),
            [](const PrefabOverride& left, const PrefabOverride& right) {
                return left.localId == right.localId && left.path == right.path;
            }),
        overrides.end());
}

void SortRemoved(std::vector<EntityId>& removed) {
    std::sort(removed.begin(), removed.end());
    removed.erase(std::unique(removed.begin(), removed.end()), removed.end());
}

const PrefabOverride* FindOverride(const std::vector<PrefabOverride>& overrides, EntityId localId, std::string_view path) {
    for (const PrefabOverride& over : overrides) {
        if (over.localId == localId && over.path == path) {
            return &over;
        }
    }
    return nullptr;
}

void CaptureOne(Scene& scene, EntityId rootId, const SceneAssetLookup& assets) {
    const Entity* root = scene.Find(rootId);
    if (root == nullptr || root->prefab.asset.empty()) {
        return;
    }
    const std::filesystem::path path = ResolvePrefabPath(root->prefab.asset, assets);
    std::error_code error;
    if (path.empty() || !std::filesystem::is_regular_file(path, error) || error) {
        return;
    }
    LoadedPrefab loaded;
    if (!LoadPrefabFile(path, assets, loaded)) {
        return;
    }

    DirectMembers direct;
    CollectDirect(scene, rootId, direct);
    std::unordered_map<EntityId, EntityId> sceneToLocal;
    for (const auto& [localId, sceneId] : direct.localToScene) {
        if (localId != kNullEntity) {
            sceneToLocal.emplace(sceneId, localId);
        }
    }

    std::unordered_set<EntityId> liveLocals;
    for (const auto& [localId, sceneId] : direct.localToScene) {
        (void)sceneId;
        liveLocals.insert(localId);
    }

    std::vector<EntityId> removed;
    std::vector<PrefabOverride> overrides;
    for (const Entity& templ : loaded.entities) {
        if (templ.id != loaded.root && !liveLocals.contains(templ.id)) {
            removed.push_back(templ.id);
            continue;
        }
        const auto it = direct.localToScene.find(templ.id);
        if (it == direct.localToScene.end()) {
            continue;
        }
        const Entity* live = scene.Find(it->second);
        if (live == nullptr) {
            continue;
        }
        if (IsNestedPrefabRecord(loaded, templ)) {
            const nlohmann::json liveState = NestedStateJson(live->prefab);
            const nlohmann::json fileState = NestedStateJson(templ.prefab);
            if (!PrefabJsonEqual(liveState, fileState)) {
                PrefabOverride over;
                over.localId = templ.id;
                over.path = "$nested";
                over.valueJson = liveState.dump();
                overrides.push_back(std::move(over));
            }
            continue;
        }
        DiffPrefabEntity(templ, *live, sceneToLocal, templ.id, overrides);
    }

    Entity* stored = scene.Find(rootId);
    if (stored == nullptr) {
        return;
    }
    SortRemoved(removed);
    SortOverrides(overrides);
    stored->prefab.removed = std::move(removed);
    stored->prefab.overrides = std::move(overrides);
}

}  // namespace

void CapturePrefabRoot(Scene& scene, EntityId root, const SceneAssetLookup& assets) {
    CaptureOne(scene, root, assets);
}

bool SyncPrefabRoot(
    Scene& scene,
    EntityId rootId,
    const SceneAssetLookup& assets,
    std::vector<std::string>& visiting,
    std::unordered_set<EntityId>* done) {
    if (done != nullptr && done->contains(rootId)) {
        return true;
    }
    const Entity* root = scene.Find(rootId);
    if (root == nullptr || root->prefab.asset.empty()) {
        return false;
    }
    const PrefabLink saved = root->prefab;
    const std::filesystem::path path = ResolvePrefabPath(saved.asset, assets);
    std::error_code error;
    if (path.empty() || !std::filesystem::is_regular_file(path, error) || error) {
        Warn("Could not find prefab {}", saved.asset);
        if (done != nullptr) {
            done->insert(rootId);
        }
        return false;
    }
    const std::string key = CanonicalPrefabKey(path);
    if (std::find(visiting.begin(), visiting.end(), key) != visiting.end()) {
        Error("Prefab cycle involving {}", path.generic_string());
        return false;
    }
    visiting.push_back(key);
    struct VisitGuard {
        std::vector<std::string>* stack;
        ~VisitGuard() {
            if (stack != nullptr && !stack->empty()) {
                stack->pop_back();
            }
        }
    } guard{&visiting};

    LoadedPrefab loaded;
    if (!LoadPrefabFile(path, assets, loaded)) {
        if (done != nullptr) {
            done->insert(rootId);
        }
        return false;
    }

    DirectMembers direct;
    CollectDirect(scene, rootId, direct);
    const std::unordered_set<EntityId> removed(saved.removed.begin(), saved.removed.end());
    const std::vector<EntityId> addedNested = direct.addedNested;

    std::unordered_map<EntityId, EntityId> fileToScene;
    fileToScene.emplace(loaded.root, rootId);
    std::vector<EntityId> nestedToSync;

    for (const Entity& templ : loaded.entities) {
        if (templ.id == loaded.root || removed.contains(templ.id)) {
            continue;
        }
        EntityId sceneId = kNullEntity;
        const auto existing = direct.localToScene.find(templ.id);
        if (existing != direct.localToScene.end()) {
            sceneId = existing->second;
        }
        if (scene.Find(sceneId) == nullptr) {
            sceneId = scene.CreateEntity(templ.name.empty() ? std::string("Entity") : templ.name);
        }
        fileToScene.emplace(templ.id, sceneId);
        if (!IsNestedPrefabRecord(loaded, templ)) {
            continue;
        }
        PrefabLink blob = templ.prefab;
        if (const PrefabOverride* nested = FindOverride(saved.overrides, templ.id, "$nested")) {
            PrefabLink parsed;
            if (!nested->removed && ParseNestedState(nested->valueJson, parsed)) {
                blob.asset = parsed.asset;
                blob.removed = std::move(parsed.removed);
                blob.overrides = std::move(parsed.overrides);
            }
        }
        Entity* nestedEntity = scene.Find(sceneId);
        if (nestedEntity == nullptr) {
            continue;
        }
        nestedEntity->prefab.asset = blob.asset;
        nestedEntity->prefab.removed = blob.removed;
        nestedEntity->prefab.overrides = blob.overrides;
        nestedEntity->prefab.outerLocalId = templ.id;
        nestedToSync.push_back(sceneId);
    }

    for (const Entity& templ : loaded.entities) {
        if (IsNestedPrefabRecord(loaded, templ)) {
            continue;
        }
        if (templ.id != loaded.root && removed.contains(templ.id)) {
            continue;
        }
        const auto it = fileToScene.find(templ.id);
        if (it == fileToScene.end()) {
            continue;
        }
        Entity* destination = scene.Find(it->second);
        if (destination == nullptr) {
            continue;
        }
        if (!StampEntity(*destination, templ, saved.overrides, fileToScene, assets)) {
            Warn("Could not apply prefab {} onto '{}'", path.generic_string(), destination->name);
        }
        destination = scene.Find(it->second);
        if (destination == nullptr) {
            continue;
        }
        if (templ.id == loaded.root) {
            destination->prefab.asset = saved.asset;
            destination->prefab.localId = loaded.root;
            destination->prefab.outerLocalId = saved.outerLocalId;
            destination->prefab.overrides = saved.overrides;
            destination->prefab.removed = saved.removed;
            continue;
        }
        EntityId parentScene = rootId;
        const auto parent = fileToScene.find(templ.parent);
        if (parent != fileToScene.end()) {
            parentScene = parent->second;
        }
        destination->parent = parentScene;
        destination->prefab = {};
        destination->prefab.localId = templ.id;
    }

    for (EntityId nestedId : nestedToSync) {
        Entity* nestedEntity = scene.Find(nestedId);
        if (nestedEntity == nullptr) {
            continue;
        }
        const auto fileId = nestedEntity->prefab.outerLocalId;
        EntityId parentScene = rootId;
        for (const Entity& templ : loaded.entities) {
            if (templ.id != fileId) {
                continue;
            }
            const auto parent = fileToScene.find(templ.parent);
            if (parent != fileToScene.end()) {
                parentScene = parent->second;
            }
            if (!templ.name.empty()) {
                nestedEntity->name = templ.name;
            }
            break;
        }
        nestedEntity->parent = parentScene;
    }

    std::vector<EntityId> kill;
    for (const auto& [localId, sceneId] : direct.localToScene) {
        if (sceneId == rootId || fileToScene.contains(localId)) {
            continue;
        }
        kill.push_back(sceneId);
    }
    for (EntityId sceneId : kill) {
        scene.DestroyEntity(sceneId);
    }

    for (EntityId nestedId : nestedToSync) {
        if (scene.Find(nestedId) != nullptr) {
            SyncPrefabRoot(scene, nestedId, assets, visiting, done);
        }
    }
    for (EntityId nestedId : addedNested) {
        if (scene.Find(nestedId) != nullptr) {
            SyncPrefabRoot(scene, nestedId, assets, visiting, done);
        }
    }
    if (done != nullptr) {
        done->insert(rootId);
    }
    return true;
}

void CapturePrefabOverridesExcept(Scene& scene, EntityId skip, const SceneAssetLookup& assets) {
    std::vector<EntityId> roots = PrefabRoots(scene);
    std::sort(roots.begin(), roots.end(), [&](EntityId left, EntityId right) {
        return PrefabDepth(scene, left) > PrefabDepth(scene, right);
    });
    for (EntityId id : roots) {
        if (id == skip) {
            continue;
        }
        CaptureOne(scene, id, assets);
    }
}

void CapturePrefabOverrides(Scene& scene, const SceneAssetLookup& assets) {
    CapturePrefabOverridesExcept(scene, kNullEntity, assets);
}

void SyncPrefabInstances(Scene& scene, const SceneAssetLookup& assets) {
    std::unordered_set<EntityId> done;
    for (int guard = 0; guard < 8; ++guard) {
        std::vector<EntityId> roots = PrefabRoots(scene);
        if (roots.empty()) {
            return;
        }
        std::sort(roots.begin(), roots.end(), [&](EntityId left, EntityId right) {
            return PrefabDepth(scene, left) < PrefabDepth(scene, right);
        });
        bool ran = false;
        for (EntityId id : roots) {
            if (done.contains(id)) {
                continue;
            }
            const EntityId outer = OuterPrefabRoot(scene, id);
            if (outer != kNullEntity && !done.contains(outer)) {
                continue;
            }
            std::vector<std::string> visiting;
            SyncPrefabRoot(scene, id, assets, visiting, &done);
            done.insert(id);
            ran = true;
        }
        if (!ran) {
            return;
        }
    }
}

bool ApplyPrefab(Scene& scene, EntityId entity, const SceneAssetLookup& assets) {
    const EntityId root = PrefabRoot(scene, entity);
    const Entity* found = scene.Find(root);
    if (found == nullptr || found->prefab.asset.empty()) {
        return false;
    }
    const std::string asset = found->prefab.asset;
    const std::filesystem::path path = ResolvePrefabPath(asset, assets);
    return SavePrefab(scene, root, path, assets, asset);
}

bool RevertPrefab(Scene& scene, EntityId entity, const SceneAssetLookup& assets) {
    const EntityId root = PrefabRoot(scene, entity);
    if (scene.Find(root) == nullptr || scene.Find(root)->prefab.asset.empty()) {
        return false;
    }
    DirectMembers direct;
    CollectDirect(scene, root, direct);
    for (EntityId added : direct.added) {
        scene.DestroyEntity(added);
    }
    for (EntityId added : direct.addedNested) {
        scene.DestroyEntity(added);
    }
    Entity* stored = scene.Find(root);
    if (stored == nullptr) {
        return false;
    }
    stored->prefab.overrides.clear();
    stored->prefab.removed.clear();
    std::vector<std::string> visiting;
    return SyncPrefabRoot(scene, root, assets, visiting, nullptr);
}

bool ApplyPrefabOverride(
    Scene& scene,
    EntityId instanceRoot,
    EntityId localId,
    std::string_view path,
    const SceneAssetLookup& assets) {
    EntityId root = instanceRoot;
    if (scene.Find(root) == nullptr || scene.Find(root)->prefab.asset.empty()) {
        root = PrefabRoot(scene, instanceRoot);
    }
    const Entity* found = scene.Find(root);
    if (found == nullptr || found->prefab.asset.empty()) {
        return false;
    }
    const std::string asset = found->prefab.asset;
    CapturePrefabOverrides(scene, assets);
    found = scene.Find(root);
    if (found == nullptr) {
        return false;
    }
    const PrefabOverride* over = FindOverride(found->prefab.overrides, localId, path);
    if (over == nullptr) {
        return true;
    }
    const PrefabOverride copy = *over;
    if (OverrideValueIsExternal(copy)) {
        Warn("Prefab override '{}' points outside the prefab and was left on the instance", copy.path);
        return false;
    }
    const std::filesystem::path file = ResolvePrefabPath(asset, assets);
    if (!PatchPrefabFile(file, localId, copy)) {
        return false;
    }
    Entity* stored = scene.Find(root);
    if (stored != nullptr) {
        std::vector<PrefabOverride> kept;
        for (const PrefabOverride& item : stored->prefab.overrides) {
            if (item.localId == localId && item.path == path) {
                continue;
            }
            kept.push_back(item);
        }
        stored->prefab.overrides = std::move(kept);
    }
    SyncPrefabInstances(scene, assets);
    return true;
}

bool RevertPrefabOverride(
    Scene& scene,
    EntityId instanceRoot,
    EntityId localId,
    std::string_view path,
    const SceneAssetLookup& assets) {
    EntityId root = instanceRoot;
    if (scene.Find(root) == nullptr || scene.Find(root)->prefab.asset.empty()) {
        root = PrefabRoot(scene, instanceRoot);
    }
    Entity* stored = scene.Find(root);
    if (stored == nullptr || stored->prefab.asset.empty()) {
        return false;
    }
    std::vector<PrefabOverride> kept;
    bool found = false;
    for (const PrefabOverride& item : stored->prefab.overrides) {
        if (item.localId == localId && item.path == path) {
            found = true;
            continue;
        }
        kept.push_back(item);
    }
    if (!found) {
        return true;
    }
    stored->prefab.overrides = std::move(kept);
    std::vector<std::string> visiting;
    return SyncPrefabRoot(scene, root, assets, visiting, nullptr);
}

}  // namespace hyko

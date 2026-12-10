#include "hyko/Prefab.h"

#include "scene/EntityJson.h"

#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <unordered_map>
#include <utility>

namespace hyko {
namespace {

using json = nlohmann::json;

void CollectSubtree(const Scene& scene, EntityId id, std::vector<EntityId>& out) {
    if (scene.Find(id) == nullptr) {
        return;
    }
    out.push_back(id);
    for (EntityId child : scene.Children(id)) {
        CollectSubtree(scene, child, out);
    }
}

void RemapEntityFields(Entity& entity, const std::unordered_map<EntityId, EntityId>& remap) {
    for (ScriptComponent& script : entity.scripts) {
        for (ScriptField& field : script.fields) {
            if (field.type != ScriptFieldType::Entity) {
                continue;
            }
            const auto it = remap.find(field.entity);
            if (it != remap.end()) {
                field.entity = it->second;
            }
        }
    }
    if (entity.joint2D) {
        const auto it = remap.find(entity.joint2D->connectedEntity);
        if (it != remap.end()) {
            entity.joint2D->connectedEntity = it->second;
        }
    }
    if (entity.joint3D) {
        const auto it = remap.find(entity.joint3D->connectedEntity);
        if (it != remap.end()) {
            entity.joint3D->connectedEntity = it->second;
        }
    }
}

void CopyOnto(Entity& destination, const Entity& source) {
    destination.name = source.name;
    destination.persistent = source.persistent;
    destination.transform = source.transform;
    destination.sprite = source.sprite;
    destination.shape = source.shape;
    destination.tilemap = source.tilemap;
    destination.collider = source.collider;
    destination.rigidbody = source.rigidbody;
    destination.boxCollider3D = source.boxCollider3D;
    destination.sphereCollider3D = source.sphereCollider3D;
    destination.capsuleCollider3D = source.capsuleCollider3D;
    destination.convexHullCollider3D = source.convexHullCollider3D;
    destination.meshCollider3D = source.meshCollider3D;
    destination.rigidbody3D = source.rigidbody3D;
    destination.joint3D = source.joint3D;
    destination.character3D = source.character3D;
    destination.animator = source.animator;
    destination.ui = source.ui;
    destination.camera = source.camera;
    destination.scripts = source.scripts;
}

}  // namespace

bool SavePrefab(const Scene& scene, EntityId root, const std::filesystem::path& path, const SceneAssetLookup& assets) {
    if (scene.Find(root) == nullptr) {
        Error("Cannot save a prefab from a missing entity");
        return false;
    }

    std::vector<EntityId> order;
    CollectSubtree(scene, root, order);
    std::unordered_map<EntityId, EntityId> remap;
    EntityId next = 1;
    for (EntityId id : order) {
        remap.emplace(id, next);
        ++next;
    }

    json entities = json::array();
    for (EntityId id : order) {
        const Entity* source = scene.Find(id);
        if (source == nullptr) {
            continue;
        }
        Entity local = *source;
        local.id = remap[id];
        local.parent = id == root ? kNullEntity : remap[source->parent];
        RemapEntityFields(local, remap);
        entities.push_back(WriteEntity(local, assets));
    }

    json document;
    document["version"] = 1;
    document["root"] = remap[root];
    document["entities"] = std::move(entities);

    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            Error("Could not create {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        Error("Could not write prefab {}", path.generic_string());
        return false;
    }
    out << document.dump(2) << '\n';
    if (!out) {
        Error("Could not write prefab {}", path.generic_string());
        return false;
    }
    return true;
}

EntityId InstantiatePrefab(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec2& position) {
    std::ifstream in(path);
    if (!in) {
        Error("Could not open prefab {}", path.generic_string());
        return kNullEntity;
    }

    json document;
    try {
        document = json::parse(in);
    } catch (const json::exception& ex) {
        Error("Could not parse prefab {}: {}", path.generic_string(), ex.what());
        return kNullEntity;
    }
    if (!document.is_object() || !document.contains("entities") || !document.at("entities").is_array()) {
        Error("Prefab {} has no entities", path.generic_string());
        return kNullEntity;
    }
    if (!document.contains("version") || !document.at("version").is_number_integer() || document.at("version").get<int>() != 1) {
        Error("Prefab {} is not version 1", path.generic_string());
        return kNullEntity;
    }

    std::vector<Entity> loaded;
    loaded.reserve(document.at("entities").size());
    for (const json& node : document.at("entities")) {
        Entity entity;
        if (!ReadEntity(node, assets, 2, entity)) {
            Error("Prefab {} has an unreadable entity", path.generic_string());
            return kNullEntity;
        }
        loaded.push_back(std::move(entity));
    }
    if (loaded.empty()) {
        Error("Prefab {} is empty", path.generic_string());
        return kNullEntity;
    }

    EntityId fileRoot = loaded.front().id;
    if (document.contains("root") && document.at("root").is_number_integer()) {
        const auto rootValue = document.at("root").get<std::int64_t>();
        if (rootValue > 0) {
            fileRoot = static_cast<EntityId>(rootValue);
        }
    }

    std::unordered_map<EntityId, EntityId> remap;
    for (const Entity& source : loaded) {
        EntityId parent = kNullEntity;
        if (source.id != fileRoot && source.parent != kNullEntity) {
            const auto it = remap.find(source.parent);
            if (it != remap.end()) {
                parent = it->second;
            }
        }
        const EntityId created = scene.CreateEntity(source.name, parent);
        remap.emplace(source.id, created);
        Entity* destination = scene.Find(created);
        if (destination == nullptr) {
            return kNullEntity;
        }
        CopyOnto(*destination, source);
        destination->parent = parent;
        if (source.id == fileRoot && destination->transform) {
            destination->transform->position = glm::vec3(position, 0.0f);
        }
    }

    EntityId createdRoot = kNullEntity;
    const auto rootIt = remap.find(fileRoot);
    if (rootIt != remap.end()) {
        createdRoot = rootIt->second;
    }
    for (const auto& [fileId, created] : remap) {
        (void)fileId;
        Entity* destination = scene.Find(created);
        if (destination == nullptr) {
            continue;
        }
        RemapEntityFields(*destination, remap);
    }
    return createdRoot;
}

}  // namespace hyko

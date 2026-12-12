#include "hyko/SceneSerializer.h"

#include "scene/SceneJson.h"
#include "scene/SerializeDetail.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"
#include "hyko/Prefab.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <vector>
#include <unordered_set>
#include <utility>

namespace hyko {
json WriteEntity(const Entity& entity, const SceneAssetLookup& assets) {
    (void)assets;
    json node;
    node["id"] = entity.id;
    node["parent"] = entity.parent;
    node["name"] = entity.name;
    if (!entity.tag.empty()) {
        node["tag"] = entity.tag;
    }
    if (!entity.active) {
        node["active"] = false;
    }
    if (entity.persistent) {
        node["persistent"] = true;
    }
    if (!entity.prefab.asset.empty()) {
        node["prefab"] = entity.prefab.asset;
    }
    if (entity.prefab.localId != kNullEntity) {
        node["prefabLocalId"] = entity.prefab.localId;
    }
    if (entity.prefab.outerLocalId != kNullEntity) {
        node["prefabOuterLocalId"] = entity.prefab.outerLocalId;
    }
    if (!entity.prefab.removed.empty()) {
        json removed = json::array();
        for (EntityId id : entity.prefab.removed) {
            removed.push_back(id);
        }
        node["prefabRemoved"] = std::move(removed);
    }
    if (!entity.prefab.overrides.empty()) {
        json overrides = json::array();
        for (const PrefabOverride& over : entity.prefab.overrides) {
            json item;
            item["localId"] = over.localId;
            item["path"] = over.path;
            if (over.removed) {
                item["removed"] = true;
            } else if (!over.valueJson.empty()) {
                try {
                    item["value"] = json::parse(over.valueJson);
                } catch (const json::exception&) {
                    item["value"] = over.valueJson;
                }
            }
            overrides.push_back(std::move(item));
        }
        node["prefabOverrides"] = std::move(overrides);
    }

    if (entity.transform) {
        json transform;
        transform["position"] = WriteVec3(entity.transform->position);
        transform["rotation"] = WriteQuat(entity.transform->rotation);
        transform["scale"] = WriteVec3(entity.transform->scale);
        node["transform"] = std::move(transform);
    }
    WriteSpriteEntity(node, entity, assets);
    WritePhysics2DEntity(node, entity, assets);
    WritePhysics3DEntity(node, entity, assets);
    WriteUiEntity(node, entity, assets);
    WriteRenderEntity(node, entity, assets);
    WriteAudioEntity(node, entity, assets);
    WriteNavigationEntity(node, entity, assets);
    return node;
}

bool ReadEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    if (!node.is_object() || !ReadId(node.value("id", json()), entity.id) || entity.id == kNullEntity) {
        Warn("Skipping a scene entry with no entity id");
        return false;
    }

    entity.parent = kNullEntity;
    if (node.contains("parent")) {
        EntityId parent = kNullEntity;
        if (ReadId(node.at("parent"), parent)) {
            entity.parent = parent;
        }
    }

    entity.name = ReadString(node, "name");
    if (entity.name.empty()) {
        entity.name = "Entity";
    }
    entity.tag = ReadString(node, "tag");
    entity.active = node.contains("active") && node.at("active").is_boolean() ? node.at("active").get<bool>() : true;
    entity.persistent = node.contains("persistent") && node.at("persistent").is_boolean() ? node.at("persistent").get<bool>() : false;
    entity.prefab.asset = ReadString(node, "prefab");
    entity.prefab.localId = kNullEntity;
    if (node.contains("prefabLocalId")) {
        EntityId localId = kNullEntity;
        if (ReadId(node.at("prefabLocalId"), localId)) {
            entity.prefab.localId = localId;
        }
    }
    entity.prefab.outerLocalId = kNullEntity;
    if (node.contains("prefabOuterLocalId")) {
        EntityId outerId = kNullEntity;
        if (ReadId(node.at("prefabOuterLocalId"), outerId)) {
            entity.prefab.outerLocalId = outerId;
        }
    }
    entity.prefab.removed.clear();
    if (node.contains("prefabRemoved") && node.at("prefabRemoved").is_array()) {
        for (const json& removed : node.at("prefabRemoved")) {
            EntityId localId = kNullEntity;
            if (ReadId(removed, localId) && localId != kNullEntity) {
                entity.prefab.removed.push_back(localId);
            }
        }
    }
    entity.prefab.overrides.clear();
    if (node.contains("prefabOverrides") && node.at("prefabOverrides").is_array()) {
        for (const json& item : node.at("prefabOverrides")) {
            if (!item.is_object()) {
                continue;
            }
            PrefabOverride over;
            if (!item.contains("localId") || !ReadId(item.at("localId"), over.localId)) {
                continue;
            }
            over.path = ReadString(item, "path");
            if (over.path.empty()) {
                continue;
            }
            over.removed = item.contains("removed") && item.at("removed").is_boolean() && item.at("removed").get<bool>();
            if (!over.removed && item.contains("value")) {
                over.valueJson = item.at("value").dump();
            }
            entity.prefab.overrides.push_back(std::move(over));
        }
    }

    TransformComponent transform;
    if (node.contains("transform") && node.at("transform").is_object()) {
        const json& value = node.at("transform");
        if (value.contains("position")) {
            ReadVec3(value.at("position"), transform.position, 0.0f);
        }
        if (value.contains("rotation")) {
            ReadQuat(value.at("rotation"), transform.rotation);
        }
        if (value.contains("scale")) {
            ReadVec3(value.at("scale"), transform.scale, 1.0f);
        }
    }
    entity.transform = transform;
    ReadSpriteEntity(node, assets, version, entity);
    ReadPhysics2DEntity(node, assets, version, entity);
    ReadPhysics3DEntity(node, assets, version, entity);
    ReadUiEntity(node, assets, version, entity);
    ReadRenderEntity(node, assets, version, entity);
    ReadAudioEntity(node, assets, version, entity);
    ReadNavigationEntity(node, assets, version, entity);
    ReadScripts(node, entity);
    return true;
}

void MigrateAssetIdsInJson(json& node, const SceneAssetLookup& assets) {
    if (!assets.serializeId) {
        return;
    }
    if (node.is_array()) {
        for (json& child : node) {
            MigrateAssetIdsInJson(child, assets);
        }
        return;
    }
    if (!node.is_object()) {
        return;
    }
    static constexpr std::string_view kAssetKeys[] = {
        "sprite",
        "normalMap",
        "shaderVertex",
        "shaderFragment",
        "texture",
        "mesh",
        "albedoTexture",
        "normalTexture",
        "metallicRoughnessTexture",
        "aoTexture",
        "emissiveTexture",
        "hdri",
        "sound",
        "font",
        "lut",
        "prefab",
    };
    for (auto it = node.begin(); it != node.end(); ++it) {
        if (it.value().is_string()) {
            const bool isAssetKey = std::find(std::begin(kAssetKeys), std::end(kAssetKeys), it.key()) != std::end(kAssetKeys);
            if (isAssetKey) {
                const std::string value = it.value().get<std::string>();
                if (!value.empty()) {
                    const std::string migrated = assets.serializeId(value);
                    if (!migrated.empty()) {
                        it.value() = migrated;
                    }
                }
            }
        } else {
            MigrateAssetIdsInJson(it.value(), assets);
        }
    }
}

bool SaveScene(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec4& clearColor) {
    CapturePrefabOverrides(scene, assets);
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            Error("Could not create {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }

    json entities = json::array();
    for (const Entity& entity : scene.Entities()) {
        entities.push_back(WriteEntity(entity, assets));
    }

    json layers = json::array();
    for (const SortingLayer& layer : scene.Layers()) {
        json node;
        node["name"] = layer.name;
        node["ySort"] = layer.ySort;
        layers.push_back(std::move(node));
    }

    json doc;
    doc["version"] = kVersion;
    doc["nextId"] = scene.NextId();
    doc["clearColor"] = WriteVec4(clearColor);
    json physics2d;
    physics2d["gravity"] = WriteVec2(scene.Physics2D().gravity);
    physics2d["fixedDeltaTime"] = scene.Physics2D().fixedDeltaTime;
    doc["physics2d"] = std::move(physics2d);
    json physics3d;
    physics3d["gravity"] = WriteVec3(scene.Physics3D().gravity);
    physics3d["fixedDeltaTime"] = scene.Physics3D().fixedDeltaTime;
    doc["physics3d"] = std::move(physics3d);
    json navMesh;
    const NavMeshBakeSettings& bake = scene.NavMeshBake();
    navMesh["agentRadius"] = bake.agentRadius;
    navMesh["agentHeight"] = bake.agentHeight;
    navMesh["maxSlopeDegrees"] = bake.maxSlopeDegrees;
    navMesh["stepHeight"] = bake.stepHeight;
    navMesh["cellSize"] = bake.cellSize;
    navMesh["cellHeight"] = bake.cellHeight;
    if (!bake.assetPath.empty()) {
        navMesh["asset"] = bake.assetPath;
    }
    doc["navMesh"] = std::move(navMesh);
    json lighting2d;
    lighting2d["enabled"] = scene.Lighting2D().enabled;
    lighting2d["ambientColor"] = WriteVec3(scene.Lighting2D().ambientColor);
    lighting2d["ambientIntensity"] = scene.Lighting2D().ambientIntensity;
    lighting2d["enableShadows"] = scene.Lighting2D().enableShadows;
    doc["lighting2d"] = std::move(lighting2d);
    const PostProcessSettings& post = scene.PostProcess();
    json postProcess;
    postProcess["bloom"] = post.bloom;
    postProcess["bloomThreshold"] = post.bloomThreshold;
    postProcess["bloomKnee"] = post.bloomKnee;
    postProcess["bloomIntensity"] = post.bloomIntensity;
    postProcess["bloomRadius"] = post.bloomRadius;
    postProcess["aces"] = post.aces;
    postProcess["exposure"] = post.exposure;
    postProcess["contrast"] = post.contrast;
    postProcess["saturation"] = post.saturation;
    if (!post.lutPath.empty()) {
        postProcess["lut"] = post.lutPath;
    }
    postProcess["vignetteIntensity"] = post.vignetteIntensity;
    postProcess["vignetteSmoothness"] = post.vignetteSmoothness;
    postProcess["fxaa"] = post.fxaa;
    postProcess["pixelScale"] = post.pixelScale;
    postProcess["transitionColor"] = WriteVec3(post.transitionColor);
    postProcess["wipeDirection"] = WriteVec2(post.wipeDirection);
    postProcess["wipeSoftness"] = post.wipeSoftness;
    doc["postProcess"] = std::move(postProcess);
    doc["layers"] = std::move(layers);
    doc["entities"] = std::move(entities);

    std::ofstream out(path, std::ios::binary);
    if (!out) {
        Error("Could not write scene {}", path.generic_string());
        return false;
    }
    MigrateAssetIdsInJson(doc, assets);
    out << doc.dump(2) << '\n';
    if (!out) {
        Error("Could not write scene {}", path.generic_string());
        return false;
    }
    return true;
}

bool LoadScene(Scene& scene, const std::filesystem::path& path, const SceneAssetLookup& assets, glm::vec4& clearColor) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        Error("Could not open scene {}", path.generic_string());
        return false;
    }

    json doc;
    try {
        doc = json::parse(bytes.begin(), bytes.end());
    } catch (const json::exception& ex) {
        Error("Could not parse scene {}: {}", path.generic_string(), ex.what());
        return false;
    }

    if (!doc.is_object()) {
        Error("Scene file {} is not a JSON object", path.generic_string());
        return false;
    }
    int version = 0;
    if (!doc.contains("version") || !ReadInt(doc.at("version"), version) || version < 1 || version > kVersion) {
        Error("Scene file {} uses an unsupported version", path.generic_string());
        return false;
    }
    if (!doc.contains("entities") || !doc.at("entities").is_array()) {
        Error("Scene file {} has no entity list", path.generic_string());
        return false;
    }

    try {
        std::vector<Entity> entities;
        std::unordered_set<EntityId> seen;
        for (const json& node : doc.at("entities")) {
            Entity entity;
            if (!ReadEntity(node, assets, version, entity)) {
                continue;
            }
            if (!seen.insert(entity.id).second) {
                Warn("Skipping duplicate entity id {}", entity.id);
                continue;
            }
            entities.push_back(std::move(entity));
        }

        for (Entity& entity : entities) {
            if (entity.parent != kNullEntity && !seen.contains(entity.parent)) {
                Warn("Entity '{}' referred to a missing parent and is now a root", entity.name);
                entity.parent = kNullEntity;
            }
        }

        EntityId nextId = 1;
        if (doc.contains("nextId")) {
            EntityId parsed = 1;
            if (ReadId(doc.at("nextId"), parsed)) {
                nextId = parsed;
            }
        }

        if (doc.contains("clearColor")) {
            glm::vec4 loaded = clearColor;
            if (ReadVec4(doc.at("clearColor"), loaded)) {
                clearColor = loaded;
            }
        }

        std::vector<SortingLayer> layers;
        const auto known = [&layers](const std::string& name) {
            return std::find_if(layers.begin(), layers.end(), [&](const SortingLayer& layer) {
                       return layer.name == name;
                   }) != layers.end();
        };
        if (doc.contains("layers") && doc.at("layers").is_array()) {
            for (const json& layer : doc.at("layers")) {
                SortingLayer parsed;
                if (layer.is_string()) {
                    parsed.name = layer.get<std::string>();
                } else if (layer.is_object()) {
                    parsed.name = ReadString(layer, "name");
                    if (layer.contains("ySort") && layer.at("ySort").is_boolean()) {
                        parsed.ySort = layer.at("ySort").get<bool>();
                    }
                }
                if (!parsed.name.empty() && !known(parsed.name)) {
                    layers.push_back(std::move(parsed));
                }
            }
        }
        if (layers.empty()) {
            layers.push_back(SortingLayer{"Default"});
        }
        for (const Entity& entity : entities) {
            const auto note = [&layers, &known](const std::string& name) {
                if (!name.empty() && !known(name)) {
                    layers.push_back(SortingLayer{name, false});
                }
            };
            if (entity.sprite) {
                note(entity.sprite->sortingLayer);
            }
            if (entity.shape) {
                note(entity.shape->sortingLayer);
            }
            if (entity.tilemap) {
                note(entity.tilemap->sortingLayer);
            }
            if (entity.particles) {
                note(entity.particles->sortingLayer);
            }
        }

        scene.Reset(std::move(entities), nextId);
        scene.SetLayers(std::move(layers));
        Physics2DSettings physics2d;
        if (doc.contains("physics2d") && doc.at("physics2d").is_object()) {
            const json& p = doc.at("physics2d");
            if (p.contains("gravity")) {
                ReadVec2(p.at("gravity"), physics2d.gravity);
            }
            if (p.contains("fixedDeltaTime") && p.at("fixedDeltaTime").is_number()) {
                physics2d.fixedDeltaTime = p.at("fixedDeltaTime").get<float>();
            }
        }
        scene.SetPhysics2D(physics2d);
        Physics3DSettings physics3d;
        if (doc.contains("physics3d") && doc.at("physics3d").is_object()) {
            const json& p = doc.at("physics3d");
            if (p.contains("gravity")) {
                ReadVec3(p.at("gravity"), physics3d.gravity, physics3d.gravity.z);
            }
            if (p.contains("fixedDeltaTime") && p.at("fixedDeltaTime").is_number()) {
                physics3d.fixedDeltaTime = p.at("fixedDeltaTime").get<float>();
            }
        }
        scene.SetPhysics3D(physics3d);
        NavMeshBakeSettings navMesh;
        if (doc.contains("navMesh") && doc.at("navMesh").is_object()) {
            const json& n = doc.at("navMesh");
            if (n.contains("agentRadius") && n.at("agentRadius").is_number()) {
                navMesh.agentRadius = n.at("agentRadius").get<float>();
            }
            if (n.contains("agentHeight") && n.at("agentHeight").is_number()) {
                navMesh.agentHeight = n.at("agentHeight").get<float>();
            }
            if (n.contains("maxSlopeDegrees") && n.at("maxSlopeDegrees").is_number()) {
                navMesh.maxSlopeDegrees = n.at("maxSlopeDegrees").get<float>();
            }
            if (n.contains("stepHeight") && n.at("stepHeight").is_number()) {
                navMesh.stepHeight = n.at("stepHeight").get<float>();
            }
            if (n.contains("cellSize") && n.at("cellSize").is_number()) {
                navMesh.cellSize = n.at("cellSize").get<float>();
            }
            if (n.contains("cellHeight") && n.at("cellHeight").is_number()) {
                navMesh.cellHeight = n.at("cellHeight").get<float>();
            }
            navMesh.assetPath = ReadString(n, "asset");
        }
        scene.SetNavMeshBake(navMesh);
        Lighting2DSettings lighting2d;
        if (doc.contains("lighting2d") && doc.at("lighting2d").is_object()) {
            const json& l = doc.at("lighting2d");
            if (l.contains("enabled") && l.at("enabled").is_boolean()) {
                lighting2d.enabled = l.at("enabled").get<bool>();
            }
            if (l.contains("ambientColor")) {
                ReadVec3(l.at("ambientColor"), lighting2d.ambientColor, 0.2f);
            }
            if (l.contains("ambientIntensity") && l.at("ambientIntensity").is_number()) {
                lighting2d.ambientIntensity = l.at("ambientIntensity").get<float>();
            }
            if (l.contains("enableShadows") && l.at("enableShadows").is_boolean()) {
                lighting2d.enableShadows = l.at("enableShadows").get<bool>();
            }
        }
        scene.SetLighting2D(lighting2d);
        PostProcessSettings post;
        if (doc.contains("postProcess") && doc.at("postProcess").is_object()) {
            const json& node = doc.at("postProcess");
            if (node.contains("bloom") && node.at("bloom").is_boolean()) {
                post.bloom = node.at("bloom").get<bool>();
            }
            if (node.contains("bloomThreshold") && node.at("bloomThreshold").is_number()) {
                post.bloomThreshold = node.at("bloomThreshold").get<float>();
            }
            if (node.contains("bloomKnee") && node.at("bloomKnee").is_number()) {
                post.bloomKnee = node.at("bloomKnee").get<float>();
            }
            if (node.contains("bloomIntensity") && node.at("bloomIntensity").is_number()) {
                post.bloomIntensity = node.at("bloomIntensity").get<float>();
            }
            if (node.contains("bloomRadius") && node.at("bloomRadius").is_number()) {
                post.bloomRadius = node.at("bloomRadius").get<float>();
            }
            if (node.contains("aces") && node.at("aces").is_boolean()) {
                post.aces = node.at("aces").get<bool>();
            }
            if (node.contains("exposure") && node.at("exposure").is_number()) {
                post.exposure = node.at("exposure").get<float>();
            }
            if (node.contains("contrast") && node.at("contrast").is_number()) {
                post.contrast = node.at("contrast").get<float>();
            }
            if (node.contains("saturation") && node.at("saturation").is_number()) {
                post.saturation = node.at("saturation").get<float>();
            }
            post.lutPath = ReadString(node, "lut");
            if (!post.lutPath.empty() && assets.textureFromId) {
                post.lut = assets.textureFromId(post.lutPath);
            }
            if (node.contains("vignetteIntensity") && node.at("vignetteIntensity").is_number()) {
                post.vignetteIntensity = node.at("vignetteIntensity").get<float>();
            }
            if (node.contains("vignetteSmoothness") && node.at("vignetteSmoothness").is_number()) {
                post.vignetteSmoothness = node.at("vignetteSmoothness").get<float>();
            }
            if (node.contains("fxaa") && node.at("fxaa").is_boolean()) {
                post.fxaa = node.at("fxaa").get<bool>();
            }
            if (node.contains("pixelScale") && node.at("pixelScale").is_number()) {
                post.pixelScale = node.at("pixelScale").get<int>();
            }
            if (node.contains("transitionColor")) {
                ReadVec3(node.at("transitionColor"), post.transitionColor, 0.0f);
            }
            if (node.contains("wipeDirection")) {
                ReadVec2(node.at("wipeDirection"), post.wipeDirection);
            }
            if (node.contains("wipeSoftness") && node.at("wipeSoftness").is_number()) {
                post.wipeSoftness = node.at("wipeSoftness").get<float>();
            }
        }
        scene.SetPostProcess(std::move(post));
        scene.ClearScreenTransition();
        SyncPrefabInstances(scene, assets);
        return true;
    } catch (const json::exception& ex) {
        Error("Could not read scene {}: {}", path.generic_string(), ex.what());
        return false;
    }
}
}  // namespace hyko

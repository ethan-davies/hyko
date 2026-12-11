#include "hyko/Prefab.h"

#include "scene/EntityJson.h"
#include "scene/PrefabInternal.h"
#include "scene/SerializeDetail.h"
#include "scene/SceneJson.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
namespace {

using json = nlohmann::json;

constexpr double kNumberEpsilon = 1.0e-4;

bool CloseNumber(double left, double right) {
    const double scale = std::max(1.0, std::max(std::abs(left), std::abs(right)));
    return std::abs(left - right) <= kNumberEpsilon * scale;
}

bool JsonEqual(const json& left, const json& right) {
    if (left.is_number() && right.is_number()) {
        return CloseNumber(left.get<double>(), right.get<double>());
    }
    if (left.type() != right.type()) {
        return false;
    }
    if (left.is_array()) {
        if (left.size() != right.size()) {
            return false;
        }
        for (std::size_t index = 0; index < left.size(); ++index) {
            if (!JsonEqual(left.at(index), right.at(index))) {
                return false;
            }
        }
        return true;
    }
    if (left.is_object()) {
        if (left.size() != right.size()) {
            return false;
        }
        for (const auto& item : left.items()) {
            if (!right.contains(item.key()) || !JsonEqual(item.value(), right.at(item.key()))) {
                return false;
            }
        }
        return true;
    }
    return left == right;
}

bool IsLinkKey(const std::string& key) {
    return key == "id" || key == "parent" || key == "prefab" || key == "prefabLocalId" || key == "prefabOuterLocalId" ||
        key == "prefabRemoved" || key == "prefabOverrides";
}

std::string JoinPath(const std::string& prefix, const std::string& key) {
    if (prefix.empty()) {
        return key;
    }
    return prefix + "." + key;
}

std::vector<std::string> SplitPath(const std::string& path) {
    std::vector<std::string> parts;
    std::string part;
    for (char character : path) {
        if (character == '.') {
            if (!part.empty()) {
                parts.push_back(part);
                part.clear();
            }
            continue;
        }
        part.push_back(character);
    }
    if (!part.empty()) {
        parts.push_back(std::move(part));
    }
    return parts;
}

bool ContainsExternal(const json& value) {
    if (value.is_object()) {
        if (value.contains("external")) {
            return true;
        }
        for (const auto& item : value.items()) {
            if (ContainsExternal(item.value())) {
                return true;
            }
        }
        return false;
    }
    if (value.is_array()) {
        for (const json& item : value) {
            if (ContainsExternal(item)) {
                return true;
            }
        }
    }
    return false;
}

json IndexByName(const json& array, const char* key) {
    json indexed = json::object();
    if (!array.is_array()) {
        return indexed;
    }
    for (const json& item : array) {
        if (!item.is_object()) {
            continue;
        }
        const std::string name = item.value(key, std::string());
        if (!name.empty()) {
            indexed[name] = item;
        }
    }
    return indexed;
}

void DiffScripts(const json& templ, const json& instance, EntityId localId, std::vector<PrefabOverride>& out) {
    const json left = IndexByName(templ.is_array() ? templ : json::array(), "behavior");
    const json right = IndexByName(instance.is_array() ? instance : json::array(), "behavior");
    std::set<std::string> names;
    for (const auto& item : left.items()) {
        names.insert(item.key());
    }
    for (const auto& item : right.items()) {
        names.insert(item.key());
    }
    for (const std::string& behavior : names) {
        const bool inTemplate = left.contains(behavior);
        const bool inInstance = right.contains(behavior);
        const std::string scriptPath = "scripts." + behavior;
        if (!inInstance) {
            PrefabOverride over;
            over.localId = localId;
            over.path = scriptPath;
            over.removed = true;
            out.push_back(std::move(over));
            continue;
        }
        if (!inTemplate) {
            PrefabOverride over;
            over.localId = localId;
            over.path = scriptPath;
            over.valueJson = right.at(behavior).dump();
            out.push_back(std::move(over));
            continue;
        }
        const json templateFields = IndexByName(left.at(behavior).value("fields", json::array()), "name");
        const json instanceFields = IndexByName(right.at(behavior).value("fields", json::array()), "name");
        std::set<std::string> fields;
        for (const auto& item : templateFields.items()) {
            fields.insert(item.key());
        }
        for (const auto& item : instanceFields.items()) {
            fields.insert(item.key());
        }
        for (const std::string& field : fields) {
            const std::string fieldPath = scriptPath + "." + field;
            if (!instanceFields.contains(field)) {
                PrefabOverride over;
                over.localId = localId;
                over.path = fieldPath;
                over.removed = true;
                out.push_back(std::move(over));
                continue;
            }
            if (!templateFields.contains(field) ||
                templateFields.at(field).value("type", std::string()) != instanceFields.at(field).value("type", std::string()) ||
                !JsonEqual(
                    templateFields.at(field).value("value", json()),
                    instanceFields.at(field).value("value", json()))) {
                json payload;
                payload["type"] = instanceFields.at(field).value("type", std::string("float"));
                payload["value"] = instanceFields.at(field).value("value", json());
                PrefabOverride over;
                over.localId = localId;
                over.path = fieldPath;
                over.valueJson = payload.dump();
                out.push_back(std::move(over));
            }
        }
    }
}

void DiffJson(const json& templ, const json& instance, const std::string& path, EntityId localId, std::vector<PrefabOverride>& out) {
    if (path == "sprite.accumulator") {
        return;
    }
    if (templ.is_object() && instance.is_object()) {
        std::set<std::string> keys;
        for (const auto& item : templ.items()) {
            keys.insert(item.key());
        }
        for (const auto& item : instance.items()) {
            keys.insert(item.key());
        }
        for (const std::string& key : keys) {
            if (path.empty() && IsLinkKey(key)) {
                continue;
            }
            if (path == "sprite" && key == "accumulator") {
                continue;
            }
            if (path.empty() && key == "scripts") {
                DiffScripts(templ.value("scripts", json::array()), instance.value("scripts", json::array()), localId, out);
                continue;
            }
            DiffJson(templ.value(key, json()), instance.value(key, json()), JoinPath(path, key), localId, out);
        }
        return;
    }
    if (JsonEqual(templ, instance) || path.empty()) {
        return;
    }
    PrefabOverride over;
    over.localId = localId;
    over.path = path;
    if (instance.is_null()) {
        over.removed = true;
    } else {
        over.valueJson = instance.dump();
    }
    out.push_back(std::move(over));
}

bool ApplyScriptJson(json& node, const PrefabOverride& over) {
    const std::string rest = over.path.substr(std::string("scripts.").size());
    const std::size_t dot = rest.find('.');
    const std::string behavior = dot == std::string::npos ? rest : rest.substr(0, dot);
    const std::string field = dot == std::string::npos ? std::string() : rest.substr(dot + 1);
    if (behavior.empty()) {
        return false;
    }
    if (!node.contains("scripts") || !node.at("scripts").is_array()) {
        node["scripts"] = json::array();
    }
    json& scripts = node["scripts"];
    int index = -1;
    for (std::size_t scriptIndex = 0; scriptIndex < scripts.size(); ++scriptIndex) {
        const json& script = scripts.at(scriptIndex);
        if (script.is_object() && script.value("behavior", std::string()) == behavior) {
            index = static_cast<int>(scriptIndex);
            break;
        }
    }
    if (field.empty()) {
        if (over.removed) {
            if (index >= 0) {
                scripts.erase(scripts.begin() + index);
            }
            return true;
        }
        const json value = over.valueJson.empty() ? json::object() : json::parse(over.valueJson);
        if (index >= 0) {
            scripts[static_cast<std::size_t>(index)] = value;
        } else {
            scripts.push_back(value);
        }
        return true;
    }
    if (over.removed) {
        if (index < 0 || !scripts.at(static_cast<std::size_t>(index)).contains("fields")) {
            return true;
        }
        json& fields = scripts.at(static_cast<std::size_t>(index))["fields"];
        if (!fields.is_array()) {
            return true;
        }
        for (std::size_t fieldIndex = 0; fieldIndex < fields.size(); ++fieldIndex) {
            if (fields.at(fieldIndex).value("name", std::string()) == field) {
                fields.erase(fields.begin() + static_cast<std::ptrdiff_t>(fieldIndex));
                break;
            }
        }
        return true;
    }
    if (index < 0) {
        json created;
        created["behavior"] = behavior;
        created["fields"] = json::array();
        scripts.push_back(std::move(created));
        index = static_cast<int>(scripts.size() - 1);
    }
    const json payload = over.valueJson.empty() ? json::object() : json::parse(over.valueJson);
    json fieldNode;
    fieldNode["name"] = field;
    fieldNode["type"] = payload.value("type", std::string("float"));
    fieldNode["value"] = payload.contains("value") ? payload.at("value") : payload;
    json& fields = scripts.at(static_cast<std::size_t>(index))["fields"];
    if (!fields.is_array()) {
        fields = json::array();
    }
    for (json& item : fields) {
        if (item.value("name", std::string()) == field) {
            item = std::move(fieldNode);
            return true;
        }
    }
    fields.push_back(std::move(fieldNode));
    return true;
}

void RemapJsonId(json& value, const std::unordered_map<EntityId, EntityId>& localToScene) {
    if (value.is_object() && value.contains("external")) {
        EntityId id = kNullEntity;
        if (ReadId(value.at("external"), id)) {
            value = id;
        }
        return;
    }
    EntityId id = kNullEntity;
    if (!ReadId(value, id)) {
        return;
    }
    if (id == kNullEntity) {
        value = kNullEntity;
        return;
    }
    const auto it = localToScene.find(id);
    value = it == localToScene.end() ? kNullEntity : it->second;
}

void RemapJsonRefs(json& node, const std::unordered_map<EntityId, EntityId>& localToScene) {
    const auto remapJoint = [&](const char* key) {
        if (node.contains(key) && node.at(key).is_object() && node.at(key).contains("connectedEntity")) {
            RemapJsonId(node.at(key)["connectedEntity"], localToScene);
        }
    };
    remapJoint("joint2D");
    remapJoint("joint3D");
    if (!node.contains("scripts") || !node.at("scripts").is_array()) {
        return;
    }
    for (json& script : node["scripts"]) {
        if (!script.is_object() || !script.contains("fields") || !script.at("fields").is_array()) {
            continue;
        }
        for (json& field : script["fields"]) {
            if (field.is_object() && field.value("type", std::string()) == "entity" && field.contains("value")) {
                RemapJsonId(field["value"], localToScene);
            }
        }
    }
}

void NormalizeInstanceRefs(json& node, const std::unordered_map<EntityId, EntityId>& sceneToLocal) {
    const auto normalize = [&](json& value) {
        EntityId id = kNullEntity;
        if (!ReadId(value, id) || id == kNullEntity) {
            return;
        }
        const auto it = sceneToLocal.find(id);
        if (it != sceneToLocal.end()) {
            value = it->second;
            return;
        }
        value = json::object({{"external", id}});
    };
    const auto visitJoint = [&](const char* key) {
        if (node.contains(key) && node.at(key).is_object() && node.at(key).contains("connectedEntity")) {
            normalize(node.at(key)["connectedEntity"]);
        }
    };
    visitJoint("joint2D");
    visitJoint("joint3D");
    if (!node.contains("scripts") || !node.at("scripts").is_array()) {
        return;
    }
    for (json& script : node["scripts"]) {
        if (!script.is_object() || !script.contains("fields") || !script.at("fields").is_array()) {
            continue;
        }
        for (json& field : script["fields"]) {
            if (field.is_object() && field.value("type", std::string()) == "entity" && field.contains("value")) {
                normalize(field["value"]);
            }
        }
    }
}

json EntityJson(const Entity& entity) {
    Entity copy = entity;
    copy.prefab = {};
    json node = WriteEntity(copy, {});
    for (const char* key : {"id", "parent", "prefab", "prefabLocalId", "prefabOuterLocalId", "prefabRemoved", "prefabOverrides"}) {
        node.erase(key);
    }
    return node;
}

void RemapOne(EntityId& id, const std::unordered_map<EntityId, EntityId>& remap, bool zeroUnmapped) {
    if (id == kNullEntity) {
        return;
    }
    const auto it = remap.find(id);
    if (it != remap.end()) {
        id = it->second;
    } else if (zeroUnmapped) {
        id = kNullEntity;
    }
}

json OverridesToJson(const std::vector<PrefabOverride>& overrides) {
    std::vector<PrefabOverride> sorted = overrides;
    std::sort(sorted.begin(), sorted.end(), [](const PrefabOverride& left, const PrefabOverride& right) {
        if (left.localId != right.localId) {
            return left.localId < right.localId;
        }
        if (left.path != right.path) {
            return left.path < right.path;
        }
        return left.removed < right.removed;
    });
    json array = json::array();
    for (const PrefabOverride& over : sorted) {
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
        array.push_back(std::move(item));
    }
    return array;
}

json RemovedToJson(const std::vector<EntityId>& removed) {
    std::vector<EntityId> sorted = removed;
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    json array = json::array();
    for (EntityId id : sorted) {
        array.push_back(id);
    }
    return array;
}

struct CollectedNode {
    EntityId sceneId = kNullEntity;
    bool nested = false;
};

void CollectSaveNodes(const Scene& scene, EntityId id, EntityId root, std::vector<CollectedNode>& out) {
    const Entity* entity = scene.Find(id);
    if (entity == nullptr) {
        return;
    }
    const bool nested = id != root && !entity->prefab.asset.empty();
    out.push_back(CollectedNode{id, nested});
    if (nested) {
        return;
    }
    for (EntityId child : scene.Children(id)) {
        CollectSaveNodes(scene, child, root, out);
    }
}

bool WriteTextFile(const std::filesystem::path& path, const json& document) {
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

}  // namespace

using json = nlohmann::json;

std::filesystem::path ResolvePrefabPath(const std::string& asset, const SceneAssetLookup& assets) {
    if (asset.empty()) {
        return {};
    }
    if (assets.pathFromId) {
        const std::filesystem::path resolved = assets.pathFromId(asset);
        if (!resolved.empty()) {
            return resolved;
        }
    }
    return std::filesystem::path(asset);
}

std::string CanonicalPrefabKey(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    if (error || canonical.empty()) {
        return path.generic_string();
    }
    return canonical.generic_string();
}

bool IsNestedPrefabRecord(const LoadedPrefab& file, const Entity& entity) {
    return file.version >= 2 && entity.id != file.root && !entity.prefab.asset.empty();
}

bool PrefabJsonEqual(const json& left, const json& right) {
    return JsonEqual(left, right);
}

bool LoadPrefabFile(const std::filesystem::path& path, const SceneAssetLookup& assets, LoadedPrefab& out) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        Error("Could not open prefab {}", path.generic_string());
        return false;
    }
    json document;
    try {
        document = json::parse(bytes.begin(), bytes.end());
    } catch (const json::exception& ex) {
        Error("Could not parse prefab {}: {}", path.generic_string(), ex.what());
        return false;
    }
    if (!document.is_object() || !document.contains("entities") || !document.at("entities").is_array()) {
        Error("Prefab {} has no entities", path.generic_string());
        return false;
    }
    int version = 0;
    if (!document.contains("version") || !ReadInt(document.at("version"), version) || (version != 1 && version != 2)) {
        Error("Prefab {} is not a supported version", path.generic_string());
        return false;
    }

    const int entityVersion = version == 1 ? 2 : kVersion;
    std::vector<Entity> loaded;
    std::unordered_set<EntityId> seen;
    loaded.reserve(document.at("entities").size());
    for (const json& node : document.at("entities")) {
        Entity entity;
        if (!ReadEntity(node, assets, entityVersion, entity)) {
            Error("Prefab {} has an unreadable entity", path.generic_string());
            return false;
        }
        if (!seen.insert(entity.id).second) {
            Error("Prefab {} repeats entity id {}", path.generic_string(), entity.id);
            return false;
        }
        loaded.push_back(std::move(entity));
    }
    if (loaded.empty()) {
        Error("Prefab {} is empty", path.generic_string());
        return false;
    }

    EntityId fileRoot = loaded.front().id;
    if (document.contains("root") && document.at("root").is_number_integer()) {
        const auto rootValue = document.at("root").get<std::int64_t>();
        if (rootValue > 0) {
            fileRoot = static_cast<EntityId>(rootValue);
        }
    }
    if (!seen.contains(fileRoot)) {
        fileRoot = loaded.front().id;
    }

    EntityId nextLocalId = 1;
    if (version >= 2 && document.contains("nextLocalId")) {
        EntityId parsed = 1;
        if (ReadId(document.at("nextLocalId"), parsed) && parsed > 0) {
            nextLocalId = parsed;
        }
    }
    for (const Entity& entity : loaded) {
        nextLocalId = std::max(nextLocalId, entity.id + 1);
    }

    out.version = version;
    out.root = fileRoot;
    out.nextLocalId = nextLocalId;
    out.entities = std::move(loaded);
    return true;
}

void RemapScriptField(ScriptField& field, const std::unordered_map<EntityId, EntityId>& remap, bool zeroUnmapped) {
    if (field.type == ScriptFieldType::Entity) {
        RemapOne(field.entity, remap, zeroUnmapped);
        return;
    }
    if (field.type == ScriptFieldType::Vector) {
        for (ScriptField& element : field.elements) {
            RemapScriptField(element, remap, zeroUnmapped);
        }
    }
}

void RemapEntityReferences(Entity& entity, const std::unordered_map<EntityId, EntityId>& remap, bool zeroUnmapped) {
    for (ScriptComponent& script : entity.scripts) {
        for (ScriptField& field : script.fields) {
            RemapScriptField(field, remap, zeroUnmapped);
        }
    }
    if (entity.joint2D) {
        RemapOne(entity.joint2D->connectedEntity, remap, zeroUnmapped);
    }
    if (entity.joint3D) {
        RemapOne(entity.joint3D->connectedEntity, remap, zeroUnmapped);
    }
}

bool ApplyOverrideJson(json& node, const PrefabOverride& over) {
    try {
        if (over.path.empty() || over.path == "$nested") {
            return true;
        }
        if (over.path.rfind("scripts.", 0) == 0) {
            return ApplyScriptJson(node, over);
        }
        const std::vector<std::string> parts = SplitPath(over.path);
        if (parts.empty()) {
            return false;
        }
        json* cursor = &node;
        for (std::size_t index = 0; index + 1 < parts.size(); ++index) {
            if (!cursor->is_object()) {
                return false;
            }
            json& child = (*cursor)[parts[index]];
            if (!child.is_object()) {
                child = json::object();
            }
            cursor = &child;
        }
        if (!cursor->is_object()) {
            return false;
        }
        if (over.removed) {
            cursor->erase(parts.back());
            return true;
        }
        (*cursor)[parts.back()] = over.valueJson.empty() ? json() : json::parse(over.valueJson);
        return true;
    } catch (const json::exception&) {
        return false;
    }
}

bool StampEntity(
    Entity& destination,
    const Entity& templateEntity,
    const std::vector<PrefabOverride>& overrides,
    const std::unordered_map<EntityId, EntityId>& localToScene,
    const SceneAssetLookup& assets) {
    json node = WriteEntity(templateEntity, assets);
    for (const PrefabOverride& over : overrides) {
        if (over.localId != templateEntity.id || over.path == "$nested") {
            continue;
        }
        if (!ApplyOverrideJson(node, over)) {
            return false;
        }
    }
    RemapJsonRefs(node, localToScene);
    Entity parsed;
    if (!ReadEntity(node, assets, kVersion, parsed)) {
        return false;
    }
    const EntityId id = destination.id;
    const EntityId parent = destination.parent;
    const PrefabLink link = destination.prefab;
    destination = std::move(parsed);
    destination.id = id;
    destination.parent = parent;
    destination.prefab = link;
    return true;
}

void DiffPrefabEntity(
    const Entity& templateEntity,
    const Entity& instanceEntity,
    const std::unordered_map<EntityId, EntityId>& sceneToLocal,
    EntityId localId,
    std::vector<PrefabOverride>& out) {
    json templ = EntityJson(templateEntity);
    json instance = EntityJson(instanceEntity);
    NormalizeInstanceRefs(instance, sceneToLocal);
    DiffJson(templ, instance, {}, localId, out);
}

json NestedStateJson(const PrefabLink& link) {
    json node;
    node["prefab"] = link.asset;
    node["removed"] = RemovedToJson(link.removed);
    node["overrides"] = OverridesToJson(link.overrides);
    return node;
}

bool ParseNestedState(const std::string& text, PrefabLink& out) {
    try {
        const json node = json::parse(text);
        if (!node.is_object()) {
            return false;
        }
        out.asset = node.value("prefab", std::string());
        out.removed.clear();
        if (node.contains("removed") && node.at("removed").is_array()) {
            for (const json& id : node.at("removed")) {
                EntityId localId = kNullEntity;
                if (ReadId(id, localId) && localId != kNullEntity) {
                    out.removed.push_back(localId);
                }
            }
        }
        out.overrides.clear();
        if (node.contains("overrides") && node.at("overrides").is_array()) {
            for (const json& item : node.at("overrides")) {
                if (!item.is_object()) {
                    continue;
                }
                PrefabOverride over;
                if (!item.contains("localId") || !ReadId(item.at("localId"), over.localId)) {
                    continue;
                }
                over.path = item.value("path", std::string());
                if (over.path.empty()) {
                    continue;
                }
                over.removed = item.value("removed", false);
                if (!over.removed && item.contains("value")) {
                    over.valueJson = item.at("value").dump();
                }
                out.overrides.push_back(std::move(over));
            }
        }
        return !out.asset.empty();
    } catch (const json::exception&) {
        return false;
    }
}

bool OverrideValueIsExternal(const PrefabOverride& over) {
    if (over.removed || over.valueJson.empty()) {
        return false;
    }
    try {
        return ContainsExternal(json::parse(over.valueJson));
    } catch (const json::exception&) {
        return false;
    }
}

bool PatchPrefabFile(const std::filesystem::path& path, EntityId localId, const PrefabOverride& over) {
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes)) {
        Error("Could not open prefab {}", path.generic_string());
        return false;
    }
    json document;
    try {
        document = json::parse(bytes.begin(), bytes.end());
    } catch (const json::exception& ex) {
        Error("Could not parse prefab {}: {}", path.generic_string(), ex.what());
        return false;
    }
    if (!document.is_object() || !document.contains("entities") || !document.at("entities").is_array()) {
        Error("Prefab {} has no entities", path.generic_string());
        return false;
    }
    for (json& node : document["entities"]) {
        EntityId id = kNullEntity;
        if (!node.is_object() || !node.contains("id") || !ReadId(node.at("id"), id) || id != localId) {
            continue;
        }
        if (over.path == "$nested") {
            PrefabLink state;
            if (!ParseNestedState(over.valueJson, state)) {
                return false;
            }
            node["prefab"] = state.asset;
            if (state.removed.empty()) {
                node.erase("prefabRemoved");
            } else {
                node["prefabRemoved"] = RemovedToJson(state.removed);
            }
            if (state.overrides.empty()) {
                node.erase("prefabOverrides");
            } else {
                node["prefabOverrides"] = OverridesToJson(state.overrides);
            }
            return WriteTextFile(path, document);
        }
        if (!ApplyOverrideJson(node, over)) {
            return false;
        }
        return WriteTextFile(path, document);
    }
    Error("Prefab {} has no entity {}", path.generic_string(), localId);
    return false;
}

EntityId PrefabRoot(const Scene& scene, EntityId entity) {
    int guard = 0;
    while (entity != kNullEntity && guard < 64) {
        const Entity* found = scene.Find(entity);
        if (found == nullptr) {
            return kNullEntity;
        }
        if (!found->prefab.asset.empty()) {
            return found->id;
        }
        entity = found->parent;
        ++guard;
    }
    return kNullEntity;
}

EntityId OuterPrefabRoot(const Scene& scene, EntityId entity) {
    const EntityId nearest = PrefabRoot(scene, entity);
    if (nearest == kNullEntity) {
        return kNullEntity;
    }
    const Entity* found = scene.Find(nearest);
    if (found == nullptr || found->parent == kNullEntity) {
        return kNullEntity;
    }
    return PrefabRoot(scene, found->parent);
}

bool SavePrefab(
    Scene& scene,
    EntityId root,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    std::string_view assetId) {
    Entity* rootEntity = scene.Find(root);
    if (rootEntity == nullptr) {
        Error("Cannot save a prefab from a missing entity");
        return false;
    }
    const std::string storedAsset = assetId.empty() ? path.generic_string() : std::string(assetId);
    if (storedAsset.empty()) {
        Error("Cannot save a prefab without a path");
        return false;
    }

    CapturePrefabOverridesExcept(scene, root, assets);
    rootEntity = scene.Find(root);
    if (rootEntity == nullptr) {
        return false;
    }

    const bool relink = rootEntity->prefab.asset == storedAsset;
    const EntityId outer = OuterPrefabRoot(scene, root);
    const EntityId previousLocal = rootEntity->prefab.localId;
    const EntityId previousOuter = rootEntity->prefab.outerLocalId;

    std::vector<CollectedNode> nodes;
    CollectSaveNodes(scene, root, root, nodes);
    if (nodes.empty()) {
        Error("Cannot save an empty prefab");
        return false;
    }

    const std::string selfKey = CanonicalPrefabKey(path);
    for (const CollectedNode& node : nodes) {
        if (!node.nested) {
            continue;
        }
        const Entity* nested = scene.Find(node.sceneId);
        if (nested == nullptr) {
            continue;
        }
        const std::filesystem::path nestedPath = ResolvePrefabPath(nested->prefab.asset, assets);
        if (CanonicalPrefabKey(nestedPath) == selfKey) {
            Error("Prefab {} cannot contain itself", path.generic_string());
            return false;
        }
    }

    EntityId nextLocalId = 1;
    if (relink) {
        LoadedPrefab existing;
        if (LoadPrefabFile(path, assets, existing)) {
            nextLocalId = std::max<EntityId>(1, existing.nextLocalId);
        }
    }

    std::unordered_map<EntityId, EntityId> fileIds;
    std::unordered_set<EntityId> used;
    for (const CollectedNode& node : nodes) {
        const Entity* entity = scene.Find(node.sceneId);
        if (entity == nullptr) {
            continue;
        }
        EntityId id = kNullEntity;
        if (relink) {
            if (node.sceneId == root) {
                id = entity->prefab.localId;
            } else if (node.nested) {
                id = entity->prefab.outerLocalId;
            } else {
                id = entity->prefab.localId;
            }
        }
        if (id == kNullEntity || !used.insert(id).second) {
            id = nextLocalId++;
            used.insert(id);
        }
        nextLocalId = std::max(nextLocalId, id + 1);
        fileIds.emplace(node.sceneId, id);
    }

    std::unordered_map<EntityId, EntityId> sceneToFile;
    for (const auto& [sceneId, fileId] : fileIds) {
        sceneToFile.emplace(sceneId, fileId);
    }

    json entities = json::array();
    for (const CollectedNode& node : nodes) {
        const Entity* source = scene.Find(node.sceneId);
        if (source == nullptr || !fileIds.contains(node.sceneId)) {
            continue;
        }
        const EntityId fileId = fileIds.at(node.sceneId);
        EntityId parent = kNullEntity;
        if (node.sceneId != root) {
            const auto parentIt = fileIds.find(source->parent);
            if (parentIt != fileIds.end()) {
                parent = parentIt->second;
            }
        }
        if (node.nested) {
            json nested;
            nested["id"] = fileId;
            nested["parent"] = parent;
            nested["name"] = source->name;
            nested["prefab"] = source->prefab.asset;
            if (!source->prefab.removed.empty()) {
                nested["prefabRemoved"] = RemovedToJson(source->prefab.removed);
            }
            if (!source->prefab.overrides.empty()) {
                nested["prefabOverrides"] = OverridesToJson(source->prefab.overrides);
            }
            entities.push_back(std::move(nested));
            continue;
        }
        Entity local = *source;
        local.prefab = {};
        local.id = fileId;
        local.parent = parent;
        RemapEntityReferences(local, sceneToFile, true);
        entities.push_back(WriteEntity(local, assets));
    }

    json document;
    document["version"] = 2;
    document["root"] = fileIds[root];
    document["nextLocalId"] = nextLocalId;
    document["entities"] = std::move(entities);
    MigrateAssetIdsInJson(document, assets);
    if (!WriteTextFile(path, document)) {
        return false;
    }

    rootEntity = scene.Find(root);
    if (rootEntity == nullptr) {
        return false;
    }
    rootEntity->prefab.asset = storedAsset;
    rootEntity->prefab.localId = fileIds[root];
    rootEntity->prefab.overrides.clear();
    rootEntity->prefab.removed.clear();
    if (outer != kNullEntity) {
        rootEntity->prefab.outerLocalId = previousOuter != kNullEntity ? previousOuter : previousLocal;
    } else if (!relink) {
        rootEntity->prefab.outerLocalId = kNullEntity;
    }
    for (const CollectedNode& node : nodes) {
        if (node.sceneId == root) {
            continue;
        }
        Entity* entity = scene.Find(node.sceneId);
        if (entity == nullptr) {
            continue;
        }
        if (node.nested) {
            entity->prefab.outerLocalId = fileIds[node.sceneId];
            continue;
        }
        const EntityId localId = fileIds[node.sceneId];
        entity->prefab = {};
        entity->prefab.localId = localId;
    }

    SyncPrefabInstances(scene, assets);
    return true;
}

EntityId InstantiatePrefab(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec2& position,
    std::string_view assetId) {
    const std::string storedAsset = assetId.empty() ? path.generic_string() : std::string(assetId);
    if (storedAsset.empty()) {
        return kNullEntity;
    }
    const EntityId id = scene.CreateEntity("Entity");
    Entity* created = scene.Find(id);
    if (created == nullptr) {
        return kNullEntity;
    }
    created->prefab.asset = storedAsset;
    std::vector<std::string> visiting;
    if (!SyncPrefabRoot(scene, id, assets, visiting, nullptr)) {
        scene.DestroyEntity(id);
        return kNullEntity;
    }
    Entity* root = scene.Find(id);
    if (root != nullptr && root->transform) {
        root->transform->position = glm::vec3(position, 0.0f);
    }
    CapturePrefabRoot(scene, id, assets);
    return id;
}

}  // namespace hyko

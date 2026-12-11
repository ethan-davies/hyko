#include "hyko/DataAsset.h"

#include "hyko/AssetPack.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <system_error>

namespace hyko {
namespace {

using json = nlohmann::json;

json WriteFieldValue(const ScriptField& field) {
    json obj = json::object();
    obj["type"] = static_cast<int>(field.type);
    switch (field.type) {
        case ScriptFieldType::Bool:
            obj["value"] = field.boolean;
            break;
        case ScriptFieldType::Int:
            obj["value"] = field.integer;
            break;
        case ScriptFieldType::Float:
            obj["value"] = field.number;
            break;
        case ScriptFieldType::Vec2:
            obj["value"] = json::array({field.vec.x, field.vec.y});
            break;
        case ScriptFieldType::Vec3:
            obj["value"] = json::array({field.vec3.x, field.vec3.y, field.vec3.z});
            break;
        case ScriptFieldType::Color:
            obj["value"] = json::array({field.color.x, field.color.y, field.color.z, field.color.w});
            break;
        case ScriptFieldType::String:
            obj["value"] = field.text;
            break;
        case ScriptFieldType::Entity:
            obj["value"] = field.entity;
            break;
        case ScriptFieldType::Asset:
            obj["assetKind"] = field.assetKind;
            obj["value"] = field.text;
            break;
        case ScriptFieldType::Enum:
            obj["value"] = field.integer;
            if (!field.enumNames.empty()) {
                obj["enumNames"] = field.enumNames;
            }
            break;
        case ScriptFieldType::Vector: {
            obj["elementType"] = field.elementType;
            if (!field.enumNames.empty()) {
                obj["enumNames"] = field.enumNames;
            }
            json arr = json::array();
            for (const ScriptField& element : field.elements) {
                arr.push_back(WriteFieldValue(element));
            }
            obj["value"] = std::move(arr);
            break;
        }
    }
    return obj;
}

bool ReadFieldValue(const std::string& name, const json& obj, ScriptField& out) {
    if (!obj.is_object() || !obj.contains("type") || !obj["type"].is_number_integer()) {
        return false;
    }
    out = {};
    out.name = name;
    out.type = static_cast<ScriptFieldType>(obj["type"].get<int>());
    if (!obj.contains("value")) {
        return true;
    }
    const json& val = obj["value"];
    switch (out.type) {
        case ScriptFieldType::Bool:
            if (val.is_boolean()) out.boolean = val.get<bool>();
            break;
        case ScriptFieldType::Int:
            if (val.is_number_integer()) out.integer = val.get<int>();
            break;
        case ScriptFieldType::Float:
            if (val.is_number()) out.number = val.get<float>();
            break;
        case ScriptFieldType::Vec2:
            if (val.is_array() && val.size() >= 2) {
                out.vec = glm::vec2(val[0].get<float>(), val[1].get<float>());
            }
            break;
        case ScriptFieldType::Vec3:
            if (val.is_array() && val.size() >= 3) {
                out.vec3 = glm::vec3(val[0].get<float>(), val[1].get<float>(), val[2].get<float>());
            }
            break;
        case ScriptFieldType::Color:
            if (val.is_array() && val.size() >= 4) {
                out.color = glm::vec4(val[0].get<float>(), val[1].get<float>(), val[2].get<float>(), val[3].get<float>());
            }
            break;
        case ScriptFieldType::String:
            if (val.is_string()) out.text = val.get<std::string>();
            break;
        case ScriptFieldType::Entity:
            if (val.is_number_unsigned()) out.entity = val.get<EntityId>();
            break;
        case ScriptFieldType::Asset:
            if (obj.contains("assetKind") && obj["assetKind"].is_number_integer()) {
                out.assetKind = obj["assetKind"].get<int>();
            }
            if (val.is_string()) out.text = val.get<std::string>();
            break;
        case ScriptFieldType::Enum:
            if (val.is_number_integer()) out.integer = val.get<int>();
            if (obj.contains("enumNames") && obj["enumNames"].is_array()) {
                for (const json& item : obj["enumNames"]) {
                    if (item.is_string()) out.enumNames.push_back(item.get<std::string>());
                }
            }
            break;
        case ScriptFieldType::Vector:
            if (obj.contains("elementType") && obj["elementType"].is_number_integer()) {
                out.elementType = obj["elementType"].get<int>();
            }
            if (obj.contains("enumNames") && obj["enumNames"].is_array()) {
                for (const json& item : obj["enumNames"]) {
                    if (item.is_string()) out.enumNames.push_back(item.get<std::string>());
                }
            }
            if (val.is_array()) {
                for (const json& item : val) {
                    ScriptField element;
                    if (ReadFieldValue("", item, element)) {
                        out.elements.push_back(std::move(element));
                    }
                }
            }
            break;
    }
    return true;
}

}  // namespace

bool LoadDataAssetFile(const std::filesystem::path& path, DataAssetDocument& out) {
    if (path.empty()) {
        return false;
    }
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(path, bytes) || bytes.empty()) {
        return false;
    }
    json doc;
    try {
        doc = json::parse(bytes.begin(), bytes.end());
    } catch (const json::exception&) {
        return false;
    }
    if (!doc.is_object() || !doc.contains("type") || !doc["type"].is_string()) {
        return false;
    }
    out = {};
    if (doc.contains("version") && doc["version"].is_number_integer()) {
        out.version = doc["version"].get<int>();
    }
    out.type = doc["type"].get<std::string>();
    if (doc.contains("fields") && doc["fields"].is_object()) {
        for (auto it = doc["fields"].begin(); it != doc["fields"].end(); ++it) {
            ScriptField field;
            if (ReadFieldValue(it.key(), it.value(), field)) {
                out.fields.push_back(std::move(field));
            }
        }
    }
    return !out.type.empty();
}

bool SaveDataAssetFile(const std::filesystem::path& path, const DataAssetDocument& doc) {
    if (path.empty() || doc.type.empty()) {
        return false;
    }
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    json root = json::object();
    root["version"] = doc.version;
    root["type"] = doc.type;
    json fields = json::object();
    for (const ScriptField& field : doc.fields) {
        if (!field.name.empty()) {
            fields[field.name] = WriteFieldValue(field);
        }
    }
    root["fields"] = std::move(fields);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << root.dump(2) << '\n';
    return static_cast<bool>(out);
}

}  // namespace hyko

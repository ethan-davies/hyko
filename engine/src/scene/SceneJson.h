#pragma once

#include "hyko/SceneSerializer.h"

#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>

namespace hyko {

constexpr int kVersion = 3;
constexpr int kMinMapSize = 1;
constexpr int kMaxMapSize = 256;

using json = nlohmann::json;

inline json WriteVec2(const glm::vec2& value) {
    return json::array({value.x, value.y});
}

inline json WriteVec3(const glm::vec3& value) {
    return json::array({value.x, value.y, value.z});
}

inline json WriteQuat(const glm::quat& value) {
    return json::array({value.x, value.y, value.z, value.w});
}

inline json WriteVec4(const glm::vec4& value) {
    return json::array({value.x, value.y, value.z, value.w});
}

inline bool ReadFloat(const json& value, float& out) {
    if (!value.is_number()) {
        return false;
    }
    out = value.get<float>();
    return true;
}

inline bool ReadVec2(const json& value, glm::vec2& out) {
    if (!value.is_array() || value.size() < 2) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y)) {
        return false;
    }
    out = glm::vec2(x, y);
    return true;
}

inline bool ReadVec3(const json& value, glm::vec3& out, float missingZ) {
    if (!value.is_array() || value.size() < 2) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = missingZ;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y)) {
        return false;
    }
    if (value.size() >= 3 && !ReadFloat(value.at(2), z)) {
        return false;
    }
    out = glm::vec3(x, y, z);
    return true;
}

inline bool ReadQuat(const json& value, glm::quat& out) {
    if (value.is_number()) {
        float radians = 0.0f;
        if (!ReadFloat(value, radians)) {
            return false;
        }
        out = glm::angleAxis(radians, glm::vec3(0.0f, 0.0f, 1.0f));
        return true;
    }
    if (!value.is_array() || value.size() < 4) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y) || !ReadFloat(value.at(2), z) ||
        !ReadFloat(value.at(3), w)) {
        return false;
    }
    out = glm::quat(w, x, y, z);
    return true;
}

inline bool ReadVec4(const json& value, glm::vec4& out) {
    if (!value.is_array() || value.size() < 4) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y) || !ReadFloat(value.at(2), z) ||
        !ReadFloat(value.at(3), w)) {
        return false;
    }
    out = glm::vec4(x, y, z, w);
    return true;
}

inline bool ReadInt(const json& value, int& out) {
    if (!value.is_number_integer()) {
        return false;
    }
    out = value.get<int>();
    return true;
}

inline bool ReadId(const json& value, EntityId& out) {
    if (!value.is_number_integer() && !value.is_number_unsigned()) {
        return false;
    }
    if (value.is_number_integer() && value.get<std::int64_t>() < 0) {
        return false;
    }
    out = value.get<EntityId>();
    return true;
}

inline std::string ReadString(const json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null() || !object.at(key).is_string()) {
        return {};
    }
    return object.at(key).get<std::string>();
}

inline SpriteHandle ResolveSprite(const SceneAssetLookup& assets, const std::string& id, const std::string& entityName) {
    if (id.empty()) {
        return {};
    }
    const SpriteHandle sprite = assets.spriteFromId ? assets.spriteFromId(id) : SpriteHandle{};
    if (sprite.IsNull()) {
        Warn("Entity '{}' is missing sprite '{}'", entityName, id);
    }
    return sprite;
}

}  // namespace hyko

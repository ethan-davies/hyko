#pragma once

#include <glm/vec2.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace hyko {

class Progress {
public:
    static constexpr int kVersion = 1;

    using Value = std::variant<bool, int, float, glm::vec2, std::string>;

    void SetBool(std::string_view key, bool value);
    void SetInt(std::string_view key, int value);
    void SetFloat(std::string_view key, float value);
    void SetVec2(std::string_view key, glm::vec2 value);
    void SetString(std::string_view key, std::string_view value);

    bool GetBool(std::string_view key, bool fallback) const;
    int GetInt(std::string_view key, int fallback) const;
    float GetFloat(std::string_view key, float fallback) const;
    glm::vec2 GetVec2(std::string_view key, glm::vec2 fallback) const;
    std::string GetString(std::string_view key, std::string_view fallback) const;

    // Returns false and leaves existing values unchanged on any failure.
    // JSON for `.save.json` (default). Binary for `.save`.
    bool Load(const std::filesystem::path& path);
    bool Save(const std::filesystem::path& path) const;
    bool LoadBinary(const std::filesystem::path& path);
    bool SaveBinary(const std::filesystem::path& path) const;

private:
    std::unordered_map<std::string, Value> m_Values;
};

}  // namespace hyko


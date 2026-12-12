#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace hyko {

enum class CVarType {
    Bool,
    Int,
    Float,
    String,
};

using CVarValue = std::variant<bool, int, float, std::string>;

struct CVarInfo {
    std::string name;
    std::string description;
    CVarType type = CVarType::Bool;
    CVarValue value = false;
    CVarValue defaultValue = false;
};

struct CommandExecResult {
    bool ok = false;
    std::string output;
};

// Typed console variable and debug command registry.
// Shared between the editor console and dev builds of hyko_runtime.
class CVarRegistry {
public:
    using ChangeCallback = std::function<void(const CVarValue&)>;
    using CommandHandler = std::function<std::string(std::span<const std::string_view>)>;

    static CVarRegistry& Global();

    void RegisterBool(std::string name, bool defaultValue, std::string description = {}, ChangeCallback onChange = {});
    void RegisterInt(std::string name, int defaultValue, std::string description = {}, ChangeCallback onChange = {});
    void RegisterFloat(std::string name, float defaultValue, std::string description = {}, ChangeCallback onChange = {});
    void RegisterString(
        std::string name,
        std::string defaultValue,
        std::string description = {},
        ChangeCallback onChange = {});

    void RegisterCommand(std::string name, std::string description, CommandHandler handler);

    bool HasVar(std::string_view name) const;
    bool HasCommand(std::string_view name) const;

    std::optional<bool> GetBool(std::string_view name) const;
    std::optional<int> GetInt(std::string_view name) const;
    std::optional<float> GetFloat(std::string_view name) const;
    std::optional<std::string> GetString(std::string_view name) const;
    std::string GetAsString(std::string_view name) const;

    bool SetBool(std::string_view name, bool value);
    bool SetInt(std::string_view name, int value);
    bool SetFloat(std::string_view name, float value);
    bool SetString(std::string_view name, std::string value);
    bool SetFromString(std::string_view name, std::string_view valueStr, std::string* errorOut = nullptr);
    bool Reset(std::string_view name);

    CommandExecResult Execute(std::string_view line);
    std::vector<std::string> Complete(std::string_view prefix) const;

    std::vector<CVarInfo> ListVars() const;
    std::vector<std::pair<std::string, std::string>> ListCommands() const;

    static std::string FormatValue(const CVarValue& value);

private:
    struct VarEntry {
        CVarInfo info;
        ChangeCallback onChange;
    };

    struct CommandEntry {
        std::string name;
        std::string description;
        CommandHandler handler;
    };

    std::unordered_map<std::string, VarEntry> m_Vars;
    std::unordered_map<std::string, CommandEntry> m_Commands;
};

}  // namespace hyko

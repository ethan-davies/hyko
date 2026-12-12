#include "hyko/CVar.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <sstream>

namespace hyko {

namespace {

std::string ToLower(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::vector<std::string> Tokenize(std::string_view line) {
    std::vector<std::string> tokens;
    std::size_t i = 0;
    const std::size_t n = line.size();
    while (i < n) {
        while (i < n && std::isspace(static_cast<unsigned char>(line[i]))) {
            ++i;
        }
        if (i >= n) {
            break;
        }
        std::string token;
        if (line[i] == '"' || line[i] == '\'') {
            const char quote = line[i++];
            while (i < n && line[i] != quote) {
                if (line[i] == '\\' && i + 1 < n) {
                    ++i;
                }
                token.push_back(line[i++]);
            }
            if (i < n && line[i] == quote) {
                ++i;
            }
        } else {
            while (i < n && !std::isspace(static_cast<unsigned char>(line[i]))) {
                token.push_back(line[i++]);
            }
        }
        tokens.push_back(std::move(token));
    }
    return tokens;
}

bool ParseBool(std::string_view s, bool& out) {
    const std::string lower = ToLower(s);
    if (lower == "1" || lower == "true" || lower == "on" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "0" || lower == "false" || lower == "off" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

bool ParseInt(std::string_view s, int& out) {
    int value = 0;
    const auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (ec != std::errc{} || ptr != s.data() + s.size()) {
        return false;
    }
    out = value;
    return true;
}

bool ParseFloat(std::string_view s, float& out) {
    std::string copy(s);
    char* end = nullptr;
    const float value = std::strtof(copy.c_str(), &end);
    if (end == copy.c_str() || *end != '\0') {
        return false;
    }
    out = value;
    return true;
}

}  // namespace

CVarRegistry& CVarRegistry::Global() {
    static CVarRegistry instance;
    return instance;
}

std::string CVarRegistry::FormatValue(const CVarValue& value) {
    if (const auto* b = std::get_if<bool>(&value)) {
        return *b ? "true" : "false";
    }
    if (const auto* i = std::get_if<int>(&value)) {
        return std::to_string(*i);
    }
    if (const auto* f = std::get_if<float>(&value)) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.4g", static_cast<double>(*f));
        return buf;
    }
    if (const auto* s = std::get_if<std::string>(&value)) {
        return *s;
    }
    return {};
}

void CVarRegistry::RegisterBool(std::string name, bool defaultValue, std::string description, ChangeCallback onChange) {
    VarEntry entry;
    entry.info.name = name;
    entry.info.description = std::move(description);
    entry.info.type = CVarType::Bool;
    entry.info.value = defaultValue;
    entry.info.defaultValue = defaultValue;
    entry.onChange = std::move(onChange);
    m_Vars[std::move(name)] = std::move(entry);
}

void CVarRegistry::RegisterInt(std::string name, int defaultValue, std::string description, ChangeCallback onChange) {
    VarEntry entry;
    entry.info.name = name;
    entry.info.description = std::move(description);
    entry.info.type = CVarType::Int;
    entry.info.value = defaultValue;
    entry.info.defaultValue = defaultValue;
    entry.onChange = std::move(onChange);
    m_Vars[std::move(name)] = std::move(entry);
}

void CVarRegistry::RegisterFloat(std::string name, float defaultValue, std::string description, ChangeCallback onChange) {
    VarEntry entry;
    entry.info.name = name;
    entry.info.description = std::move(description);
    entry.info.type = CVarType::Float;
    entry.info.value = defaultValue;
    entry.info.defaultValue = defaultValue;
    entry.onChange = std::move(onChange);
    m_Vars[std::move(name)] = std::move(entry);
}

void CVarRegistry::RegisterString(
    std::string name,
    std::string defaultValue,
    std::string description,
    ChangeCallback onChange) {
    VarEntry entry;
    entry.info.name = name;
    entry.info.description = std::move(description);
    entry.info.type = CVarType::String;
    entry.info.value = defaultValue;
    entry.info.defaultValue = std::move(defaultValue);
    entry.onChange = std::move(onChange);
    m_Vars[std::move(name)] = std::move(entry);
}

void CVarRegistry::RegisterCommand(std::string name, std::string description, CommandHandler handler) {
    CommandEntry entry;
    entry.name = name;
    entry.description = std::move(description);
    entry.handler = std::move(handler);
    m_Commands[std::move(name)] = std::move(entry);
}

bool CVarRegistry::HasVar(std::string_view name) const {
    return m_Vars.contains(std::string(name));
}

bool CVarRegistry::HasCommand(std::string_view name) const {
    return m_Commands.contains(std::string(name));
}

std::optional<bool> CVarRegistry::GetBool(std::string_view name) const {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::Bool) {
        return std::nullopt;
    }
    return std::get<bool>(it->second.info.value);
}

std::optional<int> CVarRegistry::GetInt(std::string_view name) const {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::Int) {
        return std::nullopt;
    }
    return std::get<int>(it->second.info.value);
}

std::optional<float> CVarRegistry::GetFloat(std::string_view name) const {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::Float) {
        return std::nullopt;
    }
    return std::get<float>(it->second.info.value);
}

std::optional<std::string> CVarRegistry::GetString(std::string_view name) const {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::String) {
        return std::nullopt;
    }
    return std::get<std::string>(it->second.info.value);
}

std::string CVarRegistry::GetAsString(std::string_view name) const {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end()) {
        return {};
    }
    return FormatValue(it->second.info.value);
}

bool CVarRegistry::SetBool(std::string_view name, bool value) {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::Bool) {
        return false;
    }
    it->second.info.value = value;
    if (it->second.onChange) {
        it->second.onChange(it->second.info.value);
    }
    return true;
}

bool CVarRegistry::SetInt(std::string_view name, int value) {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::Int) {
        return false;
    }
    it->second.info.value = value;
    if (it->second.onChange) {
        it->second.onChange(it->second.info.value);
    }
    return true;
}

bool CVarRegistry::SetFloat(std::string_view name, float value) {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::Float) {
        return false;
    }
    it->second.info.value = value;
    if (it->second.onChange) {
        it->second.onChange(it->second.info.value);
    }
    return true;
}

bool CVarRegistry::SetString(std::string_view name, std::string value) {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end() || it->second.info.type != CVarType::String) {
        return false;
    }
    it->second.info.value = std::move(value);
    if (it->second.onChange) {
        it->second.onChange(it->second.info.value);
    }
    return true;
}

bool CVarRegistry::SetFromString(std::string_view name, std::string_view valueStr, std::string* errorOut) {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end()) {
        if (errorOut != nullptr) {
            *errorOut = "Unknown CVar: " + std::string(name);
        }
        return false;
    }
    switch (it->second.info.type) {
    case CVarType::Bool: {
        bool b = false;
        if (!ParseBool(valueStr, b)) {
            if (errorOut != nullptr) {
                *errorOut = "Expected bool (true/false/1/0) for " + std::string(name);
            }
            return false;
        }
        return SetBool(name, b);
    }
    case CVarType::Int: {
        int i = 0;
        if (!ParseInt(valueStr, i)) {
            if (errorOut != nullptr) {
                *errorOut = "Expected integer for " + std::string(name);
            }
            return false;
        }
        return SetInt(name, i);
    }
    case CVarType::Float: {
        float f = 0.0f;
        if (!ParseFloat(valueStr, f)) {
            if (errorOut != nullptr) {
                *errorOut = "Expected float for " + std::string(name);
            }
            return false;
        }
        return SetFloat(name, f);
    }
    case CVarType::String:
        return SetString(name, std::string(valueStr));
    }
    return false;
}

bool CVarRegistry::Reset(std::string_view name) {
    const auto it = m_Vars.find(std::string(name));
    if (it == m_Vars.end()) {
        return false;
    }
    it->second.info.value = it->second.info.defaultValue;
    if (it->second.onChange) {
        it->second.onChange(it->second.info.value);
    }
    return true;
}

CommandExecResult CVarRegistry::Execute(std::string_view line) {
    const std::vector<std::string> tokens = Tokenize(line);
    if (tokens.empty()) {
        return {true, {}};
    }
    const std::string& head = tokens[0];
    if (const auto cmdIt = m_Commands.find(head); cmdIt != m_Commands.end()) {
        std::vector<std::string_view> args;
        args.reserve(tokens.size() - 1);
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            args.emplace_back(tokens[i]);
        }
        if (cmdIt->second.handler) {
            return {true, cmdIt->second.handler(args)};
        }
        return {true, {}};
    }
    if (const auto varIt = m_Vars.find(head); varIt != m_Vars.end()) {
        if (tokens.size() == 1) {
            std::string out = head + " = " + FormatValue(varIt->second.info.value);
            if (!varIt->second.info.description.empty()) {
                out += "  (" + varIt->second.info.description + ")";
            }
            return {true, std::move(out)};
        }
        if (tokens.size() == 2 && tokens[1] == "reset") {
            Reset(head);
            return {true, head + " = " + FormatValue(varIt->second.info.value) + " (reset)"};
        }
        std::string err;
        if (!SetFromString(head, tokens[1], &err)) {
            return {false, std::move(err)};
        }
        return {true, head + " = " + FormatValue(varIt->second.info.value)};
    }
    return {false, "Unknown command or CVar: " + head + " (type 'help' for a list)"};
}

std::vector<std::string> CVarRegistry::Complete(std::string_view prefix) const {
    const std::string lowerPrefix = ToLower(prefix);
    std::vector<std::string> matches;
    for (const auto& [name, _] : m_Vars) {
        if (ToLower(name).starts_with(lowerPrefix)) {
            matches.push_back(name);
        }
    }
    for (const auto& [name, _] : m_Commands) {
        if (ToLower(name).starts_with(lowerPrefix)) {
            matches.push_back(name);
        }
    }
    std::sort(matches.begin(), matches.end());
    matches.erase(std::unique(matches.begin(), matches.end()), matches.end());
    return matches;
}

std::vector<CVarInfo> CVarRegistry::ListVars() const {
    std::vector<CVarInfo> out;
    out.reserve(m_Vars.size());
    for (const auto& [_, entry] : m_Vars) {
        out.push_back(entry.info);
    }
    std::sort(out.begin(), out.end(), [](const CVarInfo& a, const CVarInfo& b) { return a.name < b.name; });
    return out;
}

std::vector<std::pair<std::string, std::string>> CVarRegistry::ListCommands() const {
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(m_Commands.size());
    for (const auto& [_, entry] : m_Commands) {
        out.emplace_back(entry.name, entry.description);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

}  // namespace hyko

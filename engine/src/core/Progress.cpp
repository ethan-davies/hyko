#include "hyko/Progress.h"

#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

namespace hyko {

namespace {
using json = nlohmann::json;

json WriteVec2(const glm::vec2& value) {
    return json::array({value.x, value.y});
}

bool ReadVec2(const json& node, glm::vec2& out) {
    if (!node.is_array() || node.size() < 2) {
        return false;
    }
    if (!node.at(0).is_number() || !node.at(1).is_number()) {
        return false;
    }
    out = glm::vec2(node.at(0).get<float>(), node.at(1).get<float>());
    return true;
}

bool ReadValue(const json& node, Progress::Value& out) {
    if (!node.is_object()) {
        return false;
    }
    if (!node.contains("type") || !node.at("type").is_string()) {
        return false;
    }
    const std::string type = node.at("type").get<std::string>();
    if (!node.contains("value")) {
        return false;
    }
    const json& value = node.at("value");

    if (type == "bool" && value.is_boolean()) {
        out = value.get<bool>();
        return true;
    }
    if (type == "int" && value.is_number_integer()) {
        out = value.get<int>();
        return true;
    }
    if (type == "float" && value.is_number()) {
        out = value.get<float>();
        return true;
    }
    if (type == "vec2") {
        glm::vec2 vec;
        if (ReadVec2(value, vec)) {
            out = vec;
            return true;
        }
        return false;
    }
    if (type == "string" && value.is_string()) {
        out = value.get<std::string>();
        return true;
    }
    return false;
}

json WriteValue(const Progress::Value& value) {
    struct Visitor {
        json operator()(bool v) const {
            return json{{"type", "bool"}, {"value", v}};
        }
        json operator()(int v) const {
            return json{{"type", "int"}, {"value", v}};
        }
        json operator()(float v) const {
            return json{{"type", "float"}, {"value", v}};
        }
        json operator()(const glm::vec2& v) const {
            return json{{"type", "vec2"}, {"value", WriteVec2(v)}};
        }
        json operator()(const std::string& v) const {
            return json{{"type", "string"}, {"value", v}};
        }
    };
    return std::visit(Visitor{}, value);
}
}  // namespace

void Progress::SetBool(std::string_view key, bool value) {
    m_Values[std::string(key)] = value;
}

void Progress::SetInt(std::string_view key, int value) {
    m_Values[std::string(key)] = value;
}

void Progress::SetFloat(std::string_view key, float value) {
    m_Values[std::string(key)] = value;
}

void Progress::SetVec2(std::string_view key, glm::vec2 value) {
    m_Values[std::string(key)] = value;
}

void Progress::SetString(std::string_view key, std::string_view value) {
    m_Values[std::string(key)] = std::string(value);
}

bool Progress::GetBool(std::string_view key, bool fallback) const {
    const auto it = m_Values.find(std::string(key));
    if (it == m_Values.end()) {
        return fallback;
    }
    if (const auto* value = std::get_if<bool>(&it->second)) {
        return *value;
    }
    return fallback;
}

int Progress::GetInt(std::string_view key, int fallback) const {
    const auto it = m_Values.find(std::string(key));
    if (it == m_Values.end()) {
        return fallback;
    }
    if (const auto* value = std::get_if<int>(&it->second)) {
        return *value;
    }
    return fallback;
}

float Progress::GetFloat(std::string_view key, float fallback) const {
    const auto it = m_Values.find(std::string(key));
    if (it == m_Values.end()) {
        return fallback;
    }
    if (const auto* value = std::get_if<float>(&it->second)) {
        return *value;
    }
    return fallback;
}

glm::vec2 Progress::GetVec2(std::string_view key, glm::vec2 fallback) const {
    const auto it = m_Values.find(std::string(key));
    if (it == m_Values.end()) {
        return fallback;
    }
    if (const auto* value = std::get_if<glm::vec2>(&it->second)) {
        return *value;
    }
    return fallback;
}

std::string Progress::GetString(std::string_view key, std::string_view fallback) const {
    const auto it = m_Values.find(std::string(key));
    if (it == m_Values.end()) {
        return std::string(fallback);
    }
    if (const auto* value = std::get_if<std::string>(&it->second)) {
        return *value;
    }
    return std::string(fallback);
}

bool Progress::Load(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }

    json doc;
    try {
        doc = json::parse(in);
    } catch (const json::exception& ex) {
        Error("Could not parse save {}: {}", path.generic_string(), ex.what());
        return false;
    }

    if (!doc.is_object() || !doc.contains("version") || !doc.at("version").is_number_integer()) {
        Error("Save {} is missing a version field", path.generic_string());
        return false;
    }

    const int version = doc.at("version").get<int>();
    if (version != kVersion) {
        Error("Save {} uses an unsupported version {}", path.generic_string(), version);
        return false;
    }

    std::unordered_map<std::string, Value> next;

    if (doc.contains("values") && doc.at("values").is_object()) {
        for (auto it = doc.at("values").begin(); it != doc.at("values").end(); ++it) {
            const std::string key = it.key();
            Value value;
            if (ReadValue(it.value(), value)) {
                next.emplace(key, std::move(value));
            }
        }
    }

    m_Values = std::move(next);
    return true;
}

bool Progress::Save(const std::filesystem::path& path) const {
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            Error("Could not create {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }

    json doc;
    doc["version"] = kVersion;
    json values = json::object();
    for (const auto& [key, value] : m_Values) {
        values[key] = WriteValue(value);
    }
    doc["values"] = std::move(values);

    const std::filesystem::path temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            Error("Could not write save {}", path.generic_string());
            return false;
        }
        out << doc.dump(2) << '\n';
        if (!out) {
            Error("Could not write save {}", path.generic_string());
            std::filesystem::remove(temp, error);
            return false;
        }
    }
    std::filesystem::rename(temp, path, error);
    if (error) {
        Error("Could not finalize save {}: {}", path.generic_string(), error.message());
        std::filesystem::remove(temp, error);
        return false;
    }
    return true;
}

namespace {
constexpr char kBinaryMagic[4] = {'H', 'K', 'S', 'V'};

template <typename T>
void WritePod(std::ostream& out, const T& value) {
    out.write(reinterpret_cast<const char*>(&value), static_cast<std::streamsize>(sizeof(T)));
}

template <typename T>
bool ReadPod(std::istream& in, T& value) {
    in.read(reinterpret_cast<char*>(&value), static_cast<std::streamsize>(sizeof(T)));
    return static_cast<bool>(in);
}

void WriteString(std::ostream& out, const std::string& value) {
    const std::uint32_t size = static_cast<std::uint32_t>(value.size());
    WritePod(out, size);
    if (size > 0) {
        out.write(value.data(), static_cast<std::streamsize>(size));
    }
}

bool ReadString(std::istream& in, std::string& value) {
    std::uint32_t size = 0;
    if (!ReadPod(in, size) || size > 16u * 1024u * 1024u) {
        return false;
    }
    value.assign(static_cast<std::size_t>(size), '\0');
    if (size > 0) {
        in.read(value.data(), static_cast<std::streamsize>(size));
        if (!in) {
            return false;
        }
    }
    return true;
}
}  // namespace

bool Progress::SaveBinary(const std::filesystem::path& path) const {
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            Error("Could not create {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }

    const std::filesystem::path temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            Error("Could not write binary save {}", path.generic_string());
            return false;
        }
        out.write(kBinaryMagic, 4);
        const std::int32_t version = kVersion;
        WritePod(out, version);
        const std::uint32_t count = static_cast<std::uint32_t>(m_Values.size());
        WritePod(out, count);
        for (const auto& [key, value] : m_Values) {
            WriteString(out, key);
            struct Visitor {
                std::ostream& out;
                void operator()(bool v) const {
                    const std::uint8_t type = 1;
                    WritePod(out, type);
                    const std::uint8_t raw = v ? 1 : 0;
                    WritePod(out, raw);
                }
                void operator()(int v) const {
                    const std::uint8_t type = 2;
                    WritePod(out, type);
                    WritePod(out, v);
                }
                void operator()(float v) const {
                    const std::uint8_t type = 3;
                    WritePod(out, type);
                    WritePod(out, v);
                }
                void operator()(const glm::vec2& v) const {
                    const std::uint8_t type = 4;
                    WritePod(out, type);
                    WritePod(out, v.x);
                    WritePod(out, v.y);
                }
                void operator()(const std::string& v) const {
                    const std::uint8_t type = 5;
                    WritePod(out, type);
                    WriteString(out, v);
                }
            };
            std::visit(Visitor{out}, value);
        }
        if (!out) {
            Error("Could not write binary save {}", path.generic_string());
            std::filesystem::remove(temp, error);
            return false;
        }
    }
    std::filesystem::rename(temp, path, error);
    if (error) {
        Error("Could not finalize binary save {}: {}", path.generic_string(), error.message());
        std::filesystem::remove(temp, error);
        return false;
    }
    return true;
}

bool Progress::LoadBinary(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }

    char magic[4] = {};
    in.read(magic, 4);
    if (!in || std::memcmp(magic, kBinaryMagic, 4) != 0) {
        Error("Binary save {} has a bad header", path.generic_string());
        return false;
    }
    std::int32_t version = 0;
    if (!ReadPod(in, version) || version != kVersion) {
        Error("Binary save {} uses an unsupported version {}", path.generic_string(), version);
        return false;
    }
    std::uint32_t count = 0;
    if (!ReadPod(in, count)) {
        return false;
    }

    std::unordered_map<std::string, Value> next;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string key;
        if (!ReadString(in, key)) {
            return false;
        }
        std::uint8_t type = 0;
        if (!ReadPod(in, type)) {
            return false;
        }
        Value value;
        switch (type) {
        case 1: {
            std::uint8_t raw = 0;
            if (!ReadPod(in, raw)) {
                return false;
            }
            value = raw != 0;
            break;
        }
        case 2: {
            int raw = 0;
            if (!ReadPod(in, raw)) {
                return false;
            }
            value = raw;
            break;
        }
        case 3: {
            float raw = 0.0f;
            if (!ReadPod(in, raw)) {
                return false;
            }
            value = raw;
            break;
        }
        case 4: {
            float x = 0.0f;
            float y = 0.0f;
            if (!ReadPod(in, x) || !ReadPod(in, y)) {
                return false;
            }
            value = glm::vec2(x, y);
            break;
        }
        case 5: {
            std::string raw;
            if (!ReadString(in, raw)) {
                return false;
            }
            value = std::move(raw);
            break;
        }
        default:
            Error("Binary save {} has an unknown value type", path.generic_string());
            return false;
        }
        next.emplace(std::move(key), std::move(value));
    }

    m_Values = std::move(next);
    return true;
}

}  // namespace hyko


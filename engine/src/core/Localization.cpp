#include "hyko/Localization.h"

#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace hyko {

namespace {
using json = nlohmann::json;

std::string ExtensionLower(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext;
}

std::vector<std::string> SplitCsvLine(const std::string& line) {
    std::vector<std::string> cells;
    std::string cell;
    bool inQuotes = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cell.push_back('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                cell.push_back(c);
            }
        } else if (c == '"') {
            inQuotes = true;
        } else if (c == ',') {
            cells.push_back(cell);
            cell.clear();
        } else {
            cell.push_back(c);
        }
    }
    cells.push_back(cell);
    return cells;
}
}  // namespace

bool Localization::Load(const std::filesystem::path& path) {
    const std::string ext = ExtensionLower(path);
    if (ext == ".csv") {
        return LoadCsv(path);
    }
    return LoadJson(path);
}

void Localization::Clear() {
    m_DefaultLanguage = "en";
    m_Language = "en";
    m_Languages.clear();
    m_Strings.clear();
}

bool Localization::LoadJson(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        Error("Could not read localization {}", path.generic_string());
        return false;
    }

    json doc;
    try {
        doc = json::parse(in);
    } catch (const json::exception& ex) {
        Error("Could not parse localization {}: {}", path.generic_string(), ex.what());
        return false;
    }
    if (!doc.is_object()) {
        Error("Localization {} is not an object", path.generic_string());
        return false;
    }

    Clear();
    if (doc.contains("version") && doc.at("version").is_number_integer()) {
        const int version = doc.at("version").get<int>();
        if (version != kVersion) {
            Error("Localization {} uses unsupported version {}", path.generic_string(), version);
            return false;
        }
    }
    if (doc.contains("defaultLanguage") && doc.at("defaultLanguage").is_string()) {
        m_DefaultLanguage = doc.at("defaultLanguage").get<std::string>();
        m_Language = m_DefaultLanguage;
    }

    if (!doc.contains("strings") || !doc.at("strings").is_object()) {
        Error("Localization {} is missing strings", path.generic_string());
        return false;
    }

    for (auto it = doc.at("strings").begin(); it != doc.at("strings").end(); ++it) {
        if (!it.value().is_object()) {
            continue;
        }
        std::unordered_map<std::string, std::string> translations;
        for (auto lang = it.value().begin(); lang != it.value().end(); ++lang) {
            if (!lang.value().is_string()) {
                continue;
            }
            translations[lang.key()] = lang.value().get<std::string>();
            if (std::find(m_Languages.begin(), m_Languages.end(), lang.key()) == m_Languages.end()) {
                m_Languages.push_back(lang.key());
            }
        }
        m_Strings[it.key()] = std::move(translations);
    }

    if (std::find(m_Languages.begin(), m_Languages.end(), m_DefaultLanguage) == m_Languages.end() &&
        !m_Languages.empty()) {
        m_DefaultLanguage = m_Languages.front();
        m_Language = m_DefaultLanguage;
    }
    return true;
}

bool Localization::LoadCsv(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        Error("Could not read localization {}", path.generic_string());
        return false;
    }

    std::string headerLine;
    if (!std::getline(in, headerLine)) {
        Error("Localization {} is empty", path.generic_string());
        return false;
    }
    if (!headerLine.empty() && headerLine.back() == '\r') {
        headerLine.pop_back();
    }
    const std::vector<std::string> header = SplitCsvLine(headerLine);
    if (header.size() < 2 || header[0] != "id") {
        Error("Localization {} CSV must start with id,<lang>...", path.generic_string());
        return false;
    }

    Clear();
    for (std::size_t i = 1; i < header.size(); ++i) {
        m_Languages.push_back(header[i]);
    }
    if (!m_Languages.empty()) {
        m_DefaultLanguage = m_Languages.front();
        m_Language = m_DefaultLanguage;
    }

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::vector<std::string> cells = SplitCsvLine(line);
        if (cells.empty() || cells[0].empty()) {
            continue;
        }
        std::unordered_map<std::string, std::string> translations;
        for (std::size_t i = 1; i < header.size() && i < cells.size(); ++i) {
            translations[header[i]] = cells[i];
        }
        m_Strings[cells[0]] = std::move(translations);
    }
    return true;
}

bool Localization::SetLanguage(std::string_view language) {
    if (language.empty()) {
        return false;
    }
    const std::string next(language);
    if (std::find(m_Languages.begin(), m_Languages.end(), next) == m_Languages.end() && !m_Languages.empty()) {
        return false;
    }
    m_Language = next;
    return true;
}

bool Localization::Has(std::string_view id) const {
    return m_Strings.find(std::string(id)) != m_Strings.end();
}

std::string Localization::Get(std::string_view id, std::string_view fallback) const {
    const auto it = m_Strings.find(std::string(id));
    if (it == m_Strings.end()) {
        return std::string(fallback);
    }
    const auto lang = it->second.find(m_Language);
    if (lang != it->second.end()) {
        return lang->second;
    }
    const auto def = it->second.find(m_DefaultLanguage);
    if (def != it->second.end()) {
        return def->second;
    }
    if (!it->second.empty()) {
        return it->second.begin()->second;
    }
    return std::string(fallback);
}

bool Localization::SavePreference(const std::filesystem::path& path) const {
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return false;
        }
    }
    json doc = {{"language", m_Language}};
    const std::filesystem::path temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return false;
        }
        out << doc.dump(2) << '\n';
        if (!out) {
            return false;
        }
    }
    std::filesystem::rename(temp, path, error);
    if (error) {
        std::filesystem::remove(temp, error);
        return false;
    }
    return true;
}

bool Localization::LoadPreference(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    json doc;
    try {
        doc = json::parse(in);
    } catch (const json::exception&) {
        return false;
    }
    if (!doc.is_object() || !doc.contains("language") || !doc.at("language").is_string()) {
        return false;
    }
    return SetLanguage(doc.at("language").get<std::string>());
}

}  // namespace hyko

#include "EditorConfig.h"

#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <string>

namespace {

using json = nlohmann::json;

std::filesystem::path Canonical(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    if (error) {
        return path.lexically_normal();
    }
    return canonical;
}

std::filesystem::path ConfigDirectory() {
#if defined(_WIN32)
    if (const char* appData = std::getenv("APPDATA"); appData != nullptr && appData[0] != '\0') {
        return std::filesystem::path(appData) / "Hyko";
    }
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        return std::filesystem::path(home) / "Library" / "Application Support" / "Hyko";
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "Hyko";
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        return std::filesystem::path(home) / ".config" / "Hyko";
    }
#endif
    return {};
}

}  // namespace

std::filesystem::path EditorConfig::ConfigPath() {
    const std::filesystem::path dir = ConfigDirectory();
    if (!dir.empty()) {
        return dir / "editor-config.json";
    }
    return "editor-config.json";
}

void EditorConfig::Load() {
    m_LastProject.clear();
    m_RecentScenes.clear();

    const std::filesystem::path path = ConfigPath();
    std::ifstream in(path);
    if (!in) {
        return;
    }

    json document;
    try {
        document = json::parse(in);
    } catch (const json::exception& ex) {
        hyko::Warn("Could not read {}: {}", path.generic_string(), ex.what());
        return;
    }
    if (!document.is_object()) {
        return;
    }

    if (document.contains("lastProject") && document["lastProject"].is_string()) {
        const std::string stored = document["lastProject"].get<std::string>();
        if (!stored.empty()) {
            m_LastProject = std::filesystem::path(stored);
        }
    }

    if (document.contains("recentScenes") && document["recentScenes"].is_array()) {
        for (const json& entry : document["recentScenes"]) {
            if (!entry.is_string()) {
                continue;
            }
            const std::string stored = entry.get<std::string>();
            if (stored.empty()) {
                continue;
            }
            m_RecentScenes.emplace_back(stored);
            if (m_RecentScenes.size() == static_cast<std::size_t>(kMaxRecentScenes)) {
                break;
            }
        }
    }
}

bool EditorConfig::Save() const {
    const std::filesystem::path path = ConfigPath();
    if (path.has_parent_path()) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            hyko::Error("Could not create config directory {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }

    json recent = json::array();
    for (const std::filesystem::path& scene : m_RecentScenes) {
        if (!scene.empty()) {
            recent.push_back(scene.generic_string());
        }
    }

    json document = {
        {"lastProject", m_LastProject.empty() ? std::string() : m_LastProject.generic_string()},
        {"recentScenes", std::move(recent)},
    };

    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        hyko::Error("Could not write {}", path.generic_string());
        return false;
    }
    out << document.dump(2) << '\n';
    if (!out) {
        hyko::Error("Could not write {}", path.generic_string());
        return false;
    }
    return true;
}

void EditorConfig::SetLastProject(const std::filesystem::path& projectRoot) {
    if (projectRoot.empty()) {
        return;
    }
    m_LastProject = Canonical(projectRoot);
    Save();
}

void EditorConfig::RememberScene(const std::filesystem::path& scenePath) {
    if (scenePath.empty()) {
        return;
    }
    const std::filesystem::path stored = Canonical(scenePath);
    const std::string key = stored.generic_string();
    std::erase_if(m_RecentScenes, [&](const std::filesystem::path& recent) {
        return recent.generic_string() == key;
    });
    m_RecentScenes.insert(m_RecentScenes.begin(), stored);
    if (static_cast<int>(m_RecentScenes.size()) > kMaxRecentScenes) {
        m_RecentScenes.resize(static_cast<std::size_t>(kMaxRecentScenes));
    }
    Save();
}

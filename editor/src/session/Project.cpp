#include "session/Project.h"

#include "hyko/AssetPath.h"
#include "hyko/Log.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec4.hpp>

#include <nlohmann/json.hpp>

#include <cctype>
#include <fstream>
#include <string_view>

namespace {

constexpr const char* kProjectFile = "hyko.project";

using json = nlohmann::json;

std::filesystem::path Canonical(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    if (error) {
        return path.lexically_normal();
    }
    return canonical;
}

bool EscapesRoot(const std::filesystem::path& relative) {
    for (const std::filesystem::path& part : relative) {
        if (part == "..") {
            return true;
        }
    }
    return false;
}

std::string StoredScene(const std::filesystem::path& root, const std::filesystem::path& scene) {
    if (scene.empty()) {
        return {};
    }
    std::error_code error;
    const std::filesystem::path relative = std::filesystem::relative(scene, root, error);
    if (!error && !relative.empty() && !EscapesRoot(relative)) {
        return relative.generic_string();
    }
    return scene.generic_string();
}

std::filesystem::path ResolveStored(const std::filesystem::path& root, const std::string& stored) {
    if (stored.empty()) {
        return {};
    }
    const std::filesystem::path file(stored);
    if (file.is_absolute()) {
        return file;
    }
    return root / file;
}

bool SceneHas3DMarkers(const std::filesystem::path& scenePath) {
    if (scenePath.empty()) {
        return false;
    }
    std::ifstream in(scenePath);
    if (!in) {
        return false;
    }
    json doc;
    try {
        doc = json::parse(in);
    } catch (const json::exception&) {
        return false;
    }
    if (!doc.is_object() || !doc.contains("entities") || !doc["entities"].is_array()) {
        return false;
    }
    constexpr const char* k3DKeys[] = {
        "mesh",
        "light3D",
        "skybox",
        "camera3D",
        "rigidbody3D",
        "boxCollider3D",
        "sphereCollider3D",
        "capsuleCollider3D",
        "convexHullCollider3D",
        "meshCollider3D",
        "character3D",
    };
    for (const json& entity : doc["entities"]) {
        if (!entity.is_object()) {
            continue;
        }
        if (entity.contains("camera") && entity["camera"].is_object()) {
            const json& cam = entity["camera"];
            if (cam.contains("projection") && cam["projection"].is_string() &&
                cam["projection"].get<std::string>() == "perspective") {
                return true;
            }
        }
        for (const char* key : k3DKeys) {
            if (entity.contains(key)) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

std::string Project::NormalizeName(std::string name) {
    auto space = [](unsigned char character) {
        return std::isspace(character) != 0;
    };
    while (!name.empty() && space(static_cast<unsigned char>(name.front()))) {
        name.erase(name.begin());
    }
    while (!name.empty() && space(static_cast<unsigned char>(name.back()))) {
        name.pop_back();
    }
    return name;
}

bool Project::ValidName(const std::string& name) {
    if (name.empty() || name == "." || name == "..") {
        return false;
    }
    if (name.back() == '.' || name.back() == ' ') {
        return false;
    }
    constexpr std::string_view invalid = "<>:\"/\\|?*";
    for (unsigned char character : name) {
        if (character < 32 || invalid.find(static_cast<char>(character)) != std::string_view::npos) {
            return false;
        }
    }
    return true;
}

std::filesystem::path Project::Assets() const {
    return m_Root / "assets";
}

std::filesystem::path Project::Sprites() const {
    return Assets() / "sprites";
}

std::filesystem::path Project::Models() const {
    return Assets() / "models";
}

std::filesystem::path Project::Scenes() const {
    return m_Root / "scenes";
}

bool Project::EnsureScripts() const {
    const std::filesystem::path source(HYKO_SCRIPT_TEMPLATE);
    const std::filesystem::path dest = m_Root / "scripts";
    std::error_code error;
    if (!std::filesystem::is_directory(source, error) || error) {
        hyko::Error("Script template {} is missing", source.generic_string());
        return false;
    }
    for (std::filesystem::recursive_directory_iterator it(source, error), end; !error && it != end; it.increment(error)) {
        const std::filesystem::path relative = std::filesystem::relative(it->path(), source, error);
        if (error) {
            hyko::Error("Could not read the script template");
            return false;
        }
        const std::filesystem::path target = dest / relative;
        if (it->is_directory()) {
            std::filesystem::create_directories(target, error);
        } else if (!std::filesystem::exists(target)) {
            std::filesystem::create_directories(target.parent_path(), error);
            std::filesystem::copy_file(it->path(), target, error);
        }
        if (error) {
            hyko::Error("Could not write {}: {}", target.generic_string(), error.message());
            return false;
        }
        error.clear();
    }
    if (error || !std::filesystem::exists(dest / "CMakeLists.txt")) {
        hyko::Error("Could not create scripts for {}", m_Root.generic_string());
        return false;
    }
    return true;
}

bool Project::EnsureLayout(const std::filesystem::path& root) {
    const std::filesystem::path folders[] = {
        root / "assets" / "sprites",
        root / "assets" / "models",
        root / "assets" / "textures",
        root / "assets" / "sounds",
        root / "assets" / "prefabs",
        root / "scenes",
    };
    for (const std::filesystem::path& folder : folders) {
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        if (error) {
            hyko::Error("Could not create {}: {}", folder.generic_string(), error.message());
            return false;
        }
    }
    return true;
}

std::optional<Project> Project::Create(
    const std::filesystem::path& directory,
    const std::string& name,
    ProjectMode mode) {
    const std::string projectName = NormalizeName(name);
    if (!ValidName(projectName)) {
        hyko::Error("Project name '{}' is not valid", projectName);
        return std::nullopt;
    }
    std::error_code error;
    if (directory.empty() || !std::filesystem::is_directory(directory, error) || error) {
        hyko::Error("Choose a folder to create the project in");
        return std::nullopt;
    }

    const std::filesystem::path root = Canonical(directory);
    const std::filesystem::path marker = root / kProjectFile;
    if (std::filesystem::exists(marker, error) && !error) {
        hyko::Error("A project already exists at {}", root.generic_string());
        return std::nullopt;
    }
    if (!std::filesystem::is_empty(root, error) && !error) {
        hyko::Error("Folder {} is not empty", root.generic_string());
        return std::nullopt;
    }

    if (!EnsureLayout(root)) {
        return std::nullopt;
    }

    Project layout;
    layout.m_Root = root;
    if (!layout.EnsureScripts()) {
        return std::nullopt;
    }

    const std::filesystem::path inputDest = root / "input.json";
    {
        std::ofstream inputOut(inputDest, std::ios::trunc);
        if (!inputOut) {
            hyko::Error("Could not write {}", inputDest.generic_string());
            return std::nullopt;
        }
        inputOut << "{\n  \"version\": 1,\n  \"actions\": {}\n}\n";
        if (!inputOut) {
            hyko::Error("Could not write {}", inputDest.generic_string());
            return std::nullopt;
        }
    }

    Project project;
    project.m_Root = root;
    project.m_Name = projectName;
    project.m_Mode = mode;

    hyko::Scene scene;
    scene.Reset({}, 1);
    const std::filesystem::path scenePath = root / (projectName + ".hyko");
    const glm::vec4 clearColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
    if (!hyko::SaveScene(scene, scenePath, {}, clearColor)) {
        return std::nullopt;
    }
    project.m_LastScene = scenePath;
    if (!project.Save()) {
        return std::nullopt;
    }
    hyko::Info("Created project {}", root.generic_string());
    return project;
}

std::optional<Project> Project::Open(const std::filesystem::path& directory) {
    std::error_code error;
    if (directory.empty() || !std::filesystem::is_directory(directory, error) || error) {
        hyko::Error("Choose a project folder");
        return std::nullopt;
    }

    const std::filesystem::path root = Canonical(directory);
    const std::filesystem::path marker = root / kProjectFile;
    std::ifstream in(marker);
    if (!in) {
        hyko::Error("No Hyko project in {}", root.generic_string());
        return std::nullopt;
    }

    json document;
    try {
        document = json::parse(in);
    } catch (const json::exception& ex) {
        hyko::Error("Could not read {}: {}", marker.generic_string(), ex.what());
        return std::nullopt;
    }
    if (!document.is_object()) {
        hyko::Error("{} is not a project file", marker.generic_string());
        return std::nullopt;
    }

    Project project;
    project.m_Root = root;
    project.m_Name = root.filename().string();
    if (document.contains("name") && document["name"].is_string()) {
        const std::string stored = document["name"].get<std::string>();
        if (!stored.empty()) {
            project.m_Name = stored;
        }
    }
    const bool hasExplicitMode = document.contains("mode") && document["mode"].is_string();
    if (hasExplicitMode) {
        if (document["mode"].get<std::string>() == "3d") {
            project.m_Mode = ProjectMode::Mode3D;
        }
    }
    if (document.contains("lastScene") && document["lastScene"].is_string()) {
        project.m_LastScene = ResolveStored(root, document["lastScene"].get<std::string>());
    }
    if (!hasExplicitMode && SceneHas3DMarkers(project.m_LastScene)) {
        project.m_Mode = ProjectMode::Mode3D;
    }
    if (document.contains("export") && document["export"].is_object()) {
        const json& expo = document["export"];
        if (expo.contains("pruneAssets") && expo["pruneAssets"].is_boolean()) {
            project.m_PruneAssets = expo["pruneAssets"].get<bool>();
        }
        if (expo.contains("packAssets") && expo["packAssets"].is_boolean()) {
            project.m_PackAssets = expo["packAssets"].get<bool>();
        }
        if (expo.contains("includeDirectories") && expo["includeDirectories"].is_string()) {
            project.m_IncludeDirectories = expo["includeDirectories"].get<std::string>();
        }
    }

    if (!EnsureLayout(root)) {
        return std::nullopt;
    }
    return project;
}

void Project::RememberScene(const std::filesystem::path& scene) {
    if (scene.empty()) {
        return;
    }
    m_LastScene = Canonical(scene);
    Save();
}

void Project::SetExportSettings(bool pruneAssets, bool packAssets, std::string includeDirectories) {
    m_PruneAssets = pruneAssets;
    m_PackAssets = packAssets;
    m_IncludeDirectories = std::move(includeDirectories);
    Save();
}

bool Project::Save() const {
    json document = {
        {"name", m_Name},
        {"mode", m_Mode == ProjectMode::Mode3D ? "3d" : "2d"},
        {"lastScene", StoredScene(m_Root, m_LastScene)},
        {"export",
         {{"pruneAssets", m_PruneAssets},
          {"packAssets", m_PackAssets},
          {"includeDirectories", m_IncludeDirectories}}},
    };

    const std::filesystem::path marker = m_Root / kProjectFile;
    std::ofstream out(marker, std::ios::trunc);
    if (!out) {
        hyko::Error("Could not write {}", marker.generic_string());
        return false;
    }
    out << document.dump(2) << '\n';
    if (!out) {
        hyko::Error("Could not write {}", marker.generic_string());
        return false;
    }
    return true;
}

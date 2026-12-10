#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// A game project is a directory the user picks. It owns assets and scenes.
// The engine's built-in shaders stay in the repository and are not copied here.
class Project {
public:
    // Trims ends. A name must be one folder segment Windows can create.
    static std::string NormalizeName(std::string name);
    static bool ValidName(const std::string& name);

    // Creates parent/name with the default asset folders, hyko.project, and name.hyko.
    static std::optional<Project> Create(const std::filesystem::path& parent, const std::string& name);
    // Opens a directory that already contains hyko.project.
    static std::optional<Project> Open(const std::filesystem::path& directory);

    const std::filesystem::path& Root() const { return m_Root; }
    const std::string& Name() const { return m_Name; }
    std::filesystem::path Assets() const;
    std::filesystem::path Sprites() const;
    std::filesystem::path Scenes() const;
    // Copies the script template into scripts/ when that project has none yet.
    bool EnsureScripts() const;

    const std::filesystem::path& LastScene() const { return m_LastScene; }

    bool PruneExportedAssets() const { return m_PruneAssets; }
    bool PackExportedAssets() const { return m_PackAssets; }
    const std::string& ExportIncludeDirectories() const { return m_IncludeDirectories; }
    void SetExportSettings(bool pruneAssets, bool packAssets, std::string includeDirectories);

    // Remembers the scene as the one to reopen for this project.
    void RememberScene(const std::filesystem::path& scene);

private:
    bool Save() const;
    static bool EnsureLayout(const std::filesystem::path& root);

    std::filesystem::path m_Root;
    std::string m_Name;
    std::filesystem::path m_LastScene;
    bool m_PruneAssets = true;
    bool m_PackAssets = false;
    std::string m_IncludeDirectories;
};

#pragma once

#include <filesystem>
#include <vector>

// Persistent per-user editor configuration stored in a central OS config
// directory (e.g. %APPDATA%/Hyko/editor-config.json on Windows).
class EditorConfig {
public:
    static constexpr int kMaxRecentScenes = 8;

    static std::filesystem::path ConfigPath();

    void Load();
    bool Save() const;

    const std::filesystem::path& LastProject() const { return m_LastProject; }
    void SetLastProject(const std::filesystem::path& projectRoot);

    const std::vector<std::filesystem::path>& RecentScenes() const { return m_RecentScenes; }
    void RememberScene(const std::filesystem::path& scenePath);

    struct AudioMix {
        float master = 1.0f;
        float music = 1.0f;
        float sfx = 1.0f;
        bool masterMuted = false;
        bool musicMuted = false;
        bool sfxMuted = false;
    };

    const AudioMix& Mix() const { return m_Mix; }
    void SetMix(const AudioMix& mix);

private:
    std::filesystem::path m_LastProject;
    std::vector<std::filesystem::path> m_RecentScenes;
    AudioMix m_Mix;
};

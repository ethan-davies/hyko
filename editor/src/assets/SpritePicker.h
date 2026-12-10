#pragma once

#include "hyko/Handle.h"
#include "hyko/ResourceManager.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class SpritePicker {
public:
    explicit SpritePicker(hyko::ResourceManager& resources);

    void SetProjectAssets(const std::filesystem::path& assetsRoot);
    void Open(
        const std::filesystem::path& currentPath,
        std::function<void(hyko::SpriteHandle)> onSelect,
        std::function<void()> onClear,
        std::function<void(const std::filesystem::path&)> onEditInSpriteEditor,
        std::function<void()> onCreateNew);
    void Close() { m_Open = false; }
    bool IsOpen() const { return m_Open; }

    void Draw();

private:
    struct Entry {
        std::filesystem::path path;
        std::string relative;
        hyko::SpriteHandle handle;
    };

    void Refresh();
    void DrawGrid(const std::vector<int>& visible);
    void DrawInspector();

    hyko::ResourceManager* m_Resources = nullptr;
    std::filesystem::path m_AssetsRoot;
    bool m_Open = false;
    std::vector<Entry> m_Entries;
    int m_SelectedIndex = -1;
    char m_Search[128] = {};
    std::string m_ActiveTag;
    float m_TileSize = 84.0f;

    std::function<void(hyko::SpriteHandle)> m_OnSelect;
    std::function<void()> m_OnClear;
    std::function<void(const std::filesystem::path&)> m_OnEditInSpriteEditor;
    std::function<void()> m_OnCreateNew;
};

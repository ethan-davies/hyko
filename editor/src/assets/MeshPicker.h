#pragma once

#include "hyko/Components.h"
#include "hyko/Handle.h"
#include "hyko/ResourceManager.h"

#include <imgui.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class MeshPicker {
public:
    explicit MeshPicker(hyko::ResourceManager& resources);

    void SetProjectAssets(const std::filesystem::path& assetsRoot);
    void OpenBrowse();
    void Open(
        const std::filesystem::path& currentPath,
        std::optional<hyko::MeshPrimitive> currentPrimitive,
        std::function<void(const std::filesystem::path&, hyko::MeshHandle)> onSelectModel,
        std::function<void(hyko::MeshPrimitive)> onSelectPrimitive,
        std::function<void()> onClear = {});
    void Close() { m_Open = false; }
    void SetOpen(bool open);
    bool IsOpen() const { return m_Open; }

    void ServiceDialogs();
    void Draw();

    static void DrawPrimitivePreview(
        ImDrawList* draw,
        hyko::MeshPrimitive primitive,
        const ImVec2& boxMin,
        const ImVec2& boxMax);

private:
    struct Entry {
        std::filesystem::path path;
        std::string relative;
        hyko::MeshHandle handle;
    };

    void Refresh();
    void DrawGrid(const std::vector<hyko::MeshPrimitive>& visiblePrimitives, const std::vector<int>& visibleModels);
    void DrawInspector();
    void DrawDeletePopup();
    void RequestDelete(const std::filesystem::path& path, hyko::MeshHandle handle);
    std::filesystem::path ImportModelFile(const std::filesystem::path& source);

    hyko::ResourceManager* m_Resources = nullptr;
    std::filesystem::path m_AssetsRoot;
    bool m_Open = false;
    bool m_RequestImport = false;
    std::vector<Entry> m_Entries;
    int m_SelectedIndex = -1;
    std::optional<hyko::MeshPrimitive> m_SelectedPrimitive;
    char m_Search[128] = {};
    float m_TileSize = 84.0f;

    bool m_OpenDeletePopup = false;
    std::filesystem::path m_PendingDeletePath;
    hyko::MeshHandle m_PendingDeleteHandle;

    std::function<void(const std::filesystem::path&, hyko::MeshHandle)> m_OnSelectModel;
    std::function<void(hyko::MeshPrimitive)> m_OnSelectPrimitive;
    std::function<void()> m_OnClear;
};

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

class SpritePicker {
public:
    explicit SpritePicker(hyko::ResourceManager& resources);

    void SetProjectAssets(const std::filesystem::path& assetsRoot);
    void Open(
        const std::filesystem::path& currentPath,
        std::function<void(hyko::SpriteHandle)> onSelect,
        std::function<void()> onClear,
        std::function<void(const std::filesystem::path&)> onEditInSpriteEditor,
        std::function<void()> onCreateNew,
        std::optional<hyko::ShapeKind> currentShape = std::nullopt,
        std::function<void(hyko::ShapeKind)> onSelectShape = {},
        std::function<void(const std::filesystem::path&)> onDeleteSprite = {});
    void Close() { m_Open = false; }
    bool IsOpen() const { return m_Open; }

    void Draw();

    static void DrawShapePreview(
        ImDrawList* draw,
        hyko::ShapeKind shape,
        const ImVec2& boxMin,
        const ImVec2& boxMax,
        ImU32 color = IM_COL32(235, 240, 250, 255));

private:
    struct Entry {
        std::filesystem::path path;
        std::string relative;
        hyko::SpriteHandle handle;
    };

    void Refresh();
    void DrawGrid(const std::vector<hyko::ShapeKind>& visibleShapes, const std::vector<int>& visibleSprites);
    void DrawInspector();
    void DrawDeletePopup();
    void RequestDelete(const std::filesystem::path& path, hyko::SpriteHandle handle);

    hyko::ResourceManager* m_Resources = nullptr;
    std::filesystem::path m_AssetsRoot;
    bool m_Open = false;
    std::vector<Entry> m_Entries;
    int m_SelectedIndex = -1;
    std::optional<hyko::ShapeKind> m_SelectedShape;
    char m_Search[128] = {};
    std::string m_ActiveTag;
    float m_TileSize = 84.0f;

    bool m_OpenDeletePopup = false;
    std::filesystem::path m_PendingDeletePath;
    hyko::SpriteHandle m_PendingDeleteHandle;

    std::function<void(hyko::SpriteHandle)> m_OnSelect;
    std::function<void()> m_OnClear;
    std::function<void(const std::filesystem::path&)> m_OnEditInSpriteEditor;
    std::function<void()> m_OnCreateNew;
    std::function<void(hyko::ShapeKind)> m_OnSelectShape;
    std::function<void(const std::filesystem::path&)> m_OnDeleteSprite;
};

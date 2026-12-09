#pragma once

#include "hyko/Components.h"
#include "hyko/EntityId.h"
#include "hyko/Framebuffer.h"
#include "hyko/OrthographicCamera.h"
#include "hyko/Scene.h"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace hyko {
class Font;
class Renderer2D;
class ResourceManager;
}  // namespace hyko

class UiEditor {
public:
    struct Context {
        hyko::Scene& scene;
        hyko::ResourceManager& resources;
        hyko::Renderer2D& renderer;
        const hyko::Font* font = nullptr;
        hyko::EntityId& selected;
        hyko::OrthographicCamera gameCamera;
        std::span<const std::string> hiddenLayers;
        glm::vec4 clearColor{41.0f / 255.0f, 41.0f / 255.0f, 41.0f / 255.0f, 1.0f};
        bool playing = false;
        std::function<void(hyko::EntityId)> onPickSprite;
        std::string fontName;
        std::function<void()> onBrowseFont;
    };

    UiEditor();

    void Draw(Context& ctx);
    void Show() { m_Open = true; }
    void SetOpen(bool open) { m_Open = open; }
    bool IsOpen() const { return m_Open; }
    bool IsFocused() const { return m_Focused; }
    bool IsDragging() const { return m_DragMode != DragMode::None; }

    // Shared helpers used by both UiEditor and EditorInspector.
    static void ApplyRectToWidget(
        hyko::UiComponent& widget,
        const hyko::Aabb& parentBounds,
        const hyko::Aabb& desiredBounds);
    static bool DrawAnchorPresets(
        hyko::UiComponent& widget,
        const hyko::Aabb& parentBounds,
        bool keepVisualPosition);

private:
    enum class AspectPreset {
        GameCamera = 0,
        Ratio16x9,
        Ratio16x10,
        Ratio4x3,
        Ratio9x16,
    };

    enum class DragMode {
        None,
        Move,
        ResizeL,
        ResizeR,
        ResizeT,
        ResizeB,
        ResizeTL,
        ResizeTR,
        ResizeBL,
        ResizeBR,
    };

    struct SnapGuide {
        bool vertical = true;
        float worldPos = 0.0f;
    };

    hyko::OrthographicCamera BuildPreviewCamera(const hyko::OrthographicCamera& gameCamera) const;
    hyko::Aabb ParentBoundsFor(const hyko::Scene& scene, hyko::EntityId id, const hyko::OrthographicCamera& view) const;
    hyko::EntityId CreateWidget(hyko::Scene& scene, hyko::UiWidget kind, hyko::EntityId selected);
    hyko::EntityId DuplicateWidget(hyko::Scene& scene, hyko::EntityId id);
    void RenderCanvas(Context& ctx, const hyko::OrthographicCamera& view);
    void DrawToolbar(Context& ctx);
    void DrawHierarchyPane(Context& ctx);
    void DrawHierarchyNode(Context& ctx, hyko::EntityId id);
    void DrawCanvasPane(Context& ctx, const hyko::OrthographicCamera& view);
    void DrawInspectorPane(Context& ctx, const hyko::OrthographicCamera& view);
    void HandleCanvasShortcuts(Context& ctx, const hyko::OrthographicCamera& view);

    hyko::Framebuffer m_Framebuffer;
    bool m_Open = false;
    bool m_Focused = false;
    bool m_CanvasFocused = false;
    AspectPreset m_Aspect = AspectPreset::GameCamera;
    bool m_ShowSceneBackdrop = false;
    bool m_ShowGrid = true;
    bool m_SnapToGrid = false;
    bool m_SmartGuides = true;
    bool m_KeepVisualOnAnchor = true;
    float m_GridStep = 0.25f;
    float m_Zoom = 1.0f;
    glm::vec2 m_Pan{0.0f, 0.0f};
    bool m_Panning = false;

    DragMode m_DragMode = DragMode::None;
    hyko::EntityId m_DragEntity = hyko::kNullEntity;
    glm::vec2 m_DragStartWorld{0.0f, 0.0f};
    hyko::Aabb m_DragStartRect{};
    hyko::Aabb m_DragParentRect{};
    std::vector<SnapGuide> m_ActiveGuides;

    hyko::EntityId m_NameEditId = hyko::kNullEntity;
    char m_NameBuffer[128] = {};
};

#include "Editor.h"

#include "EditorUtil.h"

#include "hyko/SpriteAsset.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace {

struct IconBox {
    ImVec2 min{};
    ImVec2 max{};
    ImVec2 center{};
    float size = 0.0f;
};

IconBox MakeIconBox(ImVec2 min, ImVec2 max) {
    const float width = max.x - min.x;
    const float height = max.y - min.y;
    const float inset = std::min(width, height) * 0.16f;
    IconBox box;
    box.min = ImVec2(min.x + inset, min.y + inset);
    box.max = ImVec2(max.x - inset, max.y - inset);
    box.center = ImVec2((box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f);
    box.size = box.max.x - box.min.x;
    return box;
}

void DrawIconHead(ImDrawList* draw, ImVec2 tip, ImVec2 direction, float head, ImU32 color) {
    const ImVec2 side(-direction.y, direction.x);
    const ImVec2 base(tip.x - direction.x * head, tip.y - direction.y * head);
    draw->AddTriangleFilled(
        tip,
        ImVec2(base.x + side.x * head * 0.62f, base.y + side.y * head * 0.62f),
        ImVec2(base.x - side.x * head * 0.62f, base.y - side.y * head * 0.62f),
        color);
}

void DrawTranslateIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float reach = box.size * 0.50f;
    const float head = box.size * 0.28f;
    const float thickness = std::max(2.0f, box.size * 0.12f);
    const ImVec2 axes[2] = {{1.0f, 0.0f}, {0.0f, 1.0f}};
    for (const ImVec2& axis : axes) {
        const float shaft = reach - head * 0.72f;
        draw->AddLine(
            ImVec2(box.center.x - axis.x * shaft, box.center.y - axis.y * shaft),
            ImVec2(box.center.x + axis.x * shaft, box.center.y + axis.y * shaft),
            color,
            thickness);
        DrawIconHead(draw, ImVec2(box.center.x + axis.x * reach, box.center.y + axis.y * reach), axis, head, color);
        DrawIconHead(
            draw,
            ImVec2(box.center.x - axis.x * reach, box.center.y - axis.y * reach),
            ImVec2(-axis.x, -axis.y),
            head,
            color);
    }
}

void DrawRotateIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float radius = box.size * 0.32f;
    const float thickness = std::max(2.0f, box.size * 0.12f);
    const float start = 0.55f;
    const float end = 5.15f;
    draw->PathClear();
    draw->PathArcTo(box.center, radius, start, end, 28);
    draw->PathStroke(color, ImDrawFlags_None, thickness);

    const ImVec2 tip(box.center.x + std::cos(end) * radius, box.center.y + std::sin(end) * radius);
    DrawIconHead(draw, tip, ImVec2(-std::sin(end), std::cos(end)), box.size * 0.24f, color);
}

void DrawScaleIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float arm = box.size * 0.34f;
    const float thickness = std::max(2.0f, box.size * 0.12f);
    const ImVec2 corners[4] = {box.min, {box.max.x, box.min.y}, box.max, {box.min.x, box.max.y}};
    const ImVec2 alongX[4] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {-1.0f, 0.0f}, {1.0f, 0.0f}};
    const ImVec2 alongY[4] = {{0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}, {0.0f, -1.0f}};
    for (int corner = 0; corner < 4; ++corner) {
        const ImVec2& origin = corners[corner];
        draw->AddLine(
            origin,
            ImVec2(origin.x + alongX[corner].x * arm, origin.y + alongX[corner].y * arm),
            color,
            thickness);
        draw->AddLine(
            origin,
            ImVec2(origin.x + alongY[corner].x * arm, origin.y + alongY[corner].y * arm),
            color,
            thickness);
    }
}

void DrawPlayIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float nudge = box.size * 0.06f;
    draw->AddTriangleFilled(
        ImVec2(box.min.x + nudge, box.min.y),
        ImVec2(box.min.x + nudge, box.max.y),
        ImVec2(box.max.x + nudge * 0.4f, box.center.y),
        color);
}

void DrawPauseIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float bar = std::max(2.5f, box.size * 0.22f);
    const float gap = box.size * 0.14f;
    const float left = box.center.x - gap * 0.5f - bar;
    const float right = box.center.x + gap * 0.5f;
    const float rounding = bar * 0.25f;
    draw->AddRectFilled(ImVec2(left, box.min.y), ImVec2(left + bar, box.max.y), color, rounding);
    draw->AddRectFilled(ImVec2(right, box.min.y), ImVec2(right + bar, box.max.y), color, rounding);
}

void DrawStopIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float rounding = box.size * 0.12f;
    draw->AddRectFilled(box.min, box.max, color, rounding);
}

void DrawStepIcon(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color) {
    const IconBox box = MakeIconBox(min, max);
    const float bar = std::max(2.0f, box.size * 0.16f);
    const float gap = box.size * 0.12f;
    const float barX = box.max.x - bar;
    draw->AddRectFilled(ImVec2(barX, box.min.y), ImVec2(box.max.x, box.max.y), color, bar * 0.25f);
    const float triRight = barX - gap;
    draw->AddTriangleFilled(
        ImVec2(box.min.x, box.min.y),
        ImVec2(box.min.x, box.max.y),
        ImVec2(triRight, box.center.y),
        color);
}

enum class ToolbarTone { Gray, Highlight };

using IconDraw = void (*)(ImDrawList*, ImVec2, ImVec2, ImU32);

bool ToolbarIcon(const char* id, ToolbarTone tone, IconDraw drawIcon) {
    const float size = ImGui::GetFrameHeight();
    ImGui::PushID(id);
    if (tone == ToolbarTone::Gray) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.30f, 0.30f, 0.32f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.38f, 0.41f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.44f, 0.44f, 0.48f, 1.0f));
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.46f, 0.86f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.27f, 0.53f, 0.92f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.16f, 0.40f, 0.78f, 1.0f));
    }
    const bool pressed = ImGui::Button("##icon", ImVec2(size, size));
    ImGui::PopStyleColor(3);
    drawIcon(
        ImGui::GetWindowDrawList(),
        ImGui::GetItemRectMin(),
        ImGui::GetItemRectMax(),
        ImGui::GetColorU32(ImGuiCol_Text));
    ImGui::PopID();
    return pressed;
}

}  // namespace

void Editor::UpdateEditorCamera() {
    // The mouse belongs to the scene only while the viewport was hovered last
    // frame, so scrolling another panel does not zoom the view.
    double scrollX = 0.0;
    double scrollY = 0.0;
    m_Window.GetInput().ConsumeScroll(scrollX, scrollY);
    (void)scrollX;

    const ImVec2 mouse = ImGui::GetMousePos();
    if (m_Playing) {
        m_Panning = false;
        m_PlayScrollY = static_cast<float>(scrollY);
        m_LastMouseX = mouse.x;
        m_LastMouseY = mouse.y;
        return;
    }
    m_PlayScrollY = 0.0f;

    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    const bool panDown = ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
        (ImGui::IsMouseDown(ImGuiMouseButton_Right) && !TileEraseActive());
    const bool overImage = m_ViewportHovered && MouseInViewport();

    if (viewW > 0.0f && viewH > 0.0f && (overImage || m_Panning)) {
        if (panDown && m_Panning) {
            const float dx = mouse.x - m_LastMouseX;
            const float dy = mouse.y - m_LastMouseY;
            const glm::vec2 scale = m_Camera.PixelsToWorld(viewW, viewH);
            m_Camera.Pan(glm::vec2(-dx * scale.x, dy * scale.y));
        }
        if (overImage && scrollY != 0.0) {
            const glm::vec2 local(mouse.x - m_ViewportMin.x, mouse.y - m_ViewportMin.y);
            const glm::vec2 size(viewW, viewH);
            const glm::vec2 before = m_Camera.ScreenToWorld(local, size);
            m_Camera.Zoom(static_cast<float>(scrollY));
            const glm::vec2 after = m_Camera.ScreenToWorld(local, size);
            m_Camera.Pan(before - after);
        }
    }

    m_Panning = panDown && (m_Panning || overImage);
    m_LastMouseX = mouse.x;
    m_LastMouseY = mouse.y;
}

bool Editor::TileEraseActive() const {
    if (!ImGui::GetIO().KeyCtrl || !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        return false;
    }
    const hyko::Entity* entity = m_Scene.Find(m_Selected);
    const hyko::SpriteAsset* tiles = entity != nullptr && entity->tilemap ? m_Resources.Get(entity->tilemap->asset) : nullptr;
    return tiles != nullptr && entity->tilemap->tileSize > 0.0f;
}

void Editor::PaintTilemap() {
    if (m_Playing) {
        m_PaintButton = -1;
        return;
    }
    if (m_ActiveHandle != GizmoHandle::None) {
        m_PaintButton = -1;
        return;
    }

    const ImVec2 mouse = ImGui::GetMousePos();
    const bool inside = mouse.x >= m_ViewportMin.x && mouse.x < m_ViewportMax.x && mouse.y >= m_ViewportMin.y &&
        mouse.y < m_ViewportMax.y;

    if (m_Panning || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        m_PaintButton = -1;
    } else if (m_PaintButton == 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_PaintButton = -1;
    } else if (m_PaintButton == 1 && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        m_PaintButton = -1;
    } else if (m_PaintButton < 0 && m_ViewportHovered && inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_PaintButton = 0;
    } else if (m_PaintButton < 0 && m_ViewportHovered && inside && TileEraseActive()) {
        m_PaintButton = 1;
    }

    if (m_PaintButton < 0) {
        return;
    }

    hyko::Entity* entity = m_Scene.Find(m_Selected);
    const hyko::SpriteAsset* tiles = entity != nullptr && entity->tilemap ? m_Resources.Get(entity->tilemap->asset) : nullptr;
    if (entity == nullptr || !entity->tilemap || tiles == nullptr) {
        return;
    }
    hyko::TilemapComponent& map = *entity->tilemap;
    if (map.tileSize <= 0.0f) {
        return;
    }

    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return;
    }

    const glm::vec2 local(mouse.x - m_ViewportMin.x, mouse.y - m_ViewportMin.y);
    const glm::vec2 world = m_Camera.ScreenToWorld(local, glm::vec2(viewW, viewH));
    const glm::vec2 mapLocal = m_Scene.WorldToLocal(entity->id, world);
    const int x = static_cast<int>(std::floor(mapLocal.x / map.tileSize));
    const int y = static_cast<int>(std::floor(mapLocal.y / map.tileSize));
    int frame = -1;
    if (m_PaintButton != 1 && tiles->FrameCount() > 0) {
        frame = std::clamp(m_BrushFrame, 0, tiles->FrameCount() - 1);
    }
    map.Set(x, y, frame);
}

void Editor::DrawViewport() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = ImGui::Begin(
        "Viewport",
        nullptr,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_MenuBar);

    if (open && ImGui::BeginMenuBar()) {
        const ToolbarTone moveTone = m_GizmoMode == GizmoMode::Translate ? ToolbarTone::Highlight : ToolbarTone::Gray;
        const ToolbarTone rotateTone = m_GizmoMode == GizmoMode::Rotate ? ToolbarTone::Highlight : ToolbarTone::Gray;
        const ToolbarTone scaleTone = m_GizmoMode == GizmoMode::Scale ? ToolbarTone::Highlight : ToolbarTone::Gray;
        if (ToolbarIcon("translate", moveTone, DrawTranslateIcon)) {
            m_GizmoMode = GizmoMode::Translate;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Move (W). Right-drag to pan, scroll to zoom.");
        }
        ImGui::SameLine();
        if (ToolbarIcon("rotate", rotateTone, DrawRotateIcon)) {
            m_GizmoMode = GizmoMode::Rotate;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Rotate (E)");
        }
        ImGui::SameLine();
        if (ToolbarIcon("scale", scaleTone, DrawScaleIcon)) {
            m_GizmoMode = GizmoMode::Scale;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Scale (R). Hold Shift to keep X and Y equal.");
        }

        const int transportCount = m_Playing ? 3 : 1;
        const float playSize = ImGui::GetFrameHeight();
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float groupWidth = transportCount * playSize + static_cast<float>(transportCount - 1) * spacing;
        const float playX = (ImGui::GetWindowWidth() - groupWidth) * 0.5f;
        if (playX > ImGui::GetCursorPosX()) {
            ImGui::SameLine(playX);
        } else {
            ImGui::SameLine();
        }
        if (m_Playing) {
            if (ToolbarIcon("stop", ToolbarTone::Gray, DrawStopIcon)) {
                StopPlay();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Stop");
            }
            ImGui::SameLine();
            const ToolbarTone pauseTone = m_Paused ? ToolbarTone::Highlight : ToolbarTone::Gray;
            if (ToolbarIcon("pause", pauseTone, DrawPauseIcon)) {
                m_Paused = !m_Paused;
                if (!m_Paused) {
                    m_StepFrame = false;
                }
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip(m_Paused ? "Resume" : "Pause");
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!m_Paused);
            if (ToolbarIcon("step", ToolbarTone::Gray, DrawStepIcon)) {
                m_StepFrame = true;
            }
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                ImGui::SetTooltip("Step one frame (1/60 s). Time scale still applies.");
            }
            if (m_Paused) {
                ImGui::SameLine();
                ImGui::TextDisabled("Paused");
            }
        } else {
            if (ToolbarIcon("play", ToolbarTone::Gray, DrawPlayIcon)) {
                BeginPlay();
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Play");
            }
        }
        if (m_ScriptBuild.Running()) {
            ImGui::SameLine();
            ImGui::TextDisabled("Compiling scripts...");
        } else if (m_ScriptBuild.LastFailed()) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.40f, 1.0f), "Script errors");
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Script compilation failed. See Console for details. Fix and save to recompile automatically.");
            }
        }
        ImGui::EndMenuBar();
    }

    bool hovered = false;
    bool focused = false;
    if (open) {
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        if (avail.x > 0.0f && avail.y > 0.0f && m_Framebuffer.ColorTexture() != 0) {
            const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
            const int width = static_cast<int>(std::lround(static_cast<double>(avail.x * scale.x)));
            const int height = static_cast<int>(std::lround(static_cast<double>(avail.y * scale.y)));
            if (width > 0 && height > 0) {
                m_ViewportWidth = width;
                m_ViewportHeight = height;
            }

            const ImTextureID texture = static_cast<ImTextureID>(m_Framebuffer.ColorTexture());
            ImGui::Image(texture, avail, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
            if (!m_Playing && ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kPrefabPayload)) {
                    const char* text = static_cast<const char*>(payload->Data);
                    glm::vec2 world(0.0f);
                    if (text != nullptr && MouseWorld(world)) {
                        DropPrefab(text, world);
                    }
                }
                ImGui::EndDragDropTarget();
            }
            const bool imageClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
            const ImVec2 imageMin = ImGui::GetItemRectMin();
            const ImVec2 imageMax = ImGui::GetItemRectMax();
            m_ViewportMin = glm::vec2(imageMin.x, imageMin.y);
            m_ViewportMax = glm::vec2(imageMax.x, imageMax.y);
            if (m_Panning) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            }
            if (!m_Playing) {
                DrawHighlight();
                DrawCameraFrames();
                DrawGizmos();
                if (imageClicked && !m_HandledViewportClick && m_ActiveHandle == GizmoHandle::None && !m_Panning) {
                    OnViewportClick();
                }
            }
        }

        hovered = ImGui::IsWindowHovered();
        focused = ImGui::IsWindowFocused();
    }
    ImGui::End();
    ImGui::PopStyleVar();

    m_ViewportHovered = hovered;
    m_ViewportFocused = focused;
}

bool Editor::MouseInViewport() const {
    const ImVec2 mouse = ImGui::GetMousePos();
    return mouse.x >= m_ViewportMin.x && mouse.x < m_ViewportMax.x && mouse.y >= m_ViewportMin.y && mouse.y < m_ViewportMax.y;
}

bool Editor::MouseWorld(glm::vec2& out) const {
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return false;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const glm::vec2 local(mouse.x - m_ViewportMin.x, mouse.y - m_ViewportMin.y);
    out = m_Camera.ScreenToWorld(local, glm::vec2(viewW, viewH));
    return true;
}

void Editor::DrawGrid() {
    const float halfH = m_Camera.OrthographicSize();
    const float halfW = m_Camera.HalfWidth();
    const glm::vec2 center = m_Camera.Position();
    const float viewW = halfW * 2.0f;
    const float viewH = halfH * 2.0f;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return;
    }

    float step = 1.0f;
    constexpr float kMaxLines = 150.0f;
    while (viewW / step > kMaxLines || viewH / step > kMaxLines) {
        step *= 2.0f;
    }

    float pixelWidth = m_ViewportMax.x - m_ViewportMin.x;
    float pixelHeight = m_ViewportMax.y - m_ViewportMin.y;
    if (pixelWidth <= 0.0f || pixelHeight <= 0.0f) {
        pixelWidth = static_cast<float>(m_Framebuffer.Width());
        pixelHeight = static_cast<float>(m_Framebuffer.Height());
    }
    const glm::vec2 pixel = m_Camera.PixelsToWorld(pixelWidth, pixelHeight);
    const float thickness = pixel.y * 2.0f;
    if (thickness <= 0.0f) {
        return;
    }

    const float left = center.x - halfW;
    const float right = center.x + halfW;
    const float bottom = center.y - halfH;
    const float top = center.y + halfH;
    const glm::vec4 color(m_GridColor[0], m_GridColor[1], m_GridColor[2], m_GridColor[3]);
    const glm::vec2 verticalSize(thickness, viewH);
    const glm::vec2 horizontalSize(viewW, thickness);

    const int x0 = static_cast<int>(std::floor(left / step));
    const int x1 = static_cast<int>(std::ceil(right / step));
    for (int i = x0; i <= x1; ++i) {
        const float x = static_cast<float>(i) * step;
        m_Renderer.DrawQuad(glm::vec2(x, center.y), 0.0f, verticalSize, color);
    }

    const int y0 = static_cast<int>(std::floor(bottom / step));
    const int y1 = static_cast<int>(std::ceil(top / step));
    for (int i = y0; i <= y1; ++i) {
        const float y = static_cast<float>(i) * step;
        m_Renderer.DrawQuad(glm::vec2(center.x, y), 0.0f, horizontalSize, color);
    }
}

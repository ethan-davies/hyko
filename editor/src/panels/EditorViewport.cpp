#include "Editor.h"

#include "EditorUtil.h"

#include "hyko/Shader.h"
#include "hyko/SpriteAsset.h"
#include "hyko/TilemapOps.h"

#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <ImGuizmo.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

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

glm::vec3 OrbitOffset(float yaw, float pitch) {
    return glm::vec3(std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw));
}

void CameraAxes(float yaw, float pitch, glm::vec3& forward, glm::vec3& right, glm::vec3& up) {
    const glm::vec3 offset = OrbitOffset(yaw, pitch);
    forward = -glm::normalize(offset);
    right = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));
    if (glm::dot(right, right) < 1.0e-8f) {
        right = glm::vec3(1.0f, 0.0f, 0.0f);
    }
    right = glm::normalize(right);
    up = glm::normalize(glm::cross(right, forward));
}

glm::quat RotationFromYawPitch(float yaw, float pitch) {
    glm::vec3 forward;
    glm::vec3 right;
    glm::vec3 up;
    CameraAxes(yaw, pitch, forward, right, up);
    return glm::normalize(glm::quat_cast(glm::mat3(right, up, -forward)));
}

bool ToolButton(const char* label, bool active) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.46f, 0.86f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.27f, 0.53f, 0.92f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.16f, 0.40f, 0.78f, 1.0f));
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.30f, 0.30f, 0.32f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.38f, 0.38f, 0.41f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.44f, 0.44f, 0.48f, 1.0f));
    }
    const bool pressed = ImGui::Button(label);
    ImGui::PopStyleColor(3);
    return pressed;
}

int FloorDiv(int value, int divisor) {
    const int quotient = value / divisor;
    const int remainder = value % divisor;
    if (remainder != 0 && ((value < 0) != (divisor < 0))) {
        return quotient - 1;
    }
    return quotient;
}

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

void Editor::SyncEditorCamera(int width, int height) {
    m_Camera = hyko::Camera{};
    m_Camera.SetViewport(width, height);
    if (m_ViewportMode == ViewportMode::View2D) {
        m_Camera.SetProjection(hyko::ProjectionMode::Orthographic);
        m_Camera.SetPosition(glm::vec3(m_View2DPosition, 0.0f));
        m_Camera.SetRotation(glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        m_Camera.SetOrthographicSize(m_View2DSize);
        m_Camera.SetClipPlanes(hyko::CameraComponent::kOrthoNear, hyko::CameraComponent::kOrthoFar);
        return;
    }

    const float yaw = m_Flying ? m_FlyYaw : m_OrbitYaw;
    const float pitch = m_Flying ? m_FlyPitch : m_OrbitPitch;
    const glm::vec3 position = m_Flying ? m_FlyPosition : m_OrbitPivot + OrbitOffset(yaw, pitch) * m_OrbitDistance;
    m_Camera.SetProjection(hyko::ProjectionMode::Perspective);
    m_Camera.SetPosition(position);
    m_Camera.SetRotation(RotationFromYawPitch(yaw, pitch));
    m_Camera.SetFovYDegrees(m_OrbitFov);
    m_Camera.SetClipPlanes(hyko::CameraComponent::kPerspectiveNear, hyko::CameraComponent::kPerspectiveFar);
}

void Editor::EndFlyCamera() {
    if (!m_Flying) {
        return;
    }
    glm::vec3 forward;
    glm::vec3 rightAxis;
    glm::vec3 up;
    CameraAxes(m_FlyYaw, m_FlyPitch, forward, rightAxis, up);
    m_OrbitYaw = m_FlyYaw;
    m_OrbitPitch = m_FlyPitch;
    m_OrbitPivot = m_FlyPosition + forward * m_OrbitDistance;
    m_Flying = false;
    m_Window.SetCursorLocked(false);
    glfwSetCursorPos(m_Window.NativeHandle(), m_FlySavedCursorX, m_FlySavedCursorY);
}

void Editor::UpdateEditorCamera() {
    // The mouse belongs to the scene only while the viewport was hovered last
    // frame, so scrolling another panel does not zoom the view.
    double scrollX = 0.0;
    double scrollY = 0.0;
    m_Window.GetInput().ConsumeScroll(scrollX, scrollY);
    (void)scrollX;

    const ImVec2 mouse = ImGui::GetMousePos();
    if (m_Playing) {
        if (m_Flying) {
            EndFlyCamera();
        }
        m_Panning = false;
        m_Orbiting = false;
        m_PlayScrollY = static_cast<float>(scrollY);
        m_LastMouseX = mouse.x;
        m_LastMouseY = mouse.y;
        return;
    }
    m_PlayScrollY = 0.0f;

    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    const bool overImage = m_ViewportHovered && MouseInViewport();
    const float dx = mouse.x - m_LastMouseX;
    const float dy = mouse.y - m_LastMouseY;
    const bool sized = viewW > 0.0f && viewH > 0.0f;

    if (m_ViewportMode == ViewportMode::View2D) {
        m_Orbiting = false;
        m_Flying = false;
        int cameraWidth = static_cast<int>(viewW);
        int cameraHeight = static_cast<int>(viewH);
        float panWidth = viewW;
        float panHeight = viewH;
        glm::vec2 zoomLocal(mouse.x - m_ViewportMin.x, mouse.y - m_ViewportMin.y);
        glm::vec2 zoomSize(viewW, viewH);
        bool zoomInside = true;
        if (m_Scene.PostProcess().pixelScale > 1 && m_Post.SceneWidth() > 0 && m_Framebuffer.Width() > 0 && viewW > 0.0f) {
            cameraWidth = m_Post.SceneWidth();
            cameraHeight = m_Post.SceneHeight();
            glm::vec2 presentOrigin(0.0f);
            glm::vec2 presentSize(viewW, viewH);
            PresentWidgetRect(presentOrigin, presentSize);
            panWidth = presentSize.x;
            panHeight = presentSize.y;
            zoomSize = glm::vec2(static_cast<float>(cameraWidth), static_cast<float>(cameraHeight));
            zoomInside = PixelSceneCursor(zoomLocal, zoomSize);
        }
        SyncEditorCamera(cameraWidth, cameraHeight);
        const bool panDown = ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
            (ImGui::IsMouseDown(ImGuiMouseButton_Right) && !TileEraseActive());
        if (sized && (overImage || m_Panning)) {
            if (panDown && m_Panning && panWidth > 0.0f && panHeight > 0.0f) {
                const glm::vec2 scale = m_Camera.PixelsToWorld(panWidth, panHeight);
                m_Camera.Pan(glm::vec2(-dx * scale.x, dy * scale.y));
            }
            if (overImage && zoomInside && scrollY != 0.0) {
                const glm::vec2 local = zoomLocal;
                const glm::vec2 size = zoomSize;
                glm::vec2 before(0.0f);
                glm::vec2 after(0.0f);
                if (m_Camera.ScreenToWorld(local, size, before)) {
                    m_Camera.Zoom(static_cast<float>(scrollY));
                    if (m_Camera.ScreenToWorld(local, size, after)) {
                        m_Camera.Pan(before - after);
                    }
                }
            }
        }
        m_Panning = panDown && (m_Panning || overImage);
        m_View2DPosition = glm::vec2(m_Camera.Position());
        m_View2DSize = m_Camera.OrthographicSize();
    } else {
        const bool alt = ImGui::GetIO().KeyAlt;
        const bool left = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        const bool middle = ImGui::IsMouseDown(ImGuiMouseButton_Middle);
        const bool right = ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
            (m_Flying && glfwGetMouseButton(m_Window.NativeHandle(), GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS);
        const bool text = ImGui::GetIO().WantTextInput;
        const bool active = sized && (overImage || m_Panning || m_Orbiting || m_Flying);

        if (!m_Flying && right && overImage && !text) {
            m_Flying = true;
            m_FlyYaw = m_OrbitYaw;
            m_FlyPitch = m_OrbitPitch;
            m_FlyPosition = m_OrbitPivot + OrbitOffset(m_OrbitYaw, m_OrbitPitch) * m_OrbitDistance;
            m_Orbiting = false;
            m_Panning = false;
            glfwGetCursorPos(m_Window.NativeHandle(), &m_FlySavedCursorX, &m_FlySavedCursorY);
            m_Window.SetCursorLocked(true);
            glfwGetCursorPos(m_Window.NativeHandle(), &m_FlyLastCursorX, &m_FlyLastCursorY);
        }

        if (m_Flying && active) {
            double curX = m_FlyLastCursorX;
            double curY = m_FlyLastCursorY;
            glfwGetCursorPos(m_Window.NativeHandle(), &curX, &curY);
            const float flyDx = static_cast<float>(curX - m_FlyLastCursorX);
            const float flyDy = static_cast<float>(curY - m_FlyLastCursorY);
            m_FlyLastCursorX = curX;
            m_FlyLastCursorY = curY;
            m_FlyYaw -= flyDx * 0.0022f;
            m_FlyPitch = std::clamp(m_FlyPitch + flyDy * 0.0022f, -1.55f, 1.55f);
            glm::vec3 forward;
            glm::vec3 rightAxis;
            glm::vec3 up;
            CameraAxes(m_FlyYaw, m_FlyPitch, forward, rightAxis, up);
            float speed = 8.0f * ImGui::GetIO().DeltaTime;
            if (ImGui::GetIO().KeyShift) {
                speed *= 3.0f;
            }
            if (ImGui::IsKeyDown(ImGuiKey_W)) {
                m_FlyPosition += forward * speed;
            }
            if (ImGui::IsKeyDown(ImGuiKey_S)) {
                m_FlyPosition -= forward * speed;
            }
            if (ImGui::IsKeyDown(ImGuiKey_D)) {
                m_FlyPosition += rightAxis * speed;
            }
            if (ImGui::IsKeyDown(ImGuiKey_A)) {
                m_FlyPosition -= rightAxis * speed;
            }
            if (ImGui::IsKeyDown(ImGuiKey_E)) {
                m_FlyPosition += up * speed;
            }
            if (ImGui::IsKeyDown(ImGuiKey_Q)) {
                m_FlyPosition -= up * speed;
            }
            if (scrollY != 0.0) {
                m_FlyPosition += forward * static_cast<float>(scrollY) * m_OrbitDistance * 0.08f;
            }
        }
        if (m_Flying && !right) {
            EndFlyCamera();
        }

        if (!m_Flying && active) {
            if (m_Orbiting && alt && left) {
                m_OrbitYaw -= dx * 0.003f;
                m_OrbitPitch = std::clamp(m_OrbitPitch + dy * 0.003f, -1.55f, 1.55f);
            }
            if (m_Panning && middle) {
                glm::vec3 forward;
                glm::vec3 rightAxis;
                glm::vec3 up;
                CameraAxes(m_OrbitYaw, m_OrbitPitch, forward, rightAxis, up);
                const float halfHeight = m_OrbitDistance * std::tan(glm::radians(m_OrbitFov) * 0.5f);
                const float scale = ((2.0f * halfHeight) / viewH) * 0.5f;
                m_OrbitPivot -= rightAxis * dx * scale;
                m_OrbitPivot -= up * dy * scale;
            }
            if (overImage && scrollY != 0.0) {
                m_OrbitDistance = std::clamp(
                    m_OrbitDistance * std::pow(0.85f, static_cast<float>(scrollY)),
                    0.2f,
                    5000.0f);
            }
        }

        m_Orbiting = !m_Flying && alt && left && (m_Orbiting || overImage);
        m_Panning = !m_Flying && middle && (m_Panning || overImage);
        int cameraWidth = m_Framebuffer.Width() > 0 ? m_Framebuffer.Width() : static_cast<int>(viewW);
        int cameraHeight = m_Framebuffer.Height() > 0 ? m_Framebuffer.Height() : static_cast<int>(viewH);
        if (m_Scene.PostProcess().pixelScale > 1 && m_Post.SceneWidth() > 0 && m_Post.SceneHeight() > 0) {
            cameraWidth = m_Post.SceneWidth();
            cameraHeight = m_Post.SceneHeight();
        }
        SyncEditorCamera(cameraWidth, cameraHeight);
    }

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

void Editor::BeginPaintCapture() {
    if (m_Playing || m_Capturing) {
        return;
    }
    m_Capture = m_Checkpoint;
    m_Capturing = true;
}

bool Editor::SelectedTileCell(int& x, int& y) const {
    if (!MouseInViewport()) {
        return false;
    }
    const hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr || !entity->tilemap || entity->tilemap->tileSize <= 0.0f) {
        return false;
    }
    glm::vec2 world(0.0f);
    if (!MouseWorld(world)) {
        return false;
    }
    const glm::vec2 local = m_Scene.WorldToLocal(entity->id, world);
    x = static_cast<int>(std::floor(local.x / entity->tilemap->tileSize));
    y = static_cast<int>(std::floor(local.y / entity->tilemap->tileSize));
    return true;
}

namespace {

std::vector<int> StampFrames(const hyko::SpriteAsset& tiles, int origin, int stampColumns, int stampRows) {
    const int sheetColumns = std::max(1, tiles.Columns());
    const int originColumn = origin % sheetColumns;
    const int originRow = origin / sheetColumns;
    std::vector<int> frames;
    frames.reserve(static_cast<std::size_t>(std::max(stampColumns, 1) * std::max(stampRows, 1)));
    for (int row = 0; row < stampRows; ++row) {
        for (int column = 0; column < stampColumns; ++column) {
            const int sheetColumn = originColumn + column;
            const int frame = (originRow + row) * sheetColumns + sheetColumn;
            if (sheetColumn >= sheetColumns || frame < 0 || frame >= tiles.FrameCount()) {
                frames.push_back(-1);
            } else {
                frames.push_back(frame);
            }
        }
    }
    return frames;
}

}  // namespace

void Editor::PaintTilemap() {
    if (m_Playing || m_ViewportMode == ViewportMode::View3D || m_ActiveHandle != GizmoHandle::None) {
        m_PaintButton = -1;
        m_StampPlaced = false;
        return;
    }

    hyko::Entity* entity = m_Scene.Find(m_Selected);
    const hyko::SpriteAsset* tiles = entity != nullptr && entity->tilemap ? m_Resources.Get(entity->tilemap->asset) : nullptr;
    if (entity == nullptr || !entity->tilemap || tiles == nullptr || entity->tilemap->tileSize <= 0.0f) {
        m_PaintButton = -1;
        m_StampPlaced = false;
        return;
    }
    hyko::TilemapComponent& map = *entity->tilemap;

    int cellX = 0;
    int cellY = 0;
    if (SelectedTileCell(cellX, cellY)) {
        m_PaintCellX = cellX;
        m_PaintCellY = cellY;
        m_PaintHasCell = true;
    } else {
        m_PaintHasCell = false;
    }

    const bool inside = MouseInViewport();
    const auto finishStroke = [this, &map, tiles]() {
        const bool erase = m_PaintButton == 1;
        const bool autotile = !erase && map.autoTile && !map.rules.empty() &&
            (m_TileTool == TileTool::Brush || m_TileTool == TileTool::Rectangle || m_TileTool == TileTool::Bucket);
        const int rule = map.rules.empty() ? 0 : std::clamp(m_ActiveRule, 0, static_cast<int>(map.rules.size()) - 1);
        if (m_TileTool == TileTool::Rectangle) {
            BeginPaintCapture();
            if (erase) {
                hyko::FillRect(map, m_PaintAnchorX, m_PaintAnchorY, m_PaintCellX, m_PaintCellY, -1);
            } else if (autotile) {
                hyko::FillRectTerrain(map, m_PaintAnchorX, m_PaintAnchorY, m_PaintCellX, m_PaintCellY, rule);
            } else if (m_StampColumns > 1 || m_StampRows > 1) {
                hyko::FillRectStamp(
                    map,
                    m_PaintAnchorX,
                    m_PaintAnchorY,
                    m_PaintCellX,
                    m_PaintCellY,
                    StampFrames(*tiles, m_StampFrame, m_StampColumns, m_StampRows),
                    m_StampColumns,
                    m_StampRows);
            } else if (tiles->FrameCount() > 0) {
                hyko::FillRect(map, m_PaintAnchorX, m_PaintAnchorY, m_PaintCellX, m_PaintCellY, std::clamp(m_BrushFrame, 0, tiles->FrameCount() - 1));
            }
        } else if (m_TileTool == TileTool::Bucket) {
            BeginPaintCapture();
            if (erase || !autotile) {
                const int frame = erase || tiles->FrameCount() <= 0 ? -1 : std::clamp(m_BrushFrame, 0, tiles->FrameCount() - 1);
                hyko::FloodFill(map, m_PaintAnchorX, m_PaintAnchorY, frame);
            } else {
                hyko::FloodFillTerrain(map, m_PaintAnchorX, m_PaintAnchorY, rule);
            }
        }
    };

    if (m_Panning || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        m_PaintButton = -1;
        m_StampPlaced = false;
    } else if (m_PaintButton == 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        finishStroke();
        m_PaintButton = -1;
        m_StampPlaced = false;
    } else if (m_PaintButton == 1 && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        finishStroke();
        m_PaintButton = -1;
        m_StampPlaced = false;
    } else if (m_PaintButton < 0 && m_ViewportHovered && inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        m_PaintButton = 0;
        m_PaintAnchorX = cellX;
        m_PaintAnchorY = cellY;
        m_StampPlaced = false;
    } else if (m_PaintButton < 0 && m_ViewportHovered && inside && TileEraseActive()) {
        m_PaintButton = 1;
        m_PaintAnchorX = cellX;
        m_PaintAnchorY = cellY;
        m_StampPlaced = false;
    }

    if (m_PaintButton < 0 || !m_PaintHasCell) {
        return;
    }

    const bool erase = m_PaintButton == 1;
    const bool autotile = !erase && map.autoTile && !map.rules.empty() &&
        (m_TileTool == TileTool::Brush || m_TileTool == TileTool::Rectangle || m_TileTool == TileTool::Bucket);
    const int rule = map.rules.empty() ? 0 : std::clamp(m_ActiveRule, 0, static_cast<int>(map.rules.size()) - 1);
    const int frame = tiles->FrameCount() > 0 ? std::clamp(m_BrushFrame, 0, tiles->FrameCount() - 1) : -1;

    if (m_TileTool == TileTool::Eyedropper && !erase) {
        const int picked = map.Get(m_PaintAnchorX, m_PaintAnchorY);
        if (picked >= 0) {
            m_BrushFrame = picked;
            m_StampFrame = picked;
            m_StampColumns = 1;
            m_StampRows = 1;
        }
        const int terrain = map.TerrainAt(m_PaintAnchorX, m_PaintAnchorY);
        if (terrain >= 0) {
            m_ActiveRule = terrain;
        }
        return;
    }

    if (m_TileTool == TileTool::Rectangle || m_TileTool == TileTool::Bucket) {
        BeginPaintCapture();
        return;
    }

    BeginPaintCapture();
    if (m_TileTool == TileTool::Stamp) {
        const int stampColumns = std::max(1, m_StampColumns);
        const int stampRows = std::max(1, m_StampRows);
        const int columnStep = FloorDiv(cellX - m_PaintAnchorX, stampColumns);
        const int rowStep = FloorDiv(m_PaintAnchorY - cellY, stampRows);
        const int anchorX = m_PaintAnchorX + columnStep * stampColumns;
        const int anchorY = m_PaintAnchorY - rowStep * stampRows;
        if (m_StampPlaced && anchorX == m_StampLastX && anchorY == m_StampLastY) {
            return;
        }
        m_StampPlaced = true;
        m_StampLastX = anchorX;
        m_StampLastY = anchorY;
        if (erase) {
            hyko::FillRect(map, anchorX, anchorY, anchorX + stampColumns - 1, anchorY - stampRows + 1, -1);
        } else {
            hyko::Stamp(map, anchorX, anchorY, StampFrames(*tiles, m_StampFrame, stampColumns, stampRows), stampColumns, stampRows);
        }
        return;
    }

    if (erase) {
        hyko::EraseCell(map, cellX, cellY);
    } else if (autotile) {
        hyko::PaintTerrain(map, cellX, cellY, rule);
    } else {
        hyko::PaintCell(map, cellX, cellY, frame);
    }
}

void Editor::DrawTilePreview() {
    if (m_Playing || m_ViewportMode != ViewportMode::View2D || !m_PaintHasCell) {
        return;
    }
    const hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr || !entity->tilemap || entity->tilemap->tileSize <= 0.0f) {
        return;
    }
    const hyko::TilemapComponent& map = *entity->tilemap;
    const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity->id);
    const auto corner = [&](int x, int y) {
        const glm::vec4 point = world.matrix * glm::vec4(x * map.tileSize, y * map.tileSize, 0.0f, 1.0f);
        const glm::vec2 screen = WorldToViewport(glm::vec2(point));
        return ImVec2(screen.x, screen.y);
    };
    const auto quad = [&](int x0, int y0, int x1, int y1, ImU32 fill, ImU32 line) {
        const ImVec2 a = corner(x0, y0);
        const ImVec2 b = corner(x1, y0);
        const ImVec2 c = corner(x1, y1);
        const ImVec2 d = corner(x0, y1);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(ImVec2(m_ViewportMin.x, m_ViewportMin.y), ImVec2(m_ViewportMax.x, m_ViewportMax.y), true);
        draw->AddQuadFilled(a, b, c, d, fill);
        draw->AddQuad(a, b, c, d, line, 1.5f);
        draw->PopClipRect();
    };

    int x0 = m_PaintCellX;
    int y0 = m_PaintCellY;
    int x1 = x0 + 1;
    int y1 = y0 + 1;
    if (m_TileTool == TileTool::Rectangle && m_PaintButton >= 0) {
        x0 = std::min(m_PaintAnchorX, m_PaintCellX);
        y0 = std::min(m_PaintAnchorY, m_PaintCellY);
        x1 = std::max(m_PaintAnchorX, m_PaintCellX) + 1;
        y1 = std::max(m_PaintAnchorY, m_PaintCellY) + 1;
    } else if (m_TileTool == TileTool::Stamp) {
        int anchorX = m_PaintCellX;
        int anchorY = m_PaintCellY;
        if (m_PaintButton >= 0) {
            const int stampColumns = std::max(1, m_StampColumns);
            const int stampRows = std::max(1, m_StampRows);
            const int columnStep = FloorDiv(m_PaintCellX - m_PaintAnchorX, stampColumns);
            const int rowStep = FloorDiv(m_PaintAnchorY - m_PaintCellY, stampRows);
            anchorX = m_PaintAnchorX + columnStep * stampColumns;
            anchorY = m_PaintAnchorY - rowStep * stampRows;
        }
        x0 = anchorX;
        x1 = anchorX + std::max(1, m_StampColumns);
        y0 = anchorY - std::max(1, m_StampRows) + 1;
        y1 = anchorY + 1;
    }
    quad(x0, y0, x1, y1, IM_COL32(80, 180, 255, 48), IM_COL32(80, 200, 255, 220));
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
            ImGui::SetTooltip("Move (W). Hold Ctrl to snap to the grid. Right-drag to pan, scroll to zoom.");
        }
        ImGui::SameLine();
        if (ToolbarIcon("rotate", rotateTone, DrawRotateIcon)) {
            m_GizmoMode = GizmoMode::Rotate;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Rotate (E). Hold Ctrl to snap by the rotation step.");
        }
        ImGui::SameLine();
        if (ToolbarIcon("scale", scaleTone, DrawScaleIcon)) {
            m_GizmoMode = GizmoMode::Scale;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Scale (R). Hold Shift to keep X and Y equal. Hold Ctrl to snap.");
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
        const hyko::Entity* tileEntity = m_Scene.Find(m_Selected);
        const bool tileTools = !m_Playing && m_ViewportMode == ViewportMode::View2D && tileEntity != nullptr && tileEntity->tilemap;
        const char* toolLabels[] = {"Brush", "Rect", "Fill", "Pick", "Stamp"};
        const char* toolTips[] = {
            "Paint one tile. Ctrl+right-click erases.",
            "Drag a rectangle. A multi-tile selection is tiled across it.",
            "Fill a connected region.",
            "Pick the tile under the cursor.",
            "Stamp the palette selection. Dragging tiles the stamp.",
        };
        const TileTool toolValues[] = {TileTool::Brush, TileTool::Rectangle, TileTool::Bucket, TileTool::Eyedropper, TileTool::Stamp};
        const ImGuiStyle& style = ImGui::GetStyle();
        float toolsWidth = 0.0f;
        if (tileTools) {
            for (const char* label : toolLabels) {
                toolsWidth += ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f + style.ItemSpacing.x;
            }
        }
        const char* viewModeLabels[] = {"Lit", "Unlit", "Wireframe", "Normals", "Lighting Only"};
        const char* viewModeTips[] = {
            "Full PBR lighting, shadows, IBL, and 2D lighting.",
            "Flat albedo and emissive without lighting or shadows.",
            "Render geometry in wireframe mode.",
            "Visualize world-space surface normals.",
            "Show lighting and shadows on a neutral white surface.",
        };
        const hyko::ViewMode viewModeValues[] = {
            hyko::ViewMode::Lit,
            hyko::ViewMode::Unlit,
            hyko::ViewMode::Wireframe,
            hyko::ViewMode::Normals,
            hyko::ViewMode::LightingOnly,
        };
        const int currentModeIndex = std::clamp(static_cast<int>(m_ViewMode), 0, 4);
        const float viewModeWidth =
            ImGui::CalcTextSize("Lighting Only").x + style.FramePadding.x * 2.0f + ImGui::GetFrameHeight();
        const float rightWidth = toolsWidth + viewModeWidth;
        const float modeX = ImGui::GetWindowWidth() - rightWidth - style.WindowPadding.x;
        if (modeX > ImGui::GetCursorPosX()) {
            ImGui::SameLine(modeX);
        } else {
            ImGui::SameLine();
        }
        if (tileTools) {
            for (int index = 0; index < 5; ++index) {
                if (ToolButton(toolLabels[index], m_TileTool == toolValues[index])) {
                    m_TileTool = toolValues[index];
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", toolTips[index]);
                }
                ImGui::SameLine();
            }
        }
        ImGui::SetNextItemWidth(viewModeWidth);
        if (ImGui::BeginCombo("##ViewMode", viewModeLabels[currentModeIndex])) {
            for (int index = 0; index < 5; ++index) {
                const bool selected = m_ViewMode == viewModeValues[index];
                if (ImGui::Selectable(viewModeLabels[index], selected)) {
                    m_ViewMode = viewModeValues[index];
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", viewModeTips[index]);
                }
                if (selected) {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Viewport shading mode (%s)", viewModeLabels[currentModeIndex]);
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
                DrawLightGizmos();
                DrawSceneGizmoIconsAndVolumes();
                if (m_ViewportMode == ViewportMode::View2D) {
                    DrawGizmos();
                    DrawTilePreview();
                    if (imageClicked && !m_HandledViewportClick && m_ActiveHandle == GizmoHandle::None && !m_Panning &&
                        m_Marquee == MarqueeState::None) {
                        if (TilemapOwnsViewport()) {
                            OnViewportClick();
                        } else {
                            const ImVec2 mouse = ImGui::GetMousePos();
                            const GizmoHandle gizmo = PickGizmo(BuildGizmoLayout(), glm::vec2(mouse.x, mouse.y));
                            if (gizmo != GizmoHandle::None) {
                                BeginGizmoDrag(gizmo);
                            } else {
                                BeginMarquee();
                            }
                        }
                    }
                } else {
                    DrawGizmo3D();
                    const bool navigating = m_Panning || m_Orbiting || m_Flying || ImGui::GetIO().KeyAlt;
                    if (imageClicked && !m_UsingGizmo3D && !ImGuizmo::IsOver() && !navigating &&
                        m_Marquee == MarqueeState::None) {
                        BeginMarquee();
                    }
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
    if (m_Scene.PostProcess().pixelScale > 1) {
        glm::vec2 local(0.0f);
        glm::vec2 scenePixels(0.0f);
        if (!PixelSceneCursor(local, scenePixels)) {
            return false;
        }
        return m_Camera.ScreenToWorld(local, scenePixels, out);
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const glm::vec2 local(mouse.x - m_ViewportMin.x, mouse.y - m_ViewportMin.y);
    return m_Camera.ScreenToWorld(local, glm::vec2(viewW, viewH), out);
}

bool Editor::PixelSceneCursor(glm::vec2& localTopLeft, glm::vec2& scenePixels) const {
    if (m_Scene.PostProcess().pixelScale <= 1 || m_Post.SceneWidth() <= 0 || m_Post.SceneHeight() <= 0) {
        return false;
    }
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    const int framebufferWidth = m_Framebuffer.Width();
    const int framebufferHeight = m_Framebuffer.Height();
    if (viewW <= 0.0f || viewH <= 0.0f || framebufferWidth <= 0 || framebufferHeight <= 0) {
        return false;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const float framebufferX = (mouse.x - m_ViewportMin.x) / viewW * static_cast<float>(framebufferWidth);
    const float framebufferY = (mouse.y - m_ViewportMin.y) / viewH * static_cast<float>(framebufferHeight);
    float sceneX = 0.0f;
    float sceneY = 0.0f;
    scenePixels = glm::vec2(static_cast<float>(m_Post.SceneWidth()), static_cast<float>(m_Post.SceneHeight()));
    if (!m_Post.MapToScene(framebufferX, framebufferY, framebufferHeight, sceneX, sceneY)) {
        localTopLeft = glm::vec2(0.0f);
        return false;
    }
    localTopLeft = glm::vec2(sceneX, sceneY);
    return true;
}

void Editor::PresentWidgetRect(glm::vec2& origin, glm::vec2& size) const {
    origin = m_ViewportMin;
    size = glm::vec2(m_ViewportMax.x - m_ViewportMin.x, m_ViewportMax.y - m_ViewportMin.y);
    if (m_Scene.PostProcess().pixelScale <= 1 || size.x <= 0.0f || size.y <= 0.0f) {
        return;
    }
    const int framebufferWidth = m_Framebuffer.Width();
    const int framebufferHeight = m_Framebuffer.Height();
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        return;
    }
    int presentX = 0;
    int presentY = 0;
    int presentWidth = 0;
    int presentHeight = 0;
    m_Post.PresentRect(presentX, presentY, presentWidth, presentHeight);
    if (presentWidth <= 0 || presentHeight <= 0) {
        return;
    }
    const float scaleX = size.x / static_cast<float>(framebufferWidth);
    const float scaleY = size.y / static_cast<float>(framebufferHeight);
    origin.x += static_cast<float>(presentX) * scaleX;
    origin.y += (static_cast<float>(framebufferHeight) - static_cast<float>(presentY + presentHeight)) * scaleY;
    size = glm::vec2(static_cast<float>(presentWidth) * scaleX, static_cast<float>(presentHeight) * scaleY);
}

void Editor::DrawGroundGrid() {
    hyko::Shader* shader = m_Resources.Get(m_GridShader);
    if (shader == nullptr || !shader->IsValid() || m_GridVao == 0) {
        return;
    }
    int width = m_Post.SceneWidth();
    int height = m_Post.SceneHeight();
    if (width <= 0 || height <= 0) {
        width = m_Framebuffer.Width();
        height = m_Framebuffer.Height();
    }
    if (width <= 0 || height <= 0) {
        return;
    }
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    shader->Bind();
    shader->SetMat4("u_InverseViewProjection", glm::inverse(m_Camera.ViewProjection()));
    shader->SetVec4("u_CameraPosition", glm::vec4(m_Camera.Position(), 1.0f));
    shader->SetVec4("u_Viewport", glm::vec4(static_cast<float>(width), static_cast<float>(height), 0.0f, 0.0f));
    const glm::vec4 color(m_GridColor[0], m_GridColor[1], m_GridColor[2], m_GridColor[3]);
    shader->SetVec4("u_Color", color);
    shader->SetFloat("u_GridStep", std::max(m_GridStep, 0.0001f));
    glBindVertexArray(m_GridVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
}

void Editor::DrawGrid() {
    const float halfH = m_Camera.OrthographicSize();
    const float halfW = m_Camera.HalfWidth();
    const glm::vec2 center(m_Camera.Position());
    const float viewW = halfW * 2.0f;
    const float viewH = halfH * 2.0f;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return;
    }

    float step = std::max(m_GridStep, 0.0001f);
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

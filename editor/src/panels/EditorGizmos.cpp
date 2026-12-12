#include "Editor.h"

#include "hyko/Mesh.h"
#include "hyko/Navigation3D.h"

#include <imgui.h>
#include <ImGuizmo.h>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat3x3.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace {

constexpr float kPi = 3.14159265f;

float SnapValue(float value, float step) {
    if (step <= 0.0f) {
        return value;
    }
    return std::round(value / step) * step;
}

void DecomposeMatrix(const glm::mat4& matrix, glm::vec3& position, glm::quat& rotation, glm::vec3& scale) {
    position = glm::vec3(matrix[3]);
    glm::vec3 x(matrix[0]);
    glm::vec3 y(matrix[1]);
    glm::vec3 z(matrix[2]);
    scale.x = glm::length(x);
    scale.y = glm::length(y);
    scale.z = glm::length(z);
    constexpr float kEpsilon = 1.0e-8f;
    if (scale.x > kEpsilon) {
        x /= scale.x;
    } else {
        x = glm::vec3(1.0f, 0.0f, 0.0f);
    }
    if (scale.y > kEpsilon) {
        y /= scale.y;
    } else {
        y = glm::vec3(0.0f, 1.0f, 0.0f);
    }
    if (scale.z > kEpsilon) {
        z /= scale.z;
    } else {
        z = glm::vec3(0.0f, 0.0f, 1.0f);
    }
    if (glm::determinant(glm::mat3(x, y, z)) < 0.0f) {
        scale.x = -scale.x;
        x = -x;
    }
    rotation = glm::normalize(glm::quat_cast(glm::mat3(x, y, z)));
}

glm::mat4 ComposeMatrix(const glm::vec3& position, const glm::quat& rotation, const glm::vec3& scale) {
    return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);
}

float Length(const glm::vec2& value) {
    return std::sqrt(value.x * value.x + value.y * value.y);
}

glm::vec2 Normalized(const glm::vec2& value) {
    const float length = Length(value);
    if (length <= 0.0001f) {
        return glm::vec2(1.0f, 0.0f);
    }
    return value / length;
}

float DistanceToSegment(const glm::vec2& point, const glm::vec2& start, const glm::vec2& end) {
    const glm::vec2 span = end - start;
    const float lengthSquared = span.x * span.x + span.y * span.y;
    float t = 0.0f;
    if (lengthSquared > 0.0f) {
        t = ((point.x - start.x) * span.x + (point.y - start.y) * span.y) / lengthSquared;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    return Length(point - (start + span * t));
}

glm::vec2 RotateLocal(const glm::vec2& value, float radians) {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return glm::vec2(c * value.x - s * value.y, s * value.x + c * value.y);
}

glm::vec2 TransformLocal(const hyko::Scene::WorldTransform& world, const glm::vec2& local) {
    const glm::vec2 scaled(local.x * world.scale.x, local.y * world.scale.y);
    return glm::vec2(world.position.x, world.position.y) + RotateLocal(scaled, world.ZRadians());
}

void DrawArrow(ImDrawList* drawList, const glm::vec2& start, const glm::vec2& end, ImU32 color) {
    drawList->AddLine(ImVec2(start.x, start.y), ImVec2(end.x, end.y), color, 2.0f);
    const glm::vec2 direction = Normalized(end - start);
    const glm::vec2 side(-direction.y, direction.x);
    const glm::vec2 base = end - direction * 10.0f;
    drawList->AddTriangleFilled(
        ImVec2(end.x, end.y),
        ImVec2(base.x + side.x * 5.0f, base.y + side.y * 5.0f),
        ImVec2(base.x - side.x * 5.0f, base.y - side.y * 5.0f),
        color);
}

}  // namespace

glm::vec2 Editor::WorldToViewport(const glm::vec2& world) const {
    return WorldToViewport(glm::vec3(world, 0.0f));
}

glm::vec2 Editor::WorldToViewport(const glm::vec3& world) const {
    glm::vec2 origin(0.0f);
    glm::vec2 size(0.0f);
    PresentWidgetRect(origin, size);
    return origin + m_Camera.WorldToScreen(world, size);
}

bool Editor::ProjectToViewport(const glm::vec3& world, glm::vec2& screen) const {
    glm::vec2 origin(0.0f);
    glm::vec2 size(0.0f);
    PresentWidgetRect(origin, size);
    if (size.x <= 0.0f || size.y <= 0.0f) {
        return false;
    }
    const glm::vec4 clip = m_Camera.ViewProjection() * glm::vec4(world, 1.0f);
    if (clip.w <= 1.0e-4f) {
        return false;
    }
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y)) {
        return false;
    }
    screen = origin + glm::vec2((ndc.x * 0.5f + 0.5f) * size.x, (1.0f - (ndc.y * 0.5f + 0.5f)) * size.y);
    return std::isfinite(screen.x) && std::isfinite(screen.y);
}

bool Editor::ClipSegmentToViewport(const glm::vec3& a, const glm::vec3& b, glm::vec2& outA, glm::vec2& outB) const {
    glm::vec2 origin(0.0f);
    glm::vec2 size(0.0f);
    PresentWidgetRect(origin, size);
    if (size.x <= 0.0f || size.y <= 0.0f) {
        return false;
    }
    const glm::mat4 vp = m_Camera.ViewProjection();
    glm::vec4 clipA = vp * glm::vec4(a, 1.0f);
    glm::vec4 clipB = vp * glm::vec4(b, 1.0f);

    // Clip against the OpenGL near plane (z + w >= 0) so points behind the camera never invert.
    const float dA = clipA.w + clipA.z;
    const float dB = clipB.w + clipB.z;
    if (dA < 0.0f && dB < 0.0f) {
        return false;
    }
    if (dA < 0.0f) {
        const float denom = dA - dB;
        if (std::abs(denom) < 1.0e-8f) {
            return false;
        }
        clipA = glm::mix(clipA, clipB, dA / denom);
    } else if (dB < 0.0f) {
        const float denom = dB - dA;
        if (std::abs(denom) < 1.0e-8f) {
            return false;
        }
        clipB = glm::mix(clipB, clipA, dB / denom);
    }

    constexpr float kMinW = 1.0e-4f;
    if (clipA.w < kMinW || clipB.w < kMinW) {
        return false;
    }
    const glm::vec3 ndcA = glm::vec3(clipA) / clipA.w;
    const glm::vec3 ndcB = glm::vec3(clipB) / clipB.w;
    if (!std::isfinite(ndcA.x) || !std::isfinite(ndcA.y) || !std::isfinite(ndcB.x) || !std::isfinite(ndcB.y)) {
        return false;
    }
    outA = origin + glm::vec2((ndcA.x * 0.5f + 0.5f) * size.x, (1.0f - (ndcA.y * 0.5f + 0.5f)) * size.y);
    outB = origin + glm::vec2((ndcB.x * 0.5f + 0.5f) * size.x, (1.0f - (ndcB.y * 0.5f + 0.5f)) * size.y);
    return std::isfinite(outA.x) && std::isfinite(outA.y) && std::isfinite(outB.x) && std::isfinite(outB.y);
}

namespace {

bool RayTriangle(
    const hyko::Ray& ray,
    const glm::vec3& a,
    const glm::vec3& b,
    const glm::vec3& c,
    float& t) {
    const glm::vec3 ab = b - a;
    const glm::vec3 ac = c - a;
    const glm::vec3 p = glm::cross(ray.direction, ac);
    const float determinant = glm::dot(ab, p);
    if (std::abs(determinant) < 1.0e-7f) {
        return false;
    }
    const float inverse = 1.0f / determinant;
    const glm::vec3 s = ray.origin - a;
    const float u = glm::dot(s, p) * inverse;
    if (u < 0.0f || u > 1.0f) {
        return false;
    }
    const glm::vec3 q = glm::cross(s, ab);
    const float v = glm::dot(ray.direction, q) * inverse;
    if (v < 0.0f || u + v > 1.0f) {
        return false;
    }
    t = glm::dot(ac, q) * inverse;
    return t > 1.0e-4f;
}

bool RayAabb(const hyko::Ray& ray, const glm::vec3& boxMin, const glm::vec3& boxMax, float& t) {
    float tMin = 0.0f;
    float tMax = 1.0e9f;
    const float origin[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float direction[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float lower[3] = {boxMin.x, boxMin.y, boxMin.z};
    const float upper[3] = {boxMax.x, boxMax.y, boxMax.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-8f) {
            if (origin[axis] < lower[axis] || origin[axis] > upper[axis]) {
                return false;
            }
            continue;
        }
        float enter = (lower[axis] - origin[axis]) / direction[axis];
        float exit = (upper[axis] - origin[axis]) / direction[axis];
        if (enter > exit) {
            std::swap(enter, exit);
        }
        tMin = std::max(tMin, enter);
        tMax = std::min(tMax, exit);
        if (tMin > tMax) {
            return false;
        }
    }
    if (tMax < 0.0f) {
        return false;
    }
    t = tMin >= 0.0f ? tMin : tMax;
    return true;
}

bool RayMeshBounds(const hyko::Ray& ray, const glm::mat4& world, const hyko::MeshBounds& bounds, float& t) {
    if (std::abs(glm::determinant(world)) < 1.0e-8f) {
        return false;
    }
    const glm::mat4 inverse = glm::inverse(world);
    hyko::Ray local;
    local.origin = glm::vec3(inverse * glm::vec4(ray.origin, 1.0f));
    local.direction = glm::vec3(inverse * glm::vec4(ray.direction, 0.0f));
    if (glm::dot(local.direction, local.direction) < 1.0e-12f) {
        return false;
    }
    float localT = 0.0f;
    if (!RayAabb(local, bounds.min, bounds.max, localT)) {
        return false;
    }
    const glm::vec3 localHit = local.origin + local.direction * localT;
    const glm::vec3 worldHit = glm::vec3(world * glm::vec4(localHit, 1.0f));
    t = glm::dot(worldHit - ray.origin, ray.direction);
    return t >= 0.0f;
}

bool RayQuad(const hyko::Ray& ray, const glm::vec3 corners[4], float& t) {
    float first = 0.0f;
    float second = 0.0f;
    const bool hitA = RayTriangle(ray, corners[0], corners[1], corners[2], first);
    const bool hitB = RayTriangle(ray, corners[0], corners[2], corners[3], second);
    if (!hitA && !hitB) {
        return false;
    }
    t = hitA && hitB ? std::min(first, second) : (hitA ? first : second);
    return true;
}

float ScreenSegment(const glm::vec2& point, const glm::vec2& start, const glm::vec2& end) {
    const glm::vec2 span = end - start;
    const float lengthSquared = span.x * span.x + span.y * span.y;
    float amount = 0.0f;
    if (lengthSquared > 0.0f) {
        amount = glm::clamp(glm::dot(point - start, span) / lengthSquared, 0.0f, 1.0f);
    }
    return glm::length(point - (start + span * amount));
}

}  // namespace

Editor::GizmoLayout Editor::BuildGizmoLayout() const {
    GizmoLayout layout;
    const hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr || !entity->transform) {
        return layout;
    }
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return layout;
    }

    const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity->id);
    const glm::vec2 origin(world.position.x, world.position.y);
    layout.origin = WorldToViewport(origin);
    const glm::vec2 xScreen = WorldToViewport(origin + glm::vec2(1.0f, 0.0f));
    const glm::vec2 yScreen = WorldToViewport(origin + glm::vec2(0.0f, 1.0f));
    layout.axisX = layout.origin + Normalized(xScreen - layout.origin) * 72.0f;
    layout.axisY = layout.origin + Normalized(yScreen - layout.origin) * 72.0f;

    const glm::vec2 localCorners[4] = {
        {-0.5f, -0.5f},
        {0.5f, -0.5f},
        {0.5f, 0.5f},
        {-0.5f, 0.5f},
    };
    for (int corner = 0; corner < 4; ++corner) {
        layout.corners[corner] = WorldToViewport(TransformLocal(world, localCorners[corner]));
    }
    layout.valid = true;
    return layout;
}

Editor::GizmoHandle Editor::PickGizmo(const GizmoLayout& layout, const glm::vec2& mouse) const {
    if (!layout.valid) {
        return GizmoHandle::None;
    }

    constexpr float kPick = 8.0f;
    if (m_GizmoMode == GizmoMode::Translate) {
        if (Length(mouse - layout.origin) <= 10.0f) {
            return GizmoHandle::Center;
        }
        const float distanceX = DistanceToSegment(mouse, layout.origin, layout.axisX);
        const float distanceY = DistanceToSegment(mouse, layout.origin, layout.axisY);
        if (distanceX <= kPick && distanceX <= distanceY) {
            return GizmoHandle::AxisX;
        }
        if (distanceY <= kPick) {
            return GizmoHandle::AxisY;
        }
        return GizmoHandle::None;
    }

    if (m_GizmoMode == GizmoMode::Rotate) {
        const float distance = Length(mouse - layout.origin);
        if (std::abs(distance - layout.ringRadius) <= kPick) {
            return GizmoHandle::Ring;
        }
        return GizmoHandle::None;
    }

    GizmoHandle best = GizmoHandle::None;
    float bestDistance = kPick;
    for (int corner = 0; corner < 4; ++corner) {
        const float distance = Length(mouse - layout.corners[corner]);
        if (distance <= bestDistance) {
            bestDistance = distance;
            best = static_cast<GizmoHandle>(static_cast<int>(GizmoHandle::Corner0) + corner);
        }
    }
    return best;
}

void Editor::BeginGizmoDrag(GizmoHandle handle) {
    hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr || !entity->transform) {
        return;
    }
    glm::vec2 mouseWorld(0.0f);
    if (!MouseWorld(mouseWorld)) {
        return;
    }

    const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity->id);
    m_ActiveHandle = handle;
    m_DragStartMouseWorld = mouseWorld;
    m_DragStartEntityWorld = glm::vec2(world.position.x, world.position.y);
    m_DragStartScale = entity->transform->scale;
    m_DragStartRotation = entity->transform->rotation;
    m_DragStartWorldRotation = world.ZRadians();
    m_DragStartAngle = std::atan2(mouseWorld.y - world.position.y, mouseWorld.x - world.position.x);

    const int corner = static_cast<int>(handle) - static_cast<int>(GizmoHandle::Corner0);
    const glm::vec2 localCorners[4] = {
        {-0.5f, -0.5f},
        {0.5f, -0.5f},
        {0.5f, 0.5f},
        {-0.5f, 0.5f},
    };
    if (corner >= 0 && corner < 4) {
        m_DragCorner = localCorners[corner];
    }
    CaptureDragBaselines();
}

void Editor::ApplyGizmoDrag() {
    hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr || !entity->transform) {
        m_ActiveHandle = GizmoHandle::None;
        return;
    }
    glm::vec2 mouseWorld(0.0f);
    if (!MouseWorld(mouseWorld)) {
        return;
    }

    if (m_ActiveHandle == GizmoHandle::Center || m_ActiveHandle == GizmoHandle::AxisX ||
        m_ActiveHandle == GizmoHandle::AxisY) {
        glm::vec2 delta = mouseWorld - m_DragStartMouseWorld;
        if (m_ActiveHandle == GizmoHandle::AxisX) {
            delta.y = 0.0f;
        }
        if (m_ActiveHandle == GizmoHandle::AxisY) {
            delta.x = 0.0f;
        }
        glm::vec2 target = m_DragStartEntityWorld + delta;
        if (ImGui::GetIO().KeyCtrl) {
            const float step = std::max(m_GridStep, 0.0001f);
            if (m_ActiveHandle != GizmoHandle::AxisY) {
                target.x = SnapValue(target.x, step);
            }
            if (m_ActiveHandle != GizmoHandle::AxisX) {
                target.y = SnapValue(target.y, step);
            }
        }
        ApplyTranslationDelta(target - m_DragStartEntityWorld);
        return;
    }

    if (m_ActiveHandle == GizmoHandle::Ring) {
        const float angle = std::atan2(
            mouseWorld.y - m_DragStartEntityWorld.y,
            mouseWorld.x - m_DragStartEntityWorld.x);
        float delta = angle - m_DragStartAngle;
        while (delta > kPi) {
            delta -= 2.0f * kPi;
        }
        while (delta < -kPi) {
            delta += 2.0f * kPi;
        }
        if (ImGui::GetIO().KeyCtrl && m_RotationSnapDegrees > 0.0f) {
            const float step = m_RotationSnapDegrees * (kPi / 180.0f);
            delta = std::round(delta / step) * step;
        }
        ApplyLocalRotationDelta(delta);
        return;
    }

    const int corner = static_cast<int>(m_ActiveHandle) - static_cast<int>(GizmoHandle::Corner0);
    if (corner < 0 || corner > 3) {
        return;
    }

    const glm::vec2 fromCenter = RotateLocal(mouseWorld - m_DragStartEntityWorld, -m_DragStartWorldRotation);
    const hyko::Scene::WorldTransform parent = m_Scene.GetWorldTransform(entity->parent);
    glm::vec2 worldScale(parent.scale.x * m_DragStartScale.x, parent.scale.y * m_DragStartScale.y);
    if (m_DragCorner.x != 0.0f) {
        worldScale.x = fromCenter.x / m_DragCorner.x;
    }
    if (m_DragCorner.y != 0.0f) {
        worldScale.y = fromCenter.y / m_DragCorner.y;
    }

    glm::vec2 localScale = worldScale;
    if (parent.scale.x != 0.0f) {
        localScale.x = worldScale.x / parent.scale.x;
    }
    if (parent.scale.y != 0.0f) {
        localScale.y = worldScale.y / parent.scale.y;
    }
    if (ImGui::GetIO().KeyShift) {
        const float value = std::abs(m_DragCorner.x) >= std::abs(m_DragCorner.y) ? localScale.x : localScale.y;
        localScale.x = value;
        localScale.y = value;
    }
    if (ImGui::GetIO().KeyCtrl) {
        const float step = std::max(m_GridStep, 0.0001f);
        localScale.x = SnapValue(localScale.x, step);
        localScale.y = SnapValue(localScale.y, step);
    }
    if (std::abs(localScale.x) < 0.01f) {
        localScale.x = std::copysign(0.01f, localScale.x == 0.0f ? 1.0f : localScale.x);
    }
    if (std::abs(localScale.y) < 0.01f) {
        localScale.y = std::copysign(0.01f, localScale.y == 0.0f ? 1.0f : localScale.y);
    }
    glm::vec2 ratio(1.0f);
    if (std::abs(m_DragStartScale.x) > 1.0e-6f) {
        ratio.x = localScale.x / m_DragStartScale.x;
    }
    if (std::abs(m_DragStartScale.y) > 1.0e-6f) {
        ratio.y = localScale.y / m_DragStartScale.y;
    }
    ApplyLocalScaleRatio(ratio);
}

void Editor::UpdateGizmos() {
    m_HandledViewportClick = false;
    if (m_Playing) {
        m_ActiveHandle = GizmoHandle::None;
        CancelMarquee();
        return;
    }
    if ((m_ViewportHovered || m_ViewportFocused) && !ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            DestroySelection();
            m_ActiveHandle = GizmoHandle::None;
            CancelMarquee();
            return;
        }
    }
    const bool flyKeys = m_ViewportMode == ViewportMode::View3D &&
        (m_Flying || ImGui::IsMouseDown(ImGuiMouseButton_Right));
    if (m_ViewportHovered && !ImGui::GetIO().WantTextInput && !flyKeys) {
        if (ImGui::IsKeyPressed(ImGuiKey_W)) {
            m_GizmoMode = GizmoMode::Translate;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_E)) {
            m_GizmoMode = GizmoMode::Rotate;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_R)) {
            m_GizmoMode = GizmoMode::Scale;
        }
    }

    if (m_ActiveHandle != GizmoHandle::None) {
        CancelMarquee();
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_ActiveHandle = GizmoHandle::None;
        } else {
            ApplyGizmoDrag();
        }
        return;
    }

    if (m_Marquee != MarqueeState::None) {
        UpdateMarquee();
        m_HandledViewportClick = true;
        return;
    }

    if (m_ViewportMode == ViewportMode::View3D || m_PaintButton >= 0 || m_Panning || m_Orbiting || m_Flying ||
        !m_ViewportHovered || !MouseInViewport()) {
        return;
    }
    if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        return;
    }

    const ImVec2 mouse = ImGui::GetMousePos();
    const GizmoHandle gizmo = PickGizmo(BuildGizmoLayout(), glm::vec2(mouse.x, mouse.y));
    m_HandledViewportClick = true;
    if (gizmo != GizmoHandle::None) {
        BeginGizmoDrag(gizmo);
        return;
    }
    if (TilemapOwnsViewport()) {
        OnViewportClick();
        return;
    }
    BeginMarquee();
}

void Editor::OnViewportClick() {
    if (m_Playing) {
        return;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const GizmoHandle gizmo = PickGizmo(BuildGizmoLayout(), glm::vec2(mouse.x, mouse.y));
    if (gizmo != GizmoHandle::None) {
        BeginGizmoDrag(gizmo);
        return;
    }
    ApplyViewportPick(!TilemapOwnsViewport());
}

void Editor::ClickSelect() {
    ApplyViewportPick(true);
}

bool Editor::TilemapOwnsViewport() const {
    if (m_Playing || m_ViewportMode != ViewportMode::View2D) {
        return false;
    }
    const hyko::Entity* entity = m_Scene.Find(m_Selected);
    return entity != nullptr && entity->tilemap.has_value();
}

void Editor::ApplyViewportPick(bool clearOnMiss) {
    hyko::EntityId picked = m_ShowGizmoIcons ? PickGizmoIcon() : hyko::kNullEntity;
    if (picked == hyko::kNullEntity) {
        if (m_ViewportMode == ViewportMode::View3D) {
            picked = PickEntity3D();
        } else {
            glm::vec2 world(0.0f);
            if (MouseWorld(world)) {
                picked = PickEntityAt(world);
            }
        }
    }

    const ImGuiIO& io = ImGui::GetIO();
    if (picked == hyko::kNullEntity) {
        if (clearOnMiss && !io.KeyCtrl && !io.KeyShift) {
            ClearSelection();
        }
        return;
    }
    if (io.KeyCtrl) {
        ToggleSelected(picked);
        return;
    }
    if (io.KeyShift) {
        AddSelected(picked);
        return;
    }
    if (picked != m_Selected || m_Selection.size() != 1) {
        SelectOnly(picked);
    }
}

void Editor::BeginMarquee() {
    const ImVec2 mouse = ImGui::GetMousePos();
    m_Marquee = MarqueeState::Pending;
    m_MarqueeAnchor = glm::vec2(mouse.x, mouse.y);
    m_MarqueeCurrent = m_MarqueeAnchor;
    m_MarqueeShift = ImGui::GetIO().KeyShift;
    m_MarqueeCtrl = ImGui::GetIO().KeyCtrl;
    m_MarqueeBase = m_Selection;
}

void Editor::CancelMarquee() {
    m_Marquee = MarqueeState::None;
    m_MarqueeBase.clear();
}

void Editor::UpdateMarquee() {
    if (m_Playing || m_Panning || m_Orbiting || m_Flying) {
        CancelMarquee();
        return;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    m_MarqueeCurrent = glm::vec2(mouse.x, mouse.y);
    if (m_Marquee == MarqueeState::Pending) {
        const glm::vec2 delta = m_MarqueeCurrent - m_MarqueeAnchor;
        if (delta.x * delta.x + delta.y * delta.y >= 16.0f) {
            m_Marquee = MarqueeState::Active;
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        FinishMarquee();
    }
}

void Editor::FinishMarquee() {
    const bool box = m_Marquee == MarqueeState::Active;
    const bool shift = m_MarqueeShift;
    const bool ctrl = m_MarqueeCtrl;
    const glm::vec2 anchor = m_MarqueeAnchor;
    const glm::vec2 current = m_MarqueeCurrent;
    const std::vector<hyko::EntityId> base = m_MarqueeBase;
    m_Marquee = MarqueeState::None;
    m_MarqueeBase.clear();
    if (!box) {
        ApplyViewportPick(true);
        return;
    }

    const glm::vec2 rectMin(std::min(anchor.x, current.x), std::min(anchor.y, current.y));
    const glm::vec2 rectMax(std::max(anchor.x, current.x), std::max(anchor.y, current.y));
    std::vector<hyko::EntityId> hits;
    std::unordered_set<hyko::EntityId> seen;
    const auto consider = [&](hyko::EntityId id) {
        if (!seen.insert(id).second) {
            return;
        }
        glm::vec2 boundsMin(0.0f);
        glm::vec2 boundsMax(0.0f);
        if (!EntityScreenBounds(id, boundsMin, boundsMax)) {
            return;
        }
        if (boundsMin.x <= rectMax.x && boundsMax.x >= rectMin.x && boundsMin.y <= rectMax.y && boundsMax.y >= rectMin.y) {
            hits.push_back(id);
        }
    };
    for (const hyko::Drawable& drawable : m_Scene.Drawables(m_HiddenLayers)) {
        consider(drawable.id);
    }
    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!m_Scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        if (entity.mesh || entity.camera) {
            consider(entity.id);
        }
    }

    if (ctrl) {
        m_Selection = base;
        if (!IsSelected(m_Selected)) {
            m_Selected = m_Selection.empty() ? hyko::kNullEntity : m_Selection.back();
        }
        for (hyko::EntityId id : hits) {
            ToggleSelected(id);
        }
        return;
    }
    if (shift) {
        m_Selection = base;
        if (!IsSelected(m_Selected)) {
            m_Selected = m_Selection.empty() ? hyko::kNullEntity : m_Selection.back();
        }
        for (hyko::EntityId id : hits) {
            AddSelected(id);
        }
        return;
    }
    if (hits.empty()) {
        ClearSelection();
        return;
    }
    SetSelection(hits, hits.back());
}

hyko::EntityId Editor::PickEntityAt(const glm::vec2& world) const {
    const std::vector<hyko::Drawable> order = m_Scene.Drawables(m_HiddenLayers);
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const hyko::Entity* entity = m_Scene.Find(it->id);
        if (entity == nullptr) {
            continue;
        }
        const glm::vec2 local = m_Scene.WorldToLocal(entity->id, world);
        if (!it->tilemap) {
            if (it->shape && entity->shape && std::abs(local.x) <= 0.5f && std::abs(local.y) <= 0.5f) {
                return entity->id;
            }
            if (entity->sprite && std::abs(local.x) <= 0.5f && std::abs(local.y) <= 0.5f) {
                return entity->id;
            }
            if (it->particles && entity->particles && std::abs(local.x) <= 0.5f && std::abs(local.y) <= 0.5f) {
                return entity->id;
            }
            continue;
        }
        if (!entity->tilemap || entity->tilemap->tileSize <= 0.0f) {
            continue;
        }
        const float width = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->columns);
        const float height = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->rows);
        if (local.x >= 0.0f && local.y >= 0.0f && local.x < width && local.y < height) {
            return entity->id;
        }
    }

    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return hyko::kNullEntity;
    }
    const glm::vec2 pixel = m_Camera.PixelsToWorld(viewW, viewH);
    const float threshold = std::max(pixel.x, pixel.y) * 8.0f;
    hyko::EntityId cameraHit = hyko::kNullEntity;
    float best = threshold;
    for (const hyko::Entity& entity : m_Scene.Entities()) {
        glm::vec2 corners[4];
        if (!CameraViewCorners(entity, corners)) {
            continue;
        }
        float distance = DistanceToSegment(world, corners[0], corners[1]);
        distance = std::min(distance, DistanceToSegment(world, corners[1], corners[2]));
        distance = std::min(distance, DistanceToSegment(world, corners[2], corners[3]));
        distance = std::min(distance, DistanceToSegment(world, corners[3], corners[0]));
        const glm::vec2 center = (corners[0] + corners[2]) * 0.5f;
        distance = std::min(distance, Length(world - center));
        if (distance <= best) {
            best = distance;
            cameraHit = entity.id;
        }
    }
    return cameraHit;
}

namespace {

hyko::Camera MakeEntityCamera(const hyko::Scene& scene, const hyko::Entity& entity, int width, int height) {
    hyko::ViewportPixels pixels = entity.camera->PixelRect(width, height);
    if (pixels.width <= 0 || pixels.height <= 0) {
        pixels.width = std::max(width, 1);
        pixels.height = std::max(height, 1);
    }
    const hyko::Scene::WorldTransform world = scene.GetWorldTransform(entity.id);
    hyko::Camera camera;
    camera.Configure(*entity.camera, world.position, world.rotation, pixels.width, pixels.height);
    return camera;
}

void BuildCameraGizmo(
    const hyko::Scene& scene,
    const hyko::Entity& entity,
    int width,
    int height,
    glm::vec3 corners[8],
    glm::vec3 upTriangle[3]) {
    hyko::Camera preview = MakeEntityCamera(scene, entity, width, height);
    if (preview.Projection() == hyko::ProjectionMode::Perspective) {
        preview.SetClipPlanes(0.08f, 0.55f);
    } else {
        preview.SetOrthographicSize(std::min(preview.OrthographicSize(), 0.4f));
        preview.SetClipPlanes(0.0f, 0.55f);
    }
    preview.FrustumCorners(corners);

    const glm::vec3 topMid = (corners[6] + corners[7]) * 0.5f;
    const glm::vec3 edgeSpan = corners[6] - corners[7];
    const float edgeLen = glm::length(edgeSpan);
    const glm::vec3 upDir = preview.Up();
    const float gap = std::max(0.02f, edgeLen * 0.05f);
    upTriangle[0] = topMid - edgeSpan * 0.22f + upDir * gap;
    upTriangle[1] = topMid + edgeSpan * 0.22f + upDir * gap;
    upTriangle[2] = topMid + upDir * (gap + std::max(0.06f, edgeLen * 0.20f));
}

}  // namespace

bool Editor::CameraViewCorners(const hyko::Entity& entity, glm::vec2 corners[4]) const {
    if (!entity.camera) {
        return false;
    }
    int width = m_Framebuffer.Width();
    int height = m_Framebuffer.Height();
    if (width <= 0 || height <= 0) {
        width = std::max(1, static_cast<int>(m_ViewportMax.x - m_ViewportMin.x));
        height = std::max(1, static_cast<int>(m_ViewportMax.y - m_ViewportMin.y));
    }
    const hyko::Camera camera = MakeEntityCamera(m_Scene, entity, width, height);
    if (entity.camera->projection == hyko::ProjectionMode::Perspective) {
        const hyko::Aabb bounds = camera.ViewBoundsXY();
        corners[0] = {bounds.min.x, bounds.min.y};
        corners[1] = {bounds.max.x, bounds.min.y};
        corners[2] = {bounds.max.x, bounds.max.y};
        corners[3] = {bounds.min.x, bounds.max.y};
        return true;
    }
    glm::vec3 worldCorners[4];
    camera.ViewRectCorners(worldCorners);
    for (int corner = 0; corner < 4; ++corner) {
        corners[corner] = glm::vec2(worldCorners[corner]);
    }
    return true;
}

bool Editor::EntityScreenBounds(hyko::EntityId id, glm::vec2& minOut, glm::vec2& maxOut) const {
    const hyko::Entity* entity = m_Scene.Find(id);
    if (entity == nullptr || !entity->transform || !m_Scene.IsActiveInHierarchy(id)) {
        return false;
    }

    glm::vec3 points[8];
    int count = 0;
    const auto addPoint = [&](const glm::vec3& point) {
        if (count < 8) {
            points[count++] = point;
        }
    };

    const bool flat = entity->sprite || entity->shape || entity->tilemap || entity->particles || entity->text;
    const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(id);
    if (entity->mesh && (m_ViewportMode == ViewportMode::View3D || !flat)) {
        hyko::MeshBounds bounds;
        if (const hyko::Mesh* mesh = m_Resources.Get(entity->mesh->mesh)) {
            bounds = mesh->Bounds();
        } else if (entity->mesh->meshPath.empty()) {
            bounds = hyko::MeshData::PrimitiveBounds(entity->mesh->primitive);
        } else {
            return false;
        }
        const glm::vec3 corner[8] = {
            {bounds.min.x, bounds.min.y, bounds.min.z},
            {bounds.max.x, bounds.min.y, bounds.min.z},
            {bounds.max.x, bounds.max.y, bounds.min.z},
            {bounds.min.x, bounds.max.y, bounds.min.z},
            {bounds.min.x, bounds.min.y, bounds.max.z},
            {bounds.max.x, bounds.min.y, bounds.max.z},
            {bounds.max.x, bounds.max.y, bounds.max.z},
            {bounds.min.x, bounds.max.y, bounds.max.z},
        };
        for (const glm::vec3& local : corner) {
            addPoint(glm::vec3(world.matrix * glm::vec4(local, 1.0f)));
        }
    } else if (flat) {
        glm::vec3 local[4];
        if (entity->tilemap && !entity->sprite && !entity->shape && entity->tilemap->tileSize > 0.0f) {
            const float width = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->columns);
            const float height = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->rows);
            local[0] = {0.0f, 0.0f, 0.0f};
            local[1] = {width, 0.0f, 0.0f};
            local[2] = {width, height, 0.0f};
            local[3] = {0.0f, height, 0.0f};
        } else {
            local[0] = {-0.5f, -0.5f, 0.0f};
            local[1] = {0.5f, -0.5f, 0.0f};
            local[2] = {0.5f, 0.5f, 0.0f};
            local[3] = {-0.5f, 0.5f, 0.0f};
        }
        for (const glm::vec3& point : local) {
            addPoint(glm::vec3(world.matrix * glm::vec4(point, 1.0f)));
        }
    } else if (entity->camera) {
        if (m_ViewportMode == ViewportMode::View3D) {
            int width = m_Framebuffer.Width();
            int height = m_Framebuffer.Height();
            if (width <= 0 || height <= 0) {
                width = std::max(1, static_cast<int>(m_ViewportMax.x - m_ViewportMin.x));
                height = std::max(1, static_cast<int>(m_ViewportMax.y - m_ViewportMin.y));
            }
            glm::vec3 corners[8];
            glm::vec3 upTriangle[3];
            BuildCameraGizmo(m_Scene, *entity, width, height, corners, upTriangle);
            for (const glm::vec3& corner : corners) {
                addPoint(corner);
            }
        } else {
            glm::vec2 corners[4];
            if (!CameraViewCorners(*entity, corners)) {
                return false;
            }
            for (const glm::vec2& corner : corners) {
                addPoint(glm::vec3(corner, 0.0f));
            }
        }
    } else {
        return false;
    }

    bool any = false;
    for (int index = 0; index < count; ++index) {
        glm::vec2 screen(0.0f);
        if (!ProjectToViewport(points[index], screen)) {
            continue;
        }
        if (!any) {
            minOut = screen;
            maxOut = screen;
            any = true;
        } else {
            minOut = glm::min(minOut, screen);
            maxOut = glm::max(maxOut, screen);
        }
    }
    return any;
}

void Editor::CaptureDragBaselines() {
    m_DragBaselines.clear();
    for (hyko::EntityId id : GizmoTargets()) {
        const hyko::Entity* entity = m_Scene.Find(id);
        if (entity == nullptr || !entity->transform) {
            continue;
        }
        TransformBaseline baseline;
        baseline.id = id;
        baseline.localPosition = entity->transform->position;
        baseline.localRotation = entity->transform->rotation;
        baseline.localScale = entity->transform->scale;
        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(id);
        baseline.worldPosition = world.position;
        baseline.worldRotation = world.rotation;
        baseline.worldScale = world.scale;
        m_DragBaselines.push_back(baseline);
    }
}

void Editor::ApplyTranslationDelta(const glm::vec2& worldDelta) {
    if (m_DragBaselines.empty()) {
        CaptureDragBaselines();
    }
    for (const TransformBaseline& baseline : m_DragBaselines) {
        hyko::Entity* entity = m_Scene.Find(baseline.id);
        if (entity == nullptr || !entity->transform) {
            continue;
        }
        glm::vec3 world = baseline.worldPosition;
        world.x += worldDelta.x;
        world.y += worldDelta.y;
        entity->transform->position = m_Scene.WorldToLocal(entity->parent, world);
    }
}

void Editor::ApplyLocalRotationDelta(float radians) {
    const glm::quat delta = glm::angleAxis(radians, glm::vec3(0.0f, 0.0f, 1.0f));
    if (m_DragBaselines.empty()) {
        CaptureDragBaselines();
    }
    for (const TransformBaseline& baseline : m_DragBaselines) {
        hyko::Entity* entity = m_Scene.Find(baseline.id);
        if (entity == nullptr || !entity->transform) {
            continue;
        }
        entity->transform->rotation = baseline.localRotation * delta;
    }
}

void Editor::ApplyLocalScaleRatio(const glm::vec2& ratio) {
    if (m_DragBaselines.empty()) {
        CaptureDragBaselines();
    }
    const bool snap = ImGui::GetIO().KeyCtrl;
    const float step = std::max(m_GridStep, 0.0001f);
    for (const TransformBaseline& baseline : m_DragBaselines) {
        hyko::Entity* entity = m_Scene.Find(baseline.id);
        if (entity == nullptr || !entity->transform) {
            continue;
        }
        glm::vec3 scale = baseline.localScale;
        scale.x *= ratio.x;
        scale.y *= ratio.y;
        if (snap) {
            scale.x = SnapValue(scale.x, step);
            scale.y = SnapValue(scale.y, step);
        }
        if (std::abs(scale.x) < 0.01f) {
            scale.x = std::copysign(0.01f, scale.x == 0.0f ? 1.0f : scale.x);
        }
        if (std::abs(scale.y) < 0.01f) {
            scale.y = std::copysign(0.01f, scale.y == 0.0f ? 1.0f : scale.y);
        }
        entity->transform->scale = scale;
    }
}

void Editor::ApplyGizmo3D(const glm::mat4& primaryWorld) {
    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale(1.0f);
    DecomposeMatrix(primaryWorld, position, rotation, scale);
    if (m_DragBaselines.empty()) {
        m_Scene.SetWorldTransform(m_Selected, primaryWorld);
        return;
    }

    const auto write = [&](const TransformBaseline& baseline, const glm::vec3& pos, const glm::quat& rot, const glm::vec3& scl) {
        m_Scene.SetWorldTransform(baseline.id, ComposeMatrix(pos, rot, scl));
    };
    if (m_GizmoMode == GizmoMode::Translate) {
        const glm::vec3 delta = position - m_Gizmo3DStartPosition;
        for (const TransformBaseline& baseline : m_DragBaselines) {
            write(baseline, baseline.worldPosition + delta, baseline.worldRotation, baseline.worldScale);
        }
        return;
    }
    if (m_GizmoMode == GizmoMode::Rotate) {
        const glm::quat delta = rotation * glm::inverse(m_Gizmo3DStartRotation);
        for (const TransformBaseline& baseline : m_DragBaselines) {
            write(baseline, baseline.worldPosition, glm::normalize(delta * baseline.worldRotation), baseline.worldScale);
        }
        return;
    }

    glm::vec3 ratio(1.0f);
    if (std::abs(m_Gizmo3DStartScale.x) > 1.0e-6f) {
        ratio.x = scale.x / m_Gizmo3DStartScale.x;
    }
    if (std::abs(m_Gizmo3DStartScale.y) > 1.0e-6f) {
        ratio.y = scale.y / m_Gizmo3DStartScale.y;
    }
    if (std::abs(m_Gizmo3DStartScale.z) > 1.0e-6f) {
        ratio.z = scale.z / m_Gizmo3DStartScale.z;
    }
    const bool snap = ImGui::GetIO().KeyCtrl;
    const float step = std::max(m_GridStep, 0.0001f);
    for (const TransformBaseline& baseline : m_DragBaselines) {
        glm::vec3 scaled = baseline.worldScale * ratio;
        if (snap) {
            scaled.x = SnapValue(scaled.x, step);
            scaled.y = SnapValue(scaled.y, step);
            scaled.z = SnapValue(scaled.z, step);
        }
        write(baseline, baseline.worldPosition, baseline.worldRotation, scaled);
    }
}

void Editor::ApplyBatchInspectorTransform(
    hyko::EntityId id,
    const glm::vec3& positionBefore,
    const glm::quat& rotationBefore,
    const glm::vec3& scaleBefore) {
    if (m_Selection.size() < 2) {
        return;
    }
    const hyko::Entity* primary = m_Scene.Find(id);
    if (primary == nullptr || !primary->transform) {
        return;
    }
    const glm::vec3 positionDelta = primary->transform->position - positionBefore;
    const glm::quat rotationDelta = primary->transform->rotation * glm::inverse(rotationBefore);
    glm::vec3 scaleRatio(1.0f);
    if (std::abs(scaleBefore.x) > 1.0e-6f) {
        scaleRatio.x = primary->transform->scale.x / scaleBefore.x;
    }
    if (std::abs(scaleBefore.y) > 1.0e-6f) {
        scaleRatio.y = primary->transform->scale.y / scaleBefore.y;
    }
    if (std::abs(scaleBefore.z) > 1.0e-6f) {
        scaleRatio.z = primary->transform->scale.z / scaleBefore.z;
    }
    const bool positionChanged = glm::dot(positionDelta, positionDelta) > 1.0e-12f;
    const bool rotationChanged = std::abs(std::abs(rotationDelta.w) - 1.0f) > 1.0e-6f;
    const bool scaleChanged = std::abs(scaleRatio.x - 1.0f) > 1.0e-6f || std::abs(scaleRatio.y - 1.0f) > 1.0e-6f ||
        std::abs(scaleRatio.z - 1.0f) > 1.0e-6f;
    if (!positionChanged && !rotationChanged && !scaleChanged) {
        return;
    }
    for (hyko::EntityId target : GizmoTargets()) {
        if (target == id) {
            continue;
        }
        hyko::Entity* other = m_Scene.Find(target);
        if (other == nullptr || !other->transform) {
            continue;
        }
        if (positionChanged) {
            other->transform->position += positionDelta;
        }
        if (rotationChanged) {
            other->transform->rotation = glm::normalize(rotationDelta * other->transform->rotation);
        }
        if (scaleChanged) {
            other->transform->scale *= scaleRatio;
        }
    }
}

void Editor::DrawHighlight() {
    if (m_Playing) {
        m_HoveredEntity = hyko::kNullEntity;
        return;
    }
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(ImVec2(m_ViewportMin.x, m_ViewportMin.y), ImVec2(m_ViewportMax.x, m_ViewportMax.y), true);

    const auto drawSegment3D = [&](const glm::vec3& a, const glm::vec3& b, ImU32 color, float thickness) {
        glm::vec2 sA(0.0f);
        glm::vec2 sB(0.0f);
        if (ClipSegmentToViewport(a, b, sA, sB)) {
            drawList->AddLine(ImVec2(sA.x, sA.y), ImVec2(sB.x, sB.y), color, thickness);
        }
    };

    const auto drawLoopLocal2D =
        [&](const glm::mat4& matrix, const std::vector<glm::vec2>& local, ImU32 color, float thickness) {
            if (local.size() < 2) {
                return;
            }
            for (std::size_t i = 0; i < local.size(); ++i) {
                const glm::vec2& p0 = local[i];
                const glm::vec2& p1 = local[(i + 1) % local.size()];
                const glm::vec3 w0(matrix * glm::vec4(p0, 0.0f, 1.0f));
                const glm::vec3 w1(matrix * glm::vec4(p1, 0.0f, 1.0f));
                drawSegment3D(w0, w1, color, thickness);
            }
        };

    const auto drawShapeKind = [&](const glm::mat4& matrix, hyko::ShapeKind kind, ImU32 color, float thickness) {
        constexpr float kTwoPi = 6.28318530718f;
        constexpr float kHalfPi = 1.57079632679f;
        std::vector<glm::vec2> pts;
        switch (kind) {
        case hyko::ShapeKind::Square:
            pts = {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}};
            break;
        case hyko::ShapeKind::Circle:
            pts.reserve(36);
            for (int i = 0; i < 36; ++i) {
                const float angle = (static_cast<float>(i) / 36.0f) * kTwoPi;
                pts.emplace_back(std::cos(angle) * 0.5f, std::sin(angle) * 0.5f);
            }
            break;
        case hyko::ShapeKind::Triangle:
            pts = {{0.0f, 0.5f}, {-0.5f, -0.5f}, {0.5f, -0.5f}};
            break;
        case hyko::ShapeKind::Diamond:
            pts = {{0.0f, -0.5f}, {0.5f, 0.0f}, {0.0f, 0.5f}, {-0.5f, 0.0f}};
            break;
        case hyko::ShapeKind::Hexagon:
            pts.reserve(6);
            for (int i = 0; i < 6; ++i) {
                const float angle = (static_cast<float>(i) / 6.0f) * kTwoPi;
                pts.emplace_back(std::cos(angle) * 0.5f, std::sin(angle) * 0.5f);
            }
            break;
        case hyko::ShapeKind::Star:
            pts.reserve(10);
            for (int i = 0; i < 10; ++i) {
                const float angle = kHalfPi + (static_cast<float>(i) / 10.0f) * kTwoPi;
                const float radius = (i % 2 == 0) ? 0.5f : (0.5f * 0.45f);
                pts.emplace_back(std::cos(angle) * radius, std::sin(angle) * radius);
            }
            break;
        }
        drawLoopLocal2D(matrix, pts, color, thickness);
    };

    const auto outline = [&](hyko::EntityId id, ImU32 color, float thickness) {
        const hyko::Entity* entity = m_Scene.Find(id);
        if (entity == nullptr || !entity->transform || !m_Scene.IsActiveInHierarchy(id)) {
            return;
        }
        // 3D meshes are outlined by the GPU stencil silhouette pass in RenderScene().
        if (entity->mesh) {
            return;
        }

        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(id);

        if (entity->sprite) {
            if (entity->sprite->spritePath.empty()) {
                drawShapeKind(world.matrix, entity->sprite->shape, color, thickness);
            } else {
                drawLoopLocal2D(world.matrix, {{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}}, color, thickness);
            }
            return;
        }

        if (entity->shape) {
            drawShapeKind(world.matrix, entity->shape->kind, color, thickness);
            return;
        }

        if (entity->tilemap && entity->tilemap->tileSize > 0.0f) {
            const float width = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->columns);
            const float height = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->rows);
            drawLoopLocal2D(world.matrix, {{0.0f, 0.0f}, {width, 0.0f}, {width, height}, {0.0f, height}}, color, thickness);
            return;
        }

        if (entity->text && !entity->text->text.empty() && entity->text->size > 0.0f) {
            const hyko::TextComponent& text = *entity->text;
            const hyko::Font* font = m_Resources.Get(text.font);
            if (font == nullptr) {
                font = DefaultFont();
            }
            if (font == nullptr) {
                return;
            }
            const glm::vec2 measured = font->Measure(text.text, text.size, text.align);
            if (measured.x <= 0.0f && measured.y <= 0.0f) {
                return;
            }
            glm::vec3 axisX(world.matrix[0]);
            glm::vec3 axisY(world.matrix[1]);
            if (text.billboard) {
                const float spin = glm::roll(world.rotation);
                const float c = std::cos(spin);
                const float s = std::sin(spin);
                const glm::vec3 right = m_Camera.Right();
                const glm::vec3 up = m_Camera.Up();
                axisX = (right * c + up * s) * world.scale.x;
                axisY = (up * c - right * s) * world.scale.y;
            }
            float along = 0.0f;
            if (text.align == hyko::TextAlign::Left) {
                along = measured.x * 0.5f;
            } else if (text.align == hyko::TextAlign::Right) {
                along = -measured.x * 0.5f;
            }
            const float pad = std::max(text.outline, 0.0f) +
                std::max(std::abs(text.shadowOffset.x), std::abs(text.shadowOffset.y));
            const glm::vec3 center = world.position + axisX * along;
            const glm::vec3 halfX = axisX * (measured.x * 0.5f + pad);
            const glm::vec3 halfY = axisY * (measured.y * 0.5f + pad);
            const glm::vec3 corners[4] = {
                center - halfX - halfY,
                center + halfX - halfY,
                center + halfX + halfY,
                center - halfX + halfY,
            };
            for (int i = 0; i < 4; ++i) {
                drawSegment3D(corners[i], corners[(i + 1) % 4], color, thickness);
            }
            return;
        }

        if (entity->particles) {
            const hyko::ParticleEmitterComponent& emitter = *entity->particles;
            constexpr float kTwoPi = 6.28318530718f;
            if (emitter.shape == hyko::ParticleShape::Box) {
                const glm::vec3 h = emitter.shapeSize * 0.5f;
                if (m_ViewportMode == ViewportMode::View3D && h.z > 0.001f) {
                    const glm::vec3 c[8] = {
                        glm::vec3(world.matrix * glm::vec4(-h.x, -h.y, -h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(h.x, -h.y, -h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(h.x, h.y, -h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(-h.x, h.y, -h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(-h.x, -h.y, h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(h.x, -h.y, h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(h.x, h.y, h.z, 1.0f)),
                        glm::vec3(world.matrix * glm::vec4(-h.x, h.y, h.z, 1.0f)),
                    };
                    const int edges[12][2] = {
                        {0, 1}, {1, 2}, {2, 3}, {3, 0},
                        {4, 5}, {5, 6}, {6, 7}, {7, 4},
                        {0, 4}, {1, 5}, {2, 6}, {3, 7},
                    };
                    for (const auto& edge : edges) {
                        drawSegment3D(c[edge[0]], c[edge[1]], color, thickness);
                    }
                } else {
                    drawLoopLocal2D(world.matrix, {{-h.x, -h.y}, {h.x, -h.y}, {h.x, h.y}, {-h.x, h.y}}, color, thickness);
                }
            } else if (emitter.shape == hyko::ParticleShape::Circle ||
                       emitter.shape == hyko::ParticleShape::Sphere ||
                       emitter.shape == hyko::ParticleShape::Hemisphere) {
                const float r = std::max(emitter.shapeRadius, 0.05f);
                std::vector<glm::vec2> pts;
                pts.reserve(32);
                for (int i = 0; i < 32; ++i) {
                    const float angle = (static_cast<float>(i) / 32.0f) * kTwoPi;
                    pts.emplace_back(std::cos(angle) * r, std::sin(angle) * r);
                }
                drawLoopLocal2D(world.matrix, pts, color, thickness);
                if (m_ViewportMode == ViewportMode::View3D &&
                    (emitter.shape == hyko::ParticleShape::Sphere || emitter.shape == hyko::ParticleShape::Hemisphere)) {
                    for (int i = 0; i < 32; ++i) {
                        const float a0 = (static_cast<float>(i) / 32.0f) * kTwoPi;
                        const float a1 = (static_cast<float>(i + 1) / 32.0f) * kTwoPi;
                        const glm::vec3 p0(world.matrix * glm::vec4(std::cos(a0) * r, 0.0f, std::sin(a0) * r, 1.0f));
                        const glm::vec3 p1(world.matrix * glm::vec4(std::cos(a1) * r, 0.0f, std::sin(a1) * r, 1.0f));
                        drawSegment3D(p0, p1, color, thickness);
                    }
                }
            } else {
                glm::vec2 center(0.0f);
                if (ProjectToViewport(world.position, center)) {
                    const float r = 7.0f;
                    const ImVec2 diamond[4] = {
                        ImVec2(center.x, center.y - r),
                        ImVec2(center.x + r, center.y),
                        ImVec2(center.x, center.y + r),
                        ImVec2(center.x - r, center.y),
                    };
                    drawList->AddPolyline(diamond, 4, color, ImDrawFlags_Closed, thickness);
                }
            }
            return;
        }

        // Empty entities, cameras, and lights have no 2D/3D shape outline here
        // (cameras and lights already draw dedicated gizmos).
    };

    hyko::EntityId hover = hyko::kNullEntity;
    if (!m_Panning && !m_Orbiting && !m_Flying && m_ActiveHandle == GizmoHandle::None && MouseInViewport()) {
        if (m_ViewportMode == ViewportMode::View3D) {
            hover = PickEntity3D();
        } else {
            glm::vec2 world(0.0f);
            if (MouseWorld(world)) {
                hover = PickEntityAt(world);
            }
        }
    }
    m_HoveredEntity = hover;
    if (hover != hyko::kNullEntity && !IsSelected(hover)) {
        outline(hover, IM_COL32(255, 255, 255, 170), 1.5f);
    }
    for (hyko::EntityId id : m_Selection) {
        if (id == m_Selected) {
            continue;
        }
        outline(id, IM_COL32(255, 196, 64, 150), 1.5f);
    }
    if (m_Selected != hyko::kNullEntity) {
        outline(m_Selected, IM_COL32(255, 196, 64, 240), 2.0f);
    }
    if (m_Marquee == MarqueeState::Active) {
        const ImVec2 rectMin(
            std::min(m_MarqueeAnchor.x, m_MarqueeCurrent.x),
            std::min(m_MarqueeAnchor.y, m_MarqueeCurrent.y));
        const ImVec2 rectMax(
            std::max(m_MarqueeAnchor.x, m_MarqueeCurrent.x),
            std::max(m_MarqueeAnchor.y, m_MarqueeCurrent.y));
        drawList->AddRectFilled(rectMin, rectMax, IM_COL32(90, 170, 255, 45));
        drawList->AddRect(rectMin, rectMax, IM_COL32(140, 200, 255, 230), 0.0f, 0, 1.5f);
    }

    drawList->PopClipRect();
}

void Editor::DrawCameraFrames() {
    if (m_Playing) {
        return;
    }
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return;
    }

    glm::vec2 mouseWorld(0.0f);
    const bool haveMouse = !m_Panning && m_ActiveHandle == GizmoHandle::None && MouseWorld(mouseWorld);
    const glm::vec2 pixel = m_Camera.PixelsToWorld(viewW, viewH);
    const float pick = std::max(pixel.x, pixel.y) * 8.0f;

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(ImVec2(m_ViewportMin.x, m_ViewportMin.y), ImVec2(m_ViewportMax.x, m_ViewportMax.y), true);

    const auto drawFrame = [&](const hyko::Entity& entity) {
        if (m_ViewportMode == ViewportMode::View3D) {
            if (!entity.camera) {
                return;
            }
            int width = m_Framebuffer.Width();
            int height = m_Framebuffer.Height();
            if (width <= 0 || height <= 0) {
                width = std::max(1, static_cast<int>(viewW));
                height = std::max(1, static_cast<int>(viewH));
            }
            glm::vec3 worldCorners[8];
            glm::vec3 upTriangle[3];
            BuildCameraGizmo(m_Scene, entity, width, height, worldCorners, upTriangle);
            const ImVec2 mouse = ImGui::GetMousePos();
            const int edges[12][2] = {
                {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
            };
            glm::vec2 segA[15];
            glm::vec2 segB[15];
            int segCount = 0;
            float nearest = 1.0e9f;
            const auto addSegment = [&](const glm::vec3& a, const glm::vec3& b) {
                glm::vec2 sA(0.0f);
                glm::vec2 sB(0.0f);
                if (!ClipSegmentToViewport(a, b, sA, sB)) {
                    return;
                }
                segA[segCount] = sA;
                segB[segCount] = sB;
                ++segCount;
                nearest = std::min(nearest, ScreenSegment(glm::vec2(mouse.x, mouse.y), sA, sB));
            };
            for (const int (&edge)[2] : edges) {
                addSegment(worldCorners[edge[0]], worldCorners[edge[1]]);
            }
            addSegment(upTriangle[0], upTriangle[1]);
            addSegment(upTriangle[1], upTriangle[2]);
            addSegment(upTriangle[2], upTriangle[0]);
            if (segCount == 0) {
                return;
            }
            const bool selected = IsSelected(entity.id);
            const bool hovered = !m_Panning && !m_Orbiting && !m_Flying && !selected && nearest <= 8.0f;
            ImU32 color = IM_COL32(90, 180, 255, entity.camera->primary ? 230 : 130);
            float thickness = entity.camera->primary ? 2.0f : 1.25f;
            if (hovered) {
                color = IM_COL32(255, 255, 255, 220);
                thickness = 2.0f;
            }
            if (selected) {
                color = IM_COL32(255, 196, 64, 240);
                thickness = 2.5f;
            }
            for (int index = 0; index < segCount; ++index) {
                drawList->AddLine(
                    ImVec2(segA[index].x, segA[index].y),
                    ImVec2(segB[index].x, segB[index].y),
                    color,
                    thickness);
            }
            if (selected) {
                glm::vec2 center(0.0f);
                if (ProjectToViewport(m_Scene.GetWorldTransform(entity.id).position, center)) {
                    drawList->AddText(ImVec2(center.x + 10.0f, center.y - 8.0f), color, entity.name.c_str());
                }
            }
            return;
        }

        glm::vec2 corners[4];
        if (!CameraViewCorners(entity, corners)) {
            return;
        }

        ImVec2 screen[4];
        for (int corner = 0; corner < 4; ++corner) {
            const glm::vec2 point = WorldToViewport(corners[corner]);
            screen[corner] = ImVec2(point.x, point.y);
        }

        float nearest = DistanceToSegment(mouseWorld, corners[0], corners[1]);
        nearest = std::min(nearest, DistanceToSegment(mouseWorld, corners[1], corners[2]));
        nearest = std::min(nearest, DistanceToSegment(mouseWorld, corners[2], corners[3]));
        nearest = std::min(nearest, DistanceToSegment(mouseWorld, corners[3], corners[0]));
        const glm::vec2 centerWorld = (corners[0] + corners[2]) * 0.5f;
        nearest = std::min(nearest, Length(mouseWorld - centerWorld));
        const bool selected = IsSelected(entity.id);
        const bool hovered = haveMouse && !selected && nearest <= pick;

        ImU32 color = IM_COL32(90, 180, 255, entity.camera->primary ? 230 : 130);
        float thickness = entity.camera->primary ? 2.0f : 1.25f;
        if (hovered) {
            color = IM_COL32(255, 255, 255, 220);
            thickness = 2.0f;
        }
        if (selected) {
            color = IM_COL32(255, 196, 64, 240);
            thickness = 2.5f;
        }

        drawList->AddPolyline(screen, 4, color, ImDrawFlags_Closed, thickness);
        if (!selected) {
            return;
        }

        const glm::vec2 center = WorldToViewport(centerWorld);
        const float arm = 7.0f;
        drawList->AddLine(ImVec2(center.x - arm, center.y), ImVec2(center.x + arm, center.y), color, thickness);
        drawList->AddLine(ImVec2(center.x, center.y - arm), ImVec2(center.x, center.y + arm), color, thickness);
        drawList->AddText(ImVec2(center.x + 10.0f, center.y - 8.0f), color, entity.name.c_str());
    };

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!IsSelected(entity.id)) {
            drawFrame(entity);
        }
    }
    for (hyko::EntityId id : m_Selection) {
        if (id == m_Selected) {
            continue;
        }
        if (const hyko::Entity* entity = m_Scene.Find(id)) {
            drawFrame(*entity);
        }
    }
    if (const hyko::Entity* selected = m_Scene.Find(m_Selected)) {
        drawFrame(*selected);
    }

    drawList->PopClipRect();
}

void Editor::DrawLightGizmos() {
    if (m_Playing) {
        return;
    }
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return;
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(ImVec2(m_ViewportMin.x, m_ViewportMin.y), ImVec2(m_ViewportMax.x, m_ViewportMax.y), true);
    const ImVec2 mouse = ImGui::GetMousePos();

    const auto drawLight = [&](const hyko::Entity& entity) {
        if (m_ViewportMode == ViewportMode::View3D) {
            if (!entity.light3D) {
                return;
            }
            const hyko::Light3DComponent& light = *entity.light3D;
            const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity.id);
            const glm::vec3 pos = world.position;
            const glm::quat q = world.rotation;
            const glm::vec3 dir = glm::normalize(q * glm::vec3(0.0f, -1.0f, 0.0f));
            const glm::vec3 right = glm::normalize(q * glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::vec3 fwd = glm::normalize(q * glm::vec3(0.0f, 0.0f, 1.0f));

            struct Seg {
                glm::vec2 a;
                glm::vec2 b;
            };
            std::vector<Seg> segs;
            segs.reserve(32);
            float nearest = 1.0e9f;
            const auto addSegment = [&](const glm::vec3& a, const glm::vec3& b) {
                glm::vec2 sA(0.0f);
                glm::vec2 sB(0.0f);
                if (!ClipSegmentToViewport(a, b, sA, sB)) {
                    return;
                }
                segs.push_back({sA, sB});
                nearest = std::min(nearest, ScreenSegment(glm::vec2(mouse.x, mouse.y), sA, sB));
            };
            const auto addRing = [&](const glm::vec3& center, const glm::vec3& axisA, const glm::vec3& axisB, float radius, int steps) {
                const float twoPi = 6.28318530718f;
                glm::vec3 prev = center + axisA * radius;
                for (int i = 1; i <= steps; ++i) {
                    const float angle = (twoPi * static_cast<float>(i)) / static_cast<float>(steps);
                    const glm::vec3 next = center + (axisA * std::cos(angle) + axisB * std::sin(angle)) * radius;
                    addSegment(prev, next);
                    prev = next;
                }
            };

            if (light.type == hyko::Light3DType::Directional) {
                const float ringRadius = 0.2f;
                const float rayLen = 0.6f;
                addRing(pos, right, fwd, ringRadius, 12);
                const glm::vec3 offsets[4] = {
                    right * ringRadius,
                    -right * ringRadius,
                    fwd * ringRadius,
                    -fwd * ringRadius,
                };
                for (const glm::vec3& off : offsets) {
                    const glm::vec3 start = pos + off;
                    const glm::vec3 tip = start + dir * rayLen;
                    addSegment(start, tip);
                }
                // Center arrow indicating direction
                const glm::vec3 tip = pos + dir * (rayLen + 0.12f);
                addSegment(pos, tip);
                addSegment(tip, tip - dir * 0.12f + right * 0.06f);
                addSegment(tip, tip - dir * 0.12f - right * 0.06f);
            } else if (light.type == hyko::Light3DType::Point) {
                const float coreRadius = 0.18f;
                const float rayInner = 0.22f;
                const float rayOuter = 0.34f;
                addRing(pos, right, fwd, coreRadius, 12);
                addRing(pos, right, dir, coreRadius, 12);
                const glm::vec3 axes[6] = {right, -right, fwd, -fwd, dir, -dir};
                for (const glm::vec3& axis : axes) {
                    addSegment(pos + axis * rayInner, pos + axis * rayOuter);
                }
            } else {
                // Spot light: compact cone along dir
                const float coneLen = 0.65f;
                const float halfAngle = glm::radians(std::clamp(light.outerAngleDegrees, 5.0f, 70.0f));
                const float coneRadius = std::min(coneLen * std::tan(halfAngle), 0.5f);
                const glm::vec3 baseCenter = pos + dir * coneLen;
                addRing(baseCenter, right, fwd, coneRadius, 14);
                addSegment(pos, baseCenter + right * coneRadius);
                addSegment(pos, baseCenter - right * coneRadius);
                addSegment(pos, baseCenter + fwd * coneRadius);
                addSegment(pos, baseCenter - fwd * coneRadius);
            }

            if (segs.empty()) {
                return;
            }
            const bool selected = IsSelected(entity.id);
            const bool hovered = !m_Panning && !m_Orbiting && !m_Flying && !selected && nearest <= 10.0f;
            const auto toByte = [](float v) {
                return static_cast<int>(std::clamp(v, 0.25f, 1.0f) * 255.0f);
            };
            ImU32 color = IM_COL32(toByte(light.color.r), toByte(light.color.g), toByte(light.color.b), 220);
            float thickness = 1.6f;
            if (hovered) {
                color = IM_COL32(255, 255, 255, 235);
                thickness = 2.0f;
            }
            if (selected) {
                color = IM_COL32(255, 196, 64, 245);
                thickness = 2.4f;
            }
            for (const Seg& seg : segs) {
                drawList->AddLine(ImVec2(seg.a.x, seg.a.y), ImVec2(seg.b.x, seg.b.y), color, thickness);
            }
            if (selected) {
                glm::vec2 center(0.0f);
                if (ProjectToViewport(pos, center)) {
                    drawList->AddText(ImVec2(center.x + 10.0f, center.y - 8.0f), color, entity.name.c_str());
                }
            }
            return;
        }

        if (!entity.light2D) {
            return;
        }
        const hyko::Light2DComponent& light = *entity.light2D;
        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity.id);
        const glm::vec2 center = WorldToViewport(glm::vec2(world.position.x, world.position.y));
        const bool selected = IsSelected(entity.id);
        const auto toByte = [](float v) {
            return static_cast<int>(std::clamp(v, 0.25f, 1.0f) * 255.0f);
        };
        const ImU32 color = selected
            ? IM_COL32(255, 196, 64, 245)
            : IM_COL32(toByte(light.color.r), toByte(light.color.g), toByte(light.color.b), 220);
        const float thickness = selected ? 2.2f : 1.5f;
        drawList->AddCircle(ImVec2(center.x, center.y), 7.0f, color, 16, thickness);
        for (int i = 0; i < 8; ++i) {
            const float angle = (6.28318530718f * static_cast<float>(i)) / 8.0f;
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            drawList->AddLine(
                ImVec2(center.x + c * 9.0f, center.y + s * 9.0f),
                ImVec2(center.x + c * 14.0f, center.y + s * 14.0f),
                color,
                thickness);
        }
        if (selected) {
            drawList->AddText(ImVec2(center.x + 14.0f, center.y - 8.0f), color, entity.name.c_str());
        }
    };

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!IsSelected(entity.id)) {
            drawLight(entity);
        }
    }
    for (hyko::EntityId id : m_Selection) {
        if (id == m_Selected) {
            continue;
        }
        if (const hyko::Entity* entity = m_Scene.Find(id)) {
            drawLight(*entity);
        }
    }
    if (const hyko::Entity* selected = m_Scene.Find(m_Selected)) {
        drawLight(*selected);
    }

    drawList->PopClipRect();
}

void Editor::DrawGizmos() {
    const GizmoLayout layout = BuildGizmoLayout();
    if (!layout.valid) {
        return;
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(
        ImVec2(m_ViewportMin.x, m_ViewportMin.y),
        ImVec2(m_ViewportMax.x, m_ViewportMax.y),
        true);

    if (m_GizmoMode == GizmoMode::Translate) {
        DrawArrow(drawList, layout.origin, layout.axisX, IM_COL32(220, 70, 70, 255));
        DrawArrow(drawList, layout.origin, layout.axisY, IM_COL32(70, 200, 90, 255));
        drawList->AddRectFilled(
            ImVec2(layout.origin.x - 5.0f, layout.origin.y - 5.0f),
            ImVec2(layout.origin.x + 5.0f, layout.origin.y + 5.0f),
            IM_COL32(245, 245, 245, 255));
    } else if (m_GizmoMode == GizmoMode::Rotate) {
        drawList->AddCircle(
            ImVec2(layout.origin.x, layout.origin.y),
            layout.ringRadius,
            IM_COL32(240, 200, 70, 255),
            48,
            2.0f);
    } else {
        const ImU32 color = IM_COL32(80, 170, 255, 255);
        for (int corner = 0; corner < 4; ++corner) {
            const glm::vec2& a = layout.corners[corner];
            const glm::vec2& b = layout.corners[(corner + 1) % 4];
            drawList->AddLine(ImVec2(a.x, a.y), ImVec2(b.x, b.y), color, 1.5f);
        }
        for (const glm::vec2& corner : layout.corners) {
            drawList->AddRectFilled(
                ImVec2(corner.x - 4.0f, corner.y - 4.0f),
                ImVec2(corner.x + 4.0f, corner.y + 4.0f),
                color);
        }
    }

    drawList->PopClipRect();
}

void Editor::DrawAnimatorLabels(const hyko::Camera& camera) {
    (void)camera;
    const hyko::Font* font = DefaultFont();
    if (!m_Playing || !m_ShowAnimatorStates || font == nullptr) {
        return;
    }
    const glm::vec4 color(1.0f, 0.95f, 0.75f, 1.0f);
    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.animator || entity.animator->current.empty()) {
            continue;
        }
        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity.id);
        const float lift = std::abs(world.scale.y) * 0.65f + 0.2f;
        const glm::vec2 measured = font->Measure(entity.animator->current, 0.35f, hyko::TextAlign::Center);
        font->Draw(
            m_Renderer,
            entity.animator->current,
            glm::vec2(world.position.x, world.position.y + lift - measured.y * 0.35f),
            0.35f,
            color,
            hyko::TextAlign::Center);
    }
}

void Editor::DrawColliderOverlay(const hyko::Camera& camera) {
    if (!m_ShowColliders) {
        return;
    }

    std::unordered_set<hyko::EntityId> overlapping;
    for (const hyko::Contact& contact : m_Scene.OverlapContacts()) {
        overlapping.insert(contact.a);
        overlapping.insert(contact.b);
    }
    if (m_Physics) {
        for (const hyko::PhysicsWorld::Touch& t : m_Physics->Contacts()) {
            if (t.enter) {
                overlapping.insert(t.a);
                overlapping.insert(t.b);
            }
        }
    }
    if (m_Physics3D) {
        for (const hyko::PhysicsWorld3D::Touch& t : m_Physics3D->Contacts()) {
            if (t.enter) {
                overlapping.insert(t.a);
                overlapping.insert(t.b);
            }
        }
    }

    hyko::DebugDraw debug;
    const glm::vec4 kSolidColor(0.25f, 0.88f, 0.42f, 0.95f);
    const glm::vec4 kSensorColor(0.25f, 0.82f, 0.95f, 0.95f);
    const glm::vec4 kHitColor(0.96f, 0.32f, 0.28f, 0.95f);
    const glm::vec4 kContactColor(1.0f, 0.85f, 0.20f, 1.0f);
    const glm::vec4 kRayHitColor(1.0f, 0.45f, 0.15f, 1.0f);
    const glm::vec4 kRayMissColor(0.65f, 0.75f, 0.95f, 0.85f);

    auto pickColor = [&](hyko::EntityId id, bool sensor) {
        if (overlapping.contains(id)) {
            return kHitColor;
        }
        return sensor ? kSensorColor : kSolidColor;
    };

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.transform || !m_Scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const auto wt = m_Scene.GetWorldTransform(entity.id);
        const glm::vec3 pos = wt.position;
        const glm::quat rot = wt.rotation;
        const glm::vec3 scale = glm::abs(wt.scale);
        const float rotZ = glm::eulerAngles(rot).z;

        // 2D Box Collider
        if (entity.collider) {
            const auto& c = *entity.collider;
            const glm::vec2 localOffset = c.offset * glm::vec2(scale.x, scale.y);
            const float cs = std::cos(rotZ);
            const float sn = std::sin(rotZ);
            const glm::vec2 center(
                pos.x + localOffset.x * cs - localOffset.y * sn,
                pos.y + localOffset.x * sn + localOffset.y * cs);
            const glm::vec2 half = c.halfExtents * glm::vec2(scale.x, scale.y);
            debug.Rect(center, half, rotZ, pickColor(entity.id, c.sensor), 0.0f);
        }

        // 2D Circle Collider
        if (entity.circleCollider) {
            const auto& c = *entity.circleCollider;
            const float r = c.radius * std::max(scale.x, scale.y);
            const glm::vec3 center(pos.x + c.offset.x * scale.x, pos.y + c.offset.y * scale.y, pos.z);
            debug.Circle(center, r, pickColor(entity.id, c.sensor), 0.0f);
        }

        // 2D Capsule Collider
        if (entity.capsuleCollider) {
            const auto& c = *entity.capsuleCollider;
            const glm::vec4 color = pickColor(entity.id, c.sensor);
            const float r = c.radius * std::max(scale.x, scale.y);
            const float halfCyl = std::max(0.0f, (c.height * scale.y) * 0.5f - r);
            const float cs = std::cos(rotZ);
            const float sn = std::sin(rotZ);
            const glm::vec2 up(-sn, cs);
            const glm::vec2 right(cs, sn);
            const glm::vec2 base(
                pos.x + (c.offset.x * scale.x) * cs - (c.offset.y * scale.y) * sn,
                pos.y + (c.offset.x * scale.x) * sn + (c.offset.y * scale.y) * cs);
            const glm::vec2 topC = base + up * halfCyl;
            const glm::vec2 botC = base - up * halfCyl;
            debug.Circle(glm::vec3(topC, pos.z), r, color, 0.0f);
            debug.Circle(glm::vec3(botC, pos.z), r, color, 0.0f);
            debug.Line(glm::vec3(botC - right * r, pos.z), glm::vec3(topC - right * r, pos.z), color, 0.0f);
            debug.Line(glm::vec3(botC + right * r, pos.z), glm::vec3(topC + right * r, pos.z), color, 0.0f);
        }

        // 2D Polygon Collider
        if (entity.polygonCollider && entity.polygonCollider->points.size() >= 2) {
            const auto& c = *entity.polygonCollider;
            const glm::vec4 color = pickColor(entity.id, c.sensor);
            const float cs = std::cos(rotZ);
            const float sn = std::sin(rotZ);
            auto toWorld = [&](const glm::vec2& p) {
                const glm::vec2 lp = (p + c.offset) * glm::vec2(scale.x, scale.y);
                return glm::vec3(pos.x + lp.x * cs - lp.y * sn, pos.y + lp.x * sn + lp.y * cs, pos.z);
            };
            for (std::size_t i = 0; i < c.points.size(); ++i) {
                const glm::vec3 a = toWorld(c.points[i]);
                const glm::vec3 b = toWorld(c.points[(i + 1) % c.points.size()]);
                debug.Line(a, b, color, 0.0f);
            }
        }

        // 3D Box Collider
        if (entity.boxCollider3D) {
            const auto& c = *entity.boxCollider3D;
            const glm::vec3 center = pos + rot * (c.offset * scale);
            debug.Box(center, c.halfExtents * scale, rot, pickColor(entity.id, c.sensor), 0.0f);
        }

        // 3D Sphere Collider
        if (entity.sphereCollider3D) {
            const auto& c = *entity.sphereCollider3D;
            const glm::vec3 center = pos + rot * (c.offset * scale);
            const float r = c.radius * std::max({scale.x, scale.y, scale.z});
            debug.Sphere(center, r, pickColor(entity.id, c.sensor), 0.0f);
        }

        // 3D Capsule Collider
        if (entity.capsuleCollider3D) {
            const auto& c = *entity.capsuleCollider3D;
            const glm::vec4 color = pickColor(entity.id, c.sensor);
            const float r = c.radius * std::max(scale.x, scale.z);
            const float halfCyl = std::max(0.0f, (c.height * scale.y) * 0.5f - r);
            const glm::vec3 center = pos + rot * (c.offset * scale);
            const glm::vec3 up = rot * glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::vec3 right = rot * glm::vec3(1.0f, 0.0f, 0.0f);
            const glm::vec3 fwd = rot * glm::vec3(0.0f, 0.0f, 1.0f);
            const glm::vec3 topC = center + up * halfCyl;
            const glm::vec3 botC = center - up * halfCyl;
            debug.Sphere(topC, r, color, 0.0f);
            debug.Sphere(botC, r, color, 0.0f);
            debug.Line(botC + right * r, topC + right * r, color, 0.0f);
            debug.Line(botC - right * r, topC - right * r, color, 0.0f);
            debug.Line(botC + fwd * r, topC + fwd * r, color, 0.0f);
            debug.Line(botC - fwd * r, topC - fwd * r, color, 0.0f);
        }

        // 3D Convex Hull / Mesh Collider bounds
        if (entity.convexHullCollider3D) {
            const auto& c = *entity.convexHullCollider3D;
            glm::vec3 minB(-0.5f), maxB(0.5f);
            if (!c.points.empty()) {
                minB = maxB = c.points[0];
                for (const glm::vec3& p : c.points) {
                    minB = glm::min(minB, p);
                    maxB = glm::max(maxB, p);
                }
            }
            const glm::vec3 localCenter = (minB + maxB) * 0.5f + c.offset;
            const glm::vec3 half = (maxB - minB) * 0.5f * scale;
            debug.Box(pos + rot * (localCenter * scale), half, rot, pickColor(entity.id, c.sensor), 0.0f);
        }
        if (entity.meshCollider3D) {
            const auto& c = *entity.meshCollider3D;
            hyko::MeshBounds b;
            if (entity.mesh) {
                if (const hyko::Mesh* m = m_Resources.Get(entity.mesh->mesh)) {
                    b = m->Bounds();
                } else {
                    b = hyko::MeshData::PrimitiveBounds(entity.mesh->primitive);
                }
            }
            const glm::vec3 localCenter = (b.min + b.max) * 0.5f + c.offset;
            const glm::vec3 half = (b.max - b.min) * 0.5f * scale;
            debug.Box(pos + rot * (localCenter * scale), half, rot, pickColor(entity.id, c.sensor), 0.0f);
        }
    }

    // 2D Contact points & normals + raycasts
    if (m_Physics) {
        for (const hyko::PhysicsWorld::Touch& t : m_Physics->Contacts()) {
            const glm::vec3 p(t.point.x, t.point.y, 0.0f);
            debug.Circle(p, 0.08f, kContactColor, 0.0f);
            debug.Line(p, p + glm::vec3(t.normal.x, t.normal.y, 0.0f) * 0.35f, kContactColor, 0.0f);
        }
        for (const hyko::PhysicsWorld::DebugRay& r : m_Physics->DebugRays()) {
            const glm::vec3 a(r.origin.x, r.origin.y, 0.0f);
            const glm::vec3 b(r.hit ? r.hitPoint.x : r.end.x, r.hit ? r.hitPoint.y : r.end.y, 0.0f);
            debug.Line(a, b, r.hit ? kRayHitColor : kRayMissColor, 0.0f);
            if (r.hit) {
                debug.Circle(b, 0.09f, kRayHitColor, 0.0f);
            }
        }
    }

    // 3D Contact points & normals + raycasts
    if (m_Physics3D) {
        for (const hyko::PhysicsWorld3D::Touch& t : m_Physics3D->Contacts()) {
            debug.Sphere(t.point, 0.08f, kContactColor, 0.0f);
            debug.Line(t.point, t.point + t.normal * 0.4f, kContactColor, 0.0f);
        }
        for (const hyko::PhysicsWorld3D::DebugRay& r : m_Physics3D->DebugRays()) {
            const glm::vec3 b = r.hit ? r.hitPoint : r.end;
            debug.Line(r.origin, b, r.hit ? kRayHitColor : kRayMissColor, 0.0f);
            if (r.hit) {
                debug.Sphere(b, 0.09f, kRayHitColor, 0.0f);
            }
        }
    }

    m_DebugRenderer.Draw(debug, camera.ViewProjection());
}

hyko::EntityId Editor::PickGizmoIcon() const {
    if (!m_ShowGizmoIcons) {
        return hyko::kNullEntity;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const glm::vec2 cursor(mouse.x, mouse.y);
    constexpr float kPickRadius = 14.0f;
    hyko::EntityId best = hyko::kNullEntity;
    float bestDist2 = kPickRadius * kPickRadius;

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.transform || !m_Scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const bool hasIcon = entity.light2D.has_value() || entity.light3D.has_value() ||
            entity.audioSource.has_value() || entity.camera.has_value();
        if (!hasIcon) {
            continue;
        }
        const glm::vec3 pos = m_Scene.GetWorldTransform(entity.id).position;
        glm::vec2 screen(0.0f);
        if (!ProjectToViewport(pos, screen)) {
            continue;
        }
        const glm::vec2 d = screen - cursor;
        const float dist2 = d.x * d.x + d.y * d.y;
        if (dist2 <= bestDist2) {
            bestDist2 = dist2;
            best = entity.id;
        }
    }
    return best;
}

void Editor::DrawSceneGizmoIconsAndVolumes() {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(
        ImVec2(m_ViewportMin.x, m_ViewportMin.y),
        ImVec2(m_ViewportMax.x, m_ViewportMax.y),
        true);

    auto drawProjectedCircle3D = [&](const glm::vec3& center, const glm::vec3& axisA, const glm::vec3& axisB, float radius, ImU32 color, float thickness) {
        constexpr int kSegs = 32;
        constexpr float kTwoPi = 6.283185307f;
        for (int i = 0; i < kSegs; ++i) {
            const float t0 = (static_cast<float>(i) / static_cast<float>(kSegs)) * kTwoPi;
            const float t1 = (static_cast<float>(i + 1) / static_cast<float>(kSegs)) * kTwoPi;
            const glm::vec3 p0 = center + (axisA * std::cos(t0) + axisB * std::sin(t0)) * radius;
            const glm::vec3 p1 = center + (axisA * std::cos(t1) + axisB * std::sin(t1)) * radius;
            glm::vec2 s0(0.0f), s1(0.0f);
            if (ClipSegmentToViewport(p0, p1, s0, s1)) {
                draw->AddLine(ImVec2(s0.x, s0.y), ImVec2(s1.x, s1.y), color, thickness);
            }
        }
    };

    const ImVec2 mouse = ImGui::GetMousePos();
    const glm::vec2 cursor(mouse.x, mouse.y);

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.transform || !m_Scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const auto wt = m_Scene.GetWorldTransform(entity.id);
        const glm::vec3 pos = wt.position;
        const bool selected = IsSelected(entity.id);

        // AudioSource min/max rolloff volume wireframes
        if (m_ShowAudioVolumes && entity.audioSource && entity.audioSource->spatial && selected) {
            const auto& audio = *entity.audioSource;
            const ImU32 minCol = IM_COL32(90, 215, 255, 220);
            const ImU32 maxCol = IM_COL32(90, 160, 255, 110);
            if (m_ViewportMode == ViewportMode::View2D) {
                drawProjectedCircle3D(pos, glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), std::max(0.05f, audio.minDistance), minCol, 1.5f);
                drawProjectedCircle3D(pos, glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), std::max(audio.minDistance, audio.maxDistance), maxCol, 1.0f);
            } else {
                const float rMin = std::max(0.05f, audio.minDistance);
                const float rMax = std::max(rMin, audio.maxDistance);
                drawProjectedCircle3D(pos, glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), rMin, minCol, 1.4f);
                drawProjectedCircle3D(pos, glm::vec3(1, 0, 0), glm::vec3(0, 0, 1), rMin, minCol, 1.4f);
                drawProjectedCircle3D(pos, glm::vec3(0, 1, 0), glm::vec3(0, 0, 1), rMin, minCol, 1.4f);
                drawProjectedCircle3D(pos, glm::vec3(1, 0, 0), glm::vec3(0, 0, 1), rMax, maxCol, 1.0f);
                drawProjectedCircle3D(pos, glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), rMax, maxCol, 1.0f);
            }
        }

        // Selectable billboard gizmo icons
        if (!m_ShowGizmoIcons) {
            continue;
        }
        const char* glyph = nullptr;
        ImU32 badgeBg = IM_COL32(50, 54, 62, 215);
        ImU32 badgeFg = IM_COL32(235, 240, 245, 255);
        if (entity.light3D || entity.light2D) {
            glyph = "L";
            badgeBg = IM_COL32(220, 175, 45, 220);
            badgeFg = IM_COL32(20, 20, 22, 255);
        } else if (entity.audioSource) {
            glyph = "A";
            badgeBg = IM_COL32(65, 165, 235, 220);
            badgeFg = IM_COL32(15, 20, 25, 255);
        } else if (entity.camera) {
            glyph = "C";
            badgeBg = IM_COL32(110, 200, 130, 220);
            badgeFg = IM_COL32(15, 25, 18, 255);
        }
        if (glyph == nullptr) {
            continue;
        }
        glm::vec2 screen(0.0f);
        if (!ProjectToViewport(pos, screen)) {
            continue;
        }
        const glm::vec2 d = screen - cursor;
        const bool hovered = (d.x * d.x + d.y * d.y) <= (14.0f * 14.0f);
        const float radius = (selected || hovered) ? 12.0f : 10.0f;
        draw->AddCircleFilled(ImVec2(screen.x, screen.y), radius, badgeBg, 18);
        draw->AddCircle(
            ImVec2(screen.x, screen.y),
            radius,
            selected ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 22, 26, 200),
            18,
            selected ? 2.0f : 1.2f);
        const ImVec2 textSize = ImGui::CalcTextSize(glyph);
        draw->AddText(
            ImVec2(screen.x - textSize.x * 0.5f, screen.y - textSize.y * 0.5f),
            badgeFg,
            glyph);
    }

    draw->PopClipRect();
}

void Editor::DrawNavMeshOverlay(const hyko::Camera& camera) {
    if (!m_ShowNavMesh || !m_Scripts.Navigation().HasMesh()) {
        return;
    }
    hyko::DebugDraw debug;
    m_Scripts.Navigation().DrawDebug(debug, glm::vec4(0.2f, 0.85f, 0.95f, 0.9f));
    m_DebugRenderer.Draw(debug, camera.ViewProjection());
}

void Editor::DrawSkeletonOverlay(const hyko::Camera& camera) {
    if (!m_ShowSkeletons) {
        return;
    }
    hyko::DebugDraw debug;
    const glm::vec4 kBoneColor(0.95f, 0.78f, 0.25f, 0.95f);
    const glm::vec4 kJointColor(0.30f, 0.92f, 0.98f, 1.0f);

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.mesh || !entity.transform || !m_Scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const hyko::Mesh* mesh = m_Resources.Get(entity.mesh->mesh);
        if (mesh == nullptr || mesh->GetSkeleton().empty()) {
            continue;
        }
        const hyko::Skeleton& skel = mesh->GetSkeleton();
        const glm::mat4 entityWorld = m_Scene.GetWorldTransform(entity.id).matrix;
        const std::size_t n = skel.joints.size();
        std::vector<glm::mat4> jointWorld(n, glm::mat4(1.0f));
        for (std::size_t i = 0; i < n; ++i) {
            const hyko::SkeletonJoint& j = skel.joints[i];
            const glm::mat4 local =
                glm::translate(glm::mat4(1.0f), j.translation) *
                glm::mat4_cast(j.rotation) *
                glm::scale(glm::mat4(1.0f), j.scale);
            if (j.parent >= 0 && static_cast<std::size_t>(j.parent) < i) {
                jointWorld[i] = jointWorld[static_cast<std::size_t>(j.parent)] * local;
            } else {
                jointWorld[i] = j.ancestorWorld * local;
            }
        }
        for (std::size_t i = 0; i < n; ++i) {
            const glm::vec3 p = glm::vec3(entityWorld * jointWorld[i][3]);
            debug.Sphere(p, 0.04f, kJointColor, 0.0f);
            const int parent = skel.joints[i].parent;
            if (parent >= 0 && static_cast<std::size_t>(parent) < n) {
                const glm::vec3 pp = glm::vec3(entityWorld * jointWorld[static_cast<std::size_t>(parent)][3]);
                debug.Line(pp, p, kBoneColor, 0.0f);
            }
        }
    }
    m_DebugRenderer.Draw(debug, camera.ViewProjection());
}

hyko::EntityId Editor::PickEntity3D() const {
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 0.0f || viewH <= 0.0f) {
        return hyko::kNullEntity;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    glm::vec2 local(mouse.x - m_ViewportMin.x, mouse.y - m_ViewportMin.y);
    glm::vec2 viewport(viewW, viewH);
    if (m_Scene.PostProcess().pixelScale > 1) {
        if (!PixelSceneCursor(local, viewport)) {
            return hyko::kNullEntity;
        }
    }
    const hyko::Ray ray = m_Camera.ScreenPointToRay(local, viewport);

    hyko::EntityId hit = hyko::kNullEntity;
    float best = 1.0e9f;
    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.mesh || !entity.transform || !m_Scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        hyko::MeshBounds bounds;
        if (const hyko::Mesh* mesh = m_Resources.Get(entity.mesh->mesh)) {
            bounds = mesh->Bounds();
        } else if (entity.mesh->meshPath.empty()) {
            bounds = hyko::MeshData::PrimitiveBounds(entity.mesh->primitive);
        } else {
            continue;
        }
        const glm::mat4 world = m_Scene.GetWorldTransform(entity.id).matrix;
        float t = 0.0f;
        if (RayMeshBounds(ray, world, bounds, t) && t < best) {
            best = t;
            hit = entity.id;
        }
    }
    const std::vector<hyko::Drawable> order = m_Scene.Drawables(m_HiddenLayers);
    for (const hyko::Drawable& drawable : order) {
        const hyko::Entity* entity = m_Scene.Find(drawable.id);
        if (entity == nullptr || !entity->transform) {
            continue;
        }
        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity->id);
        glm::vec3 corners[4];
        if (drawable.tilemap && entity->tilemap && entity->tilemap->tileSize > 0.0f) {
            const float width = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->columns);
            const float height = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->rows);
            const glm::vec3 local[4] = {{0.0f, 0.0f, 0.0f}, {width, 0.0f, 0.0f}, {width, height, 0.0f}, {0.0f, height, 0.0f}};
            for (int corner = 0; corner < 4; ++corner) {
                corners[corner] = glm::vec3(world.matrix * glm::vec4(local[corner], 1.0f));
            }
        } else if (entity->sprite || entity->shape || drawable.particles) {
            const glm::vec3 quad[4] = {
                {-0.5f, -0.5f, 0.0f},
                {0.5f, -0.5f, 0.0f},
                {0.5f, 0.5f, 0.0f},
                {-0.5f, 0.5f, 0.0f},
            };
            for (int corner = 0; corner < 4; ++corner) {
                corners[corner] = glm::vec3(world.matrix * glm::vec4(quad[corner], 1.0f));
            }
        } else {
            continue;
        }
        float t = 0.0f;
        if (RayQuad(ray, corners, t) && t < best) {
            best = t;
            hit = entity->id;
        }
    }
    if (hit != hyko::kNullEntity) {
        return hit;
    }

    int width = m_Framebuffer.Width();
    int height = m_Framebuffer.Height();
    if (width <= 0 || height <= 0) {
        width = std::max(1, static_cast<int>(viewW));
        height = std::max(1, static_cast<int>(viewH));
    }
    float bestPixels = 8.0f;
    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.camera) {
            continue;
        }
        glm::vec3 worldCorners[8];
        glm::vec3 upTriangle[3];
        BuildCameraGizmo(m_Scene, entity, width, height, worldCorners, upTriangle);
        const int edges[12][2] = {
            {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
        };
        const auto testSegment = [&](const glm::vec3& a, const glm::vec3& b) {
            glm::vec2 sA(0.0f);
            glm::vec2 sB(0.0f);
            if (!ClipSegmentToViewport(a, b, sA, sB)) {
                return;
            }
            const float distance = ScreenSegment(glm::vec2(mouse.x, mouse.y), sA, sB);
            if (distance <= bestPixels) {
                bestPixels = distance;
                hit = entity.id;
            }
        };
        for (const int (&edge)[2] : edges) {
            testSegment(worldCorners[edge[0]], worldCorners[edge[1]]);
        }
        testSegment(upTriangle[0], upTriangle[1]);
        testSegment(upTriangle[1], upTriangle[2]);
        testSegment(upTriangle[2], upTriangle[0]);
    }
    for (const hyko::Entity& entity : m_Scene.Entities()) {
        if (!entity.light3D) {
            continue;
        }
        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(entity.id);
        glm::vec2 center(0.0f);
        if (ProjectToViewport(world.position, center)) {
            const float distance = glm::length(glm::vec2(mouse.x, mouse.y) - center);
            if (distance <= 16.0f && distance < bestPixels + 8.0f) {
                bestPixels = std::min(bestPixels, distance);
                hit = entity.id;
            }
        }
    }
    return hit;
}

void Editor::DrawGizmo3D() {
    m_UsingGizmo3D = false;
    ImGuizmo::SetImGuiContext(ImGui::GetCurrentContext());
    ImGuizmo::BeginFrame();
    if (m_Playing || m_ViewportMode != ViewportMode::View3D) {
        m_Gizmo3DDrag = false;
        return;
    }
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 1.0f || viewH <= 1.0f) {
        m_Gizmo3DDrag = false;
        return;
    }

    glm::vec2 gizmoOrigin(0.0f);
    glm::vec2 gizmoSize(viewW, viewH);
    PresentWidgetRect(gizmoOrigin, gizmoSize);
    ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
    ImGui::GetWindowDrawList()->PushClipRect(
        ImVec2(gizmoOrigin.x, gizmoOrigin.y),
        ImVec2(gizmoOrigin.x + gizmoSize.x, gizmoOrigin.y + gizmoSize.y),
        true);
    ImGuizmo::SetRect(gizmoOrigin.x, gizmoOrigin.y, gizmoSize.x, gizmoSize.y);
    ImGuizmo::SetOrthographic(false);

    hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity != nullptr && entity->transform) {
        const bool navigate = m_Marquee != MarqueeState::None || ImGui::GetIO().KeyAlt ||
            ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle) || m_Flying ||
            m_Orbiting || m_Panning;
        glm::mat4 view = m_Camera.View();
        glm::mat4 projection = m_Camera.ProjectionMatrix();
        glm::mat4 world = m_Scene.GetWorldTransform(entity->id).matrix;
        ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
        if (m_GizmoMode == GizmoMode::Rotate) {
            operation = ImGuizmo::ROTATE;
        } else if (m_GizmoMode == GizmoMode::Scale) {
            operation = ImGuizmo::SCALE;
        }
        if (!navigate) {
            const bool snapDrag = ImGui::GetIO().KeyCtrl;
            float snap[3] = {
                std::max(m_GridStep, 0.0001f),
                std::max(m_GridStep, 0.0001f),
                std::max(m_GridStep, 0.0001f),
            };
            if (m_GizmoMode == GizmoMode::Rotate) {
                snap[0] = std::max(m_RotationSnapDegrees, 0.0f);
            }
            ImGuizmo::Manipulate(
                glm::value_ptr(view),
                glm::value_ptr(projection),
                operation,
                ImGuizmo::LOCAL,
                glm::value_ptr(world),
                nullptr,
                snapDrag ? snap : nullptr);
            if (ImGuizmo::IsUsing()) {
                m_UsingGizmo3D = true;
                if (!m_Gizmo3DDrag) {
                    CaptureDragBaselines();
                    const hyko::Scene::WorldTransform start = m_Scene.GetWorldTransform(entity->id);
                    m_Gizmo3DStartPosition = start.position;
                    m_Gizmo3DStartRotation = start.rotation;
                    m_Gizmo3DStartScale = start.scale;
                    m_Gizmo3DDrag = true;
                }
                ApplyGizmo3D(world);
            } else {
                m_Gizmo3DDrag = false;
            }
        } else {
            m_Gizmo3DDrag = false;
        }
    } else {
        m_Gizmo3DDrag = false;
    }
    ImGui::GetWindowDrawList()->PopClipRect();
}

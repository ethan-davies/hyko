#include "Editor.h"

#include "hyko/Mesh.h"

#include <imgui.h>
#include <ImGuizmo.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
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

    hyko::TransformComponent& transform = *entity->transform;
    if (m_ActiveHandle == GizmoHandle::Center || m_ActiveHandle == GizmoHandle::AxisX ||
        m_ActiveHandle == GizmoHandle::AxisY) {
        glm::vec2 delta = mouseWorld - m_DragStartMouseWorld;
        if (m_ActiveHandle == GizmoHandle::AxisX) {
            delta.y = 0.0f;
        }
        if (m_ActiveHandle == GizmoHandle::AxisY) {
            delta.x = 0.0f;
        }
        const glm::vec2 local = m_Scene.WorldToLocal(entity->parent, m_DragStartEntityWorld + delta);
        transform.position.x = local.x;
        transform.position.y = local.y;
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
        transform.rotation = m_DragStartRotation * glm::angleAxis(delta, glm::vec3(0.0f, 0.0f, 1.0f));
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
    if (std::abs(localScale.x) < 0.01f) {
        localScale.x = std::copysign(0.01f, localScale.x);
    }
    if (std::abs(localScale.y) < 0.01f) {
        localScale.y = std::copysign(0.01f, localScale.y);
    }
    transform.scale.x = localScale.x;
    transform.scale.y = localScale.y;
}

void Editor::UpdateGizmos() {
    m_HandledViewportClick = false;
    if (m_Playing) {
        m_ActiveHandle = GizmoHandle::None;
        return;
    }
    if ((m_ViewportHovered || m_ViewportFocused) && !ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
            DestroyEntity(m_Selected);
            m_ActiveHandle = GizmoHandle::None;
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
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_ActiveHandle = GizmoHandle::None;
        } else {
            ApplyGizmoDrag();
        }
        return;
    }

    if (m_ViewportMode == ViewportMode::View3D || m_PaintButton >= 0 || m_Panning || m_Orbiting || m_Flying ||
        !m_ViewportHovered || !MouseInViewport()) {
        return;
    }
    if (!ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        return;
    }

    m_HandledViewportClick = true;
    OnViewportClick();
}

void Editor::OnViewportClick() {
    if (m_Playing) {
        return;
    }
    glm::vec2 world(0.0f);
    const hyko::EntityId picked = MouseWorld(world) ? PickEntityAt(world) : hyko::kNullEntity;
    const ImVec2 mouse = ImGui::GetMousePos();
    const GizmoHandle gizmo = PickGizmo(BuildGizmoLayout(), glm::vec2(mouse.x, mouse.y));

    if (gizmo != GizmoHandle::None) {
        BeginGizmoDrag(gizmo);
        return;
    }
    if (picked != hyko::kNullEntity && picked != m_Selected) {
        m_Selected = picked;
        return;
    }

    const hyko::Entity* selected = m_Scene.Find(m_Selected);
    if (selected != nullptr && selected->tilemap) {
        return;
    }
    ClickSelect();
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

void Editor::ClickSelect() {
    glm::vec2 world(0.0f);
    if (!MouseWorld(world)) {
        return;
    }
    m_Selected = PickEntityAt(world);
}

void Editor::DrawHighlight() {
    if (m_Playing) {
        return;
    }
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(ImVec2(m_ViewportMin.x, m_ViewportMin.y), ImVec2(m_ViewportMax.x, m_ViewportMax.y), true);

    const auto outline = [&](hyko::EntityId id, ImU32 color, float thickness) {
        const hyko::Entity* entity = m_Scene.Find(id);
        if (entity == nullptr || !entity->transform) {
            return;
        }
        if (entity->camera && !entity->sprite && !entity->shape && !entity->tilemap) {
            return;
        }

        const hyko::Scene::WorldTransform world = m_Scene.GetWorldTransform(id);
        glm::vec2 local[4];
        if (entity->tilemap && !entity->sprite && !entity->shape && entity->tilemap->tileSize > 0.0f) {
            const float width = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->columns);
            const float height = entity->tilemap->tileSize * static_cast<float>(entity->tilemap->rows);
            local[0] = {0.0f, 0.0f};
            local[1] = {width, 0.0f};
            local[2] = {width, height};
            local[3] = {0.0f, height};
        } else {
            local[0] = {-0.5f, -0.5f};
            local[1] = {0.5f, -0.5f};
            local[2] = {0.5f, 0.5f};
            local[3] = {-0.5f, 0.5f};
        }

        ImVec2 screen[4];
        for (int corner = 0; corner < 4; ++corner) {
            const glm::vec3 point(world.matrix * glm::vec4(local[corner], 0.0f, 1.0f));
            const glm::vec2 viewport = WorldToViewport(point);
            screen[corner] = ImVec2(viewport.x, viewport.y);
        }
        drawList->AddPolyline(screen, 4, color, ImDrawFlags_Closed, thickness);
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
    if (hover != hyko::kNullEntity && hover != m_Selected) {
        outline(hover, IM_COL32(255, 255, 255, 170), 1.5f);
    }
    if (m_Selected != hyko::kNullEntity) {
        outline(m_Selected, IM_COL32(255, 196, 64, 240), 2.0f);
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
            const hyko::Camera camera = MakeEntityCamera(m_Scene, entity, width, height);
            glm::vec3 worldCorners[8];
            camera.FrustumCorners(worldCorners);
            ImVec2 screen[8];
            for (int corner = 0; corner < 8; ++corner) {
                const glm::vec2 point = WorldToViewport(worldCorners[corner]);
                screen[corner] = ImVec2(point.x, point.y);
            }
            const ImVec2 mouse = ImGui::GetMousePos();
            const int edges[12][2] = {
                {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
            };
            float nearest = 1.0e9f;
            for (const int (&edge)[2] : edges) {
                nearest = std::min(
                    nearest,
                    ScreenSegment(
                        glm::vec2(mouse.x, mouse.y),
                        glm::vec2(screen[edge[0]].x, screen[edge[0]].y),
                        glm::vec2(screen[edge[1]].x, screen[edge[1]].y)));
            }
            const bool selected = entity.id == m_Selected;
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
            for (const int (&edge)[2] : edges) {
                drawList->AddLine(screen[edge[0]], screen[edge[1]], color, thickness);
            }
            if (selected) {
                const glm::vec2 center = WorldToViewport(m_Scene.GetWorldTransform(entity.id).position);
                drawList->AddText(ImVec2(center.x + 10.0f, center.y - 8.0f), color, entity.name.c_str());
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
        const bool selected = entity.id == m_Selected;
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
        if (entity.id != m_Selected) {
            drawFrame(entity);
        }
    }
    if (const hyko::Entity* selected = m_Scene.Find(m_Selected)) {
        drawFrame(*selected);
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

    float pixelWidth = m_ViewportMax.x - m_ViewportMin.x;
    float pixelHeight = m_ViewportMax.y - m_ViewportMin.y;
    if (pixelWidth <= 0.0f || pixelHeight <= 0.0f) {
        pixelWidth = static_cast<float>(m_Framebuffer.Width());
        pixelHeight = static_cast<float>(m_Framebuffer.Height());
    }
    const glm::vec2 pixel = camera.PixelsToWorld(pixelWidth, pixelHeight);
    const float thickness = pixel.y * 2.0f;
    if (thickness <= 0.0f) {
        return;
    }

    std::unordered_set<hyko::EntityId> overlapping;
    for (const hyko::Contact& contact : m_Scene.OverlapContacts()) {
        overlapping.insert(contact.a);
        overlapping.insert(contact.b);
    }

    for (const hyko::Entity& entity : m_Scene.Entities()) {
        const std::optional<hyko::Aabb> bounds = m_Scene.ColliderBounds(entity.id);
        if (!bounds) {
            continue;
        }
        const bool hit = overlapping.contains(entity.id);
        const glm::vec4 color = hit ? glm::vec4(0.95f, 0.32f, 0.28f, 0.95f) : glm::vec4(0.25f, 0.85f, 0.40f, 0.95f);
        const float left = bounds->min.x;
        const float right = bounds->max.x;
        const float bottom = bounds->min.y;
        const float top = bounds->max.y;
        const float width = std::max(right - left, thickness);
        const float height = std::max(top - bottom, thickness);
        const float midX = (left + right) * 0.5f;
        const float midY = (bottom + top) * 0.5f;
        m_Renderer.DrawQuad(glm::vec2(left, midY), 0.0f, glm::vec2(thickness, height), color);
        m_Renderer.DrawQuad(glm::vec2(right, midY), 0.0f, glm::vec2(thickness, height), color);
        m_Renderer.DrawQuad(glm::vec2(midX, bottom), 0.0f, glm::vec2(width, thickness), color);
        m_Renderer.DrawQuad(glm::vec2(midX, top), 0.0f, glm::vec2(width, thickness), color);
    }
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
        const hyko::Camera camera = MakeEntityCamera(m_Scene, entity, width, height);
        glm::vec3 worldCorners[8];
        camera.FrustumCorners(worldCorners);
        glm::vec2 screen[8];
        for (int corner = 0; corner < 8; ++corner) {
            screen[corner] = WorldToViewport(worldCorners[corner]);
        }
        const int edges[12][2] = {
            {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
        };
        for (const int (&edge)[2] : edges) {
            const float distance = ScreenSegment(glm::vec2(mouse.x, mouse.y), screen[edge[0]], screen[edge[1]]);
            if (distance <= bestPixels) {
                bestPixels = distance;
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
        return;
    }
    const float viewW = m_ViewportMax.x - m_ViewportMin.x;
    const float viewH = m_ViewportMax.y - m_ViewportMin.y;
    if (viewW <= 1.0f || viewH <= 1.0f) {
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
        const bool navigate = ImGui::GetIO().KeyAlt || ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
            ImGui::IsMouseDown(ImGuiMouseButton_Middle) || m_Flying || m_Orbiting || m_Panning;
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
            ImGuizmo::Manipulate(
                glm::value_ptr(view),
                glm::value_ptr(projection),
                operation,
                ImGuizmo::LOCAL,
                glm::value_ptr(world));
            if (ImGuizmo::IsUsing()) {
                m_UsingGizmo3D = true;
                m_Scene.SetWorldTransform(entity->id, world);
            }
        }
    }
    ImGui::GetWindowDrawList()->PopClipRect();
}

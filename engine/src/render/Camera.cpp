#include "hyko/Camera.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace hyko {
namespace {

constexpr float kMinHalfHeight = 0.05f;
constexpr float kMaxHalfHeight = 200.0f;
constexpr float kMinFov = 1.0f;
constexpr float kMaxFov = 179.0f;

float SanitizeNear(ProjectionMode projection, float nearClip, float farClip) {
    if (!(nearClip < farClip) || (projection == ProjectionMode::Perspective && nearClip <= 0.0f)) {
        return projection == ProjectionMode::Perspective ? CameraComponent::kPerspectiveNear : CameraComponent::kOrthoNear;
    }
    return nearClip;
}

float SanitizeFar(ProjectionMode projection, float nearClip, float farClip) {
    const float nearSafe = SanitizeNear(projection, nearClip, farClip);
    if (!(nearClip < farClip) || (projection == ProjectionMode::Perspective && nearClip <= 0.0f)) {
        return projection == ProjectionMode::Perspective ? CameraComponent::kPerspectiveFar : CameraComponent::kOrthoFar;
    }
    if (!(nearSafe < farClip)) {
        return nearSafe + 1.0f;
    }
    return farClip;
}

}  // namespace

ViewportPixels CameraComponent::PixelRect(int framebufferWidth, int framebufferHeight) const {
    ViewportPixels rect;
    if (framebufferWidth <= 0 || framebufferHeight <= 0) {
        return rect;
    }
    glm::vec2 min = rectMin;
    glm::vec2 max = rectMax;
    min.x = std::clamp(min.x, 0.0f, 1.0f);
    min.y = std::clamp(min.y, 0.0f, 1.0f);
    max.x = std::clamp(max.x, 0.0f, 1.0f);
    max.y = std::clamp(max.y, 0.0f, 1.0f);
    if (max.x < min.x) {
        std::swap(max.x, min.x);
    }
    if (max.y < min.y) {
        std::swap(max.y, min.y);
    }
    const int x0 = std::clamp(static_cast<int>(std::floor(min.x * static_cast<float>(framebufferWidth))), 0, framebufferWidth);
    const int y0 = std::clamp(static_cast<int>(std::floor(min.y * static_cast<float>(framebufferHeight))), 0, framebufferHeight);
    const int x1 = std::clamp(static_cast<int>(std::ceil(max.x * static_cast<float>(framebufferWidth))), 0, framebufferWidth);
    const int y1 = std::clamp(static_cast<int>(std::ceil(max.y * static_cast<float>(framebufferHeight))), 0, framebufferHeight);
    rect.x = x0;
    rect.y = y0;
    rect.width = std::max(0, x1 - x0);
    rect.height = std::max(0, y1 - y0);
    return rect;
}

void Camera::SetViewport(int width, int height) {
    SetViewportRect(0, 0, width, height, height);
}

void Camera::SetViewportRect(int x, int y, int width, int height, int framebufferHeight) {
    if (width <= 0 || height <= 0) {
        return;
    }
    m_ViewportX = x;
    m_ViewportY = y;
    m_ViewportWidth = width;
    m_ViewportHeight = height;
    m_FramebufferHeight = std::max(framebufferHeight, height);
    m_Aspect = static_cast<float>(width) / static_cast<float>(height);
}

void Camera::SetPosition(const glm::vec2& position) {
    m_Position = glm::vec3(position, 0.0f);
}

void Camera::SetPosition(const glm::vec3& position) {
    m_Position = position;
}

void Camera::SetRotation(const glm::quat& rotation) {
    m_Rotation = rotation;
}

void Camera::SetProjection(ProjectionMode projection) {
    m_Projection = projection;
}

void Camera::SetOrthographicSize(float size) {
    if (size <= 0.0f) {
        return;
    }
    m_HalfHeight = size;
}

void Camera::SetFovYDegrees(float degrees) {
    m_FovYDegrees = std::clamp(degrees, kMinFov, kMaxFov);
}

void Camera::SetClipPlanes(float nearClip, float farClip) {
    if (!(nearClip < farClip)) {
        return;
    }
    if (m_Projection == ProjectionMode::Perspective && nearClip <= 0.0f) {
        return;
    }
    m_Near = nearClip;
    m_Far = farClip;
}

void Camera::Configure(
    const CameraComponent& component,
    const glm::vec3& position,
    const glm::quat& rotation,
    int width,
    int height) {
    SetViewport(width, height);
    SetPosition(position);
    SetRotation(rotation);
    SetProjection(component.projection);
    if (component.orthographicSize > 0.0f) {
        SetOrthographicSize(component.orthographicSize);
    }
    SetFovYDegrees(component.fovYDegrees > 0.0f ? component.fovYDegrees : CameraComponent::kDefaultFovYDegrees);
    const float nearClip = SanitizeNear(component.projection, component.nearClip, component.farClip);
    const float farClip = SanitizeFar(component.projection, component.nearClip, component.farClip);
    m_Near = nearClip;
    m_Far = farClip;
    m_UiScale = component.uiScale;
    m_UiReference = component.uiReference;
    m_UiMatch = component.uiMatch;
}

void Camera::Pan(const glm::vec2& worldDelta) {
    m_Position += Right() * worldDelta.x + Up() * worldDelta.y;
}

void Camera::Zoom(float scrollDelta) {
    if (scrollDelta == 0.0f) {
        return;
    }
    const float factor = std::pow(0.85f, scrollDelta);
    m_HalfHeight = std::clamp(m_HalfHeight * factor, kMinHalfHeight, kMaxHalfHeight);
}

glm::vec3 Camera::Right() const {
    return m_Rotation * glm::vec3(1.0f, 0.0f, 0.0f);
}

glm::vec3 Camera::Up() const {
    return m_Rotation * glm::vec3(0.0f, 1.0f, 0.0f);
}

glm::vec3 Camera::Forward() const {
    return m_Rotation * glm::vec3(0.0f, 0.0f, -1.0f);
}

glm::mat4 Camera::View() const {
    const glm::mat4 world = glm::translate(glm::mat4(1.0f), m_Position) * glm::mat4_cast(m_Rotation);
    return glm::inverse(world);
}

glm::mat4 Camera::ProjectionMatrix() const {
    if (m_Projection == ProjectionMode::Perspective) {
        const float aspect = m_Aspect > 0.0f ? m_Aspect : 1.0f;
        return glm::perspective(glm::radians(m_FovYDegrees), aspect, m_Near, m_Far);
    }
    const float halfHeight = m_HalfHeight;
    const float halfWidth = halfHeight * m_Aspect;
    return glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, m_Near, m_Far);
}

glm::mat4 Camera::ViewProjection() const {
    return ProjectionMatrix() * View();
}

bool Camera::Unproject(float ndcX, float ndcY, float ndcZ, glm::vec3& out) const {
    glm::vec4 point = glm::inverse(ViewProjection()) * glm::vec4(ndcX, ndcY, ndcZ, 1.0f);
    if (std::abs(point.w) < 1.0e-8f) {
        return false;
    }
    point /= point.w;
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
        return false;
    }
    out = glm::vec3(point);
    return true;
}

Ray Camera::ScreenPointToRay(const glm::vec2& localPixels, const glm::vec2& viewportPixels) const {
    Ray ray;
    ray.origin = m_Position;
    ray.direction = Forward();
    if (viewportPixels.x <= 0.0f || viewportPixels.y <= 0.0f) {
        return ray;
    }
    const float nx = (localPixels.x / viewportPixels.x) * 2.0f - 1.0f;
    const float ny = 1.0f - (localPixels.y / viewportPixels.y) * 2.0f;
    glm::vec3 nearPoint;
    glm::vec3 farPoint;
    if (!Unproject(nx, ny, -1.0f, nearPoint) || !Unproject(nx, ny, 1.0f, farPoint)) {
        return ray;
    }
    const glm::vec3 span = farPoint - nearPoint;
    if (glm::dot(span, span) <= 1.0e-12f) {
        return ray;
    }
    ray.origin = nearPoint;
    ray.direction = glm::normalize(span);
    return ray;
}

bool Camera::ScreenToWorld(const glm::vec2& localPixels, const glm::vec2& viewportPixels, glm::vec2& out) const {
    if (viewportPixels.x <= 0.0f || viewportPixels.y <= 0.0f) {
        return false;
    }
    const Ray ray = ScreenPointToRay(localPixels, viewportPixels);
    if (std::abs(ray.direction.z) < 1.0e-6f) {
        return false;
    }
    const float t = -ray.origin.z / ray.direction.z;
    if (m_Projection == ProjectionMode::Perspective && t < 0.0f) {
        return false;
    }
    const glm::vec3 hit = ray.origin + ray.direction * t;
    if (!std::isfinite(hit.x) || !std::isfinite(hit.y)) {
        return false;
    }
    out = glm::vec2(hit);
    return true;
}

glm::vec2 Camera::WorldToScreen(const glm::vec3& world, const glm::vec2& viewportPixels) const {
    if (viewportPixels.x <= 0.0f || viewportPixels.y <= 0.0f) {
        return viewportPixels * 0.5f;
    }
    const glm::vec4 clip = ViewProjection() * glm::vec4(world, 1.0f);
    if (std::abs(clip.w) < 1.0e-8f) {
        return viewportPixels * 0.5f;
    }
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    return glm::vec2((ndc.x * 0.5f + 0.5f) * viewportPixels.x, (1.0f - (ndc.y * 0.5f + 0.5f)) * viewportPixels.y);
}

glm::vec2 Camera::WorldToScreen(const glm::vec2& world, const glm::vec2& viewportPixels) const {
    return WorldToScreen(glm::vec3(world, 0.0f), viewportPixels);
}

glm::vec2 Camera::PixelsToWorld(float viewportWidth, float viewportHeight) const {
    if (viewportWidth <= 0.0f || viewportHeight <= 0.0f) {
        return glm::vec2(0.0f);
    }
    if (m_Projection == ProjectionMode::Orthographic) {
        return glm::vec2((2.0f * HalfWidth()) / viewportWidth, (2.0f * m_HalfHeight) / viewportHeight);
    }
    const Aabb bounds = ViewBoundsXY();
    const glm::vec2 size = bounds.max - bounds.min;
    if (size.x <= 0.0f || size.y <= 0.0f) {
        const float distance = std::max(std::abs(m_Position.z), m_Near);
        const float halfHeight = distance * std::tan(glm::radians(m_FovYDegrees) * 0.5f);
        const float halfWidth = halfHeight * (m_Aspect > 0.0f ? m_Aspect : 1.0f);
        return glm::vec2((2.0f * halfWidth) / viewportWidth, (2.0f * halfHeight) / viewportHeight);
    }
    return glm::vec2(size.x / viewportWidth, size.y / viewportHeight);
}

Aabb Camera::ViewBoundsXY() const {
    auto fallback = [&]() {
        Aabb bounds;
        const glm::vec2 half(HalfWidth(), m_HalfHeight);
        const glm::vec2 center(m_Position);
        bounds.min = center - half;
        bounds.max = center + half;
        return bounds;
    };
    if (m_Projection != ProjectionMode::Perspective) {
        return fallback();
    }

    const glm::vec2 ndc[4] = {
        {-1.0f, -1.0f},
        {1.0f, -1.0f},
        {1.0f, 1.0f},
        {-1.0f, 1.0f},
    };
    glm::vec2 hits[4];
    for (int corner = 0; corner < 4; ++corner) {
        glm::vec3 nearPoint;
        glm::vec3 farPoint;
        if (!Unproject(ndc[corner].x, ndc[corner].y, -1.0f, nearPoint) ||
            !Unproject(ndc[corner].x, ndc[corner].y, 1.0f, farPoint)) {
            return fallback();
        }
        const glm::vec3 direction = farPoint - nearPoint;
        if (std::abs(direction.z) < 1.0e-6f) {
            return fallback();
        }
        const float t = -nearPoint.z / direction.z;
        if (t < 0.0f) {
            return fallback();
        }
        const glm::vec3 hit = nearPoint + direction * t;
        if (!std::isfinite(hit.x) || !std::isfinite(hit.y)) {
            return fallback();
        }
        hits[corner] = glm::vec2(hit);
    }
    Aabb bounds;
    bounds.min = hits[0];
    bounds.max = hits[0];
    for (int corner = 1; corner < 4; ++corner) {
        bounds.min = glm::min(bounds.min, hits[corner]);
        bounds.max = glm::max(bounds.max, hits[corner]);
    }
    return bounds;
}

void Camera::FrustumCorners(glm::vec3 corners[8]) const {
    const glm::vec2 ndc[4] = {
        {-1.0f, -1.0f},
        {1.0f, -1.0f},
        {1.0f, 1.0f},
        {-1.0f, 1.0f},
    };
    for (int corner = 0; corner < 4; ++corner) {
        if (!Unproject(ndc[corner].x, ndc[corner].y, -1.0f, corners[corner])) {
            corners[corner] = m_Position;
        }
        if (!Unproject(ndc[corner].x, ndc[corner].y, 1.0f, corners[corner + 4])) {
            corners[corner + 4] = m_Position + Forward();
        }
    }
}

void Camera::ViewRectCorners(glm::vec3 corners[4]) const {
    const glm::vec3 center = m_Position;
    const glm::vec3 right = Right() * HalfWidth();
    const glm::vec3 up = Up() * m_HalfHeight;
    corners[0] = center - right - up;
    corners[1] = center + right - up;
    corners[2] = center + right + up;
    corners[3] = center - right + up;
}

}  // namespace hyko

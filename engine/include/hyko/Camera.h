#pragma once

#include "hyko/Aabb.h"
#include "hyko/Components.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace hyko {

struct Ray {
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};
};

// View used to draw a frame. Orthographic cameras keep the previous XY mapping
// when rotation is identity: the view center is `position.xy` and the vertical
// span is twice `OrthographicSize`.
class Camera {
public:
    void SetViewport(int width, int height);
    // `x` and `y` are the viewport origin in framebuffer pixels, bottom-left.
    // `framebufferHeight` converts top-left pointer pixels into this viewport.
    void SetViewportRect(int x, int y, int width, int height, int framebufferHeight);
    // Sets X and Y and leaves Z at 0, matching the previous 2D camera.
    void SetPosition(const glm::vec2& position);
    void SetPosition(const glm::vec3& position);
    void SetRotation(const glm::quat& rotation);
    void SetProjection(ProjectionMode projection);
    void SetOrthographicSize(float size);
    void SetFovYDegrees(float degrees);
    void SetClipPlanes(float nearClip, float farClip);
    // Builds the view from a scene camera. `width` and `height` are the pixel
    // size of that camera's viewport rect, which is also the aspect ratio.
    void Configure(
        const CameraComponent& component,
        const glm::vec3& position,
        const glm::quat& rotation,
        int width,
        int height);

    void Pan(const glm::vec2& worldDelta);
    // Positive scroll zooms in. One wheel notch is typically 1.
    void Zoom(float scrollDelta);

    glm::vec3 Position() const { return m_Position; }
    const glm::quat& Rotation() const { return m_Rotation; }
    ProjectionMode Projection() const { return m_Projection; }
    float OrthographicSize() const { return m_HalfHeight; }
    float FovYDegrees() const { return m_FovYDegrees; }
    float NearClip() const { return m_Near; }
    float FarClip() const { return m_Far; }
    float HalfWidth() const { return m_HalfHeight * m_Aspect; }
    float Aspect() const { return m_Aspect; }
    int ViewportX() const { return m_ViewportX; }
    int ViewportY() const { return m_ViewportY; }
    int ViewportWidth() const { return m_ViewportWidth; }
    int ViewportHeight() const { return m_ViewportHeight; }
    int FramebufferHeight() const { return m_FramebufferHeight; }

    void SetUiScale(UiScaleMode mode) { m_UiScale = mode; }
    void SetUiReference(glm::ivec2 reference) { m_UiReference = reference; }
    void SetUiMatch(float match) { m_UiMatch = match; }
    UiScaleMode UiScale() const { return m_UiScale; }
    glm::ivec2 UiReference() const { return m_UiReference; }
    float UiMatch() const { return m_UiMatch; }

    glm::vec3 Right() const;
    glm::vec3 Up() const;
    glm::vec3 Forward() const;

    // World units per pixel for a viewport of the given size.
    glm::vec2 PixelsToWorld(float viewportWidth, float viewportHeight) const;
    // localPixels is relative to the viewport's top-left.
    // Writes the intersection with the world plane z = 0. Parallel rays fail.
    bool ScreenToWorld(const glm::vec2& localPixels, const glm::vec2& viewportPixels, glm::vec2& out) const;
    // Projects (world.x, world.y, 0). Result is pixels from the viewport's top-left.
    glm::vec2 WorldToScreen(const glm::vec2& world, const glm::vec2& viewportPixels) const;
    glm::vec2 WorldToScreen(const glm::vec3& world, const glm::vec2& viewportPixels) const;
    Ray ScreenPointToRay(const glm::vec2& localPixels, const glm::vec2& viewportPixels) const;

    glm::mat4 View() const;
    glm::mat4 ProjectionMatrix() const;
    glm::mat4 ViewProjection() const;

    // Axis-aligned XY rectangle used by world-space UI. Orthographic bounds
    // ignore roll. Perspective bounds are the frustum slice on z = 0.
    Aabb ViewBoundsXY() const;
    // Near corners first (0..3), then far corners (4..7).
    void FrustumCorners(glm::vec3 corners[8]) const;
    // The camera's view rectangle, in world space, on the plane through the camera.
    void ViewRectCorners(glm::vec3 corners[4]) const;

private:
    bool Unproject(float ndcX, float ndcY, float ndcZ, glm::vec3& out) const;

    glm::vec3 m_Position{0.0f};
    glm::quat m_Rotation{1.0f, 0.0f, 0.0f, 0.0f};
    ProjectionMode m_Projection = ProjectionMode::Orthographic;
    float m_HalfHeight = 1.0f;
    float m_FovYDegrees = CameraComponent::kDefaultFovYDegrees;
    float m_Near = CameraComponent::kOrthoNear;
    float m_Far = CameraComponent::kOrthoFar;
    float m_Aspect = 1.0f;
    int m_ViewportX = 0;
    int m_ViewportY = 0;
    int m_ViewportWidth = 0;
    int m_ViewportHeight = 0;
    int m_FramebufferHeight = 0;
    UiScaleMode m_UiScale = UiScaleMode::World;
    glm::ivec2 m_UiReference{1920, 1080};
    float m_UiMatch = 0.5f;
};

}  // namespace hyko

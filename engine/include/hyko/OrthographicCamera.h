#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>

namespace hyko {

class OrthographicCamera {
public:
    void SetViewport(int width, int height);
    void SetPosition(const glm::vec2& position);
    void SetOrthographicSize(float size);
    void Pan(const glm::vec2& worldDelta);
    // Positive scroll zooms in. One wheel notch is typically 1.
    void Zoom(float scrollDelta);

    const glm::vec2& Position() const { return m_Position; }
    float OrthographicSize() const { return m_HalfHeight; }
    float HalfWidth() const { return m_HalfHeight * m_Aspect; }

    // World units per pixel for a viewport of the given size.
    glm::vec2 PixelsToWorld(float viewportWidth, float viewportHeight) const;
    // localPixels is relative to the viewport's top-left, in the same units as viewportPixels.
    glm::vec2 ScreenToWorld(const glm::vec2& localPixels, const glm::vec2& viewportPixels) const;
    // Inverse of ScreenToWorld. Result is pixels from the viewport's top-left.
    glm::vec2 WorldToScreen(const glm::vec2& world, const glm::vec2& viewportPixels) const;

    glm::mat4 ViewProjection() const;

private:
    glm::vec2 m_Position{0.0f, 0.0f};
    float m_HalfHeight = 1.0f;
    float m_Aspect = 1.0f;
};

}  // namespace hyko

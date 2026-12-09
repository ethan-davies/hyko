#include "hyko/OrthographicCamera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace hyko {

void OrthographicCamera::SetViewport(int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    m_Aspect = static_cast<float>(width) / static_cast<float>(height);
}

void OrthographicCamera::SetPosition(const glm::vec2& position) {
    m_Position = position;
}

void OrthographicCamera::SetOrthographicSize(float size) {
    if (size <= 0.0f) {
        return;
    }
    m_HalfHeight = size;
}

void OrthographicCamera::Pan(const glm::vec2& worldDelta) {
    m_Position += worldDelta;
}

void OrthographicCamera::Zoom(float scrollDelta) {
    if (scrollDelta == 0.0f) {
        return;
    }
    constexpr float kMinHalfHeight = 0.05f;
    constexpr float kMaxHalfHeight = 200.0f;
    const float factor = std::pow(0.85f, scrollDelta);
    m_HalfHeight = std::clamp(m_HalfHeight * factor, kMinHalfHeight, kMaxHalfHeight);
}

glm::vec2 OrthographicCamera::PixelsToWorld(float viewportWidth, float viewportHeight) const {
    if (viewportWidth <= 0.0f || viewportHeight <= 0.0f) {
        return glm::vec2(0.0f);
    }
    return glm::vec2((2.0f * HalfWidth()) / viewportWidth, (2.0f * m_HalfHeight) / viewportHeight);
}

glm::vec2 OrthographicCamera::ScreenToWorld(const glm::vec2& localPixels, const glm::vec2& viewportPixels) const {
    if (viewportPixels.x <= 0.0f || viewportPixels.y <= 0.0f) {
        return m_Position;
    }
    const float nx = (localPixels.x / viewportPixels.x) * 2.0f - 1.0f;
    const float ny = 1.0f - (localPixels.y / viewportPixels.y) * 2.0f;
    return m_Position + glm::vec2(nx * HalfWidth(), ny * m_HalfHeight);
}

glm::vec2 OrthographicCamera::WorldToScreen(const glm::vec2& world, const glm::vec2& viewportPixels) const {
    if (viewportPixels.x <= 0.0f || viewportPixels.y <= 0.0f || HalfWidth() <= 0.0f || m_HalfHeight <= 0.0f) {
        return viewportPixels * 0.5f;
    }
    const float nx = (world.x - m_Position.x) / HalfWidth();
    const float ny = (world.y - m_Position.y) / m_HalfHeight;
    return glm::vec2((nx * 0.5f + 0.5f) * viewportPixels.x, (1.0f - (ny * 0.5f + 0.5f)) * viewportPixels.y);
}

glm::mat4 OrthographicCamera::ViewProjection() const {
    const float halfHeight = m_HalfHeight;
    const float halfWidth = halfHeight * m_Aspect;
    const glm::mat4 projection = glm::ortho(-halfWidth, halfWidth, -halfHeight, halfHeight, -1.0f, 1.0f);
    const glm::mat4 view = glm::translate(glm::mat4(1.0f), glm::vec3(-m_Position, 0.0f));
    return projection * view;
}

}  // namespace hyko

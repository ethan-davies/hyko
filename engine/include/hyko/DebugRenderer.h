#pragma once

#include "hyko/DebugDraw.h"

#include <glm/mat4x4.hpp>

#include <cstdint>

namespace hyko {

// Line overlay. Depth test stays off so rays and hitboxes remain visible through the scene.
class DebugRenderer {
public:
    DebugRenderer();
    ~DebugRenderer();

    DebugRenderer(const DebugRenderer&) = delete;
    DebugRenderer& operator=(const DebugRenderer&) = delete;

    void Draw(const DebugDraw& draw, const glm::mat4& viewProjection);

private:
    std::uint32_t m_Program = 0;
    std::uint32_t m_Vao = 0;
    std::uint32_t m_Vbo = 0;
    int m_ViewProjection = -1;
};

}  // namespace hyko

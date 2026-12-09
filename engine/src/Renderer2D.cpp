#include "hyko/Renderer2D.h"

#include "hyko/ResourceManager.h"

#include <glad/gl.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hyko {
namespace {

glm::mat4 FlatTransform(const glm::vec2& position, float rotationRadians, const glm::vec2& scale) {
    return glm::translate(glm::mat4(1.0f), glm::vec3(position, 0.0f)) *
        glm::rotate(glm::mat4(1.0f), rotationRadians, glm::vec3(0.0f, 0.0f, 1.0f)) *
        glm::scale(glm::mat4(1.0f), glm::vec3(scale, 1.0f));
}

}  // namespace

Renderer2D::Renderer2D(ResourceManager& resources, ShaderHandle shader)
    : m_Resources(resources)
    , m_Shader(shader)
    , m_White(Texture::White()) {
    m_Vertices.resize(static_cast<std::size_t>(kMaxVertices));

    std::vector<std::uint32_t> indices(static_cast<std::size_t>(kMaxQuads) * 6);
    for (int quad = 0; quad < kMaxQuads; ++quad) {
        const std::uint32_t vertex = static_cast<std::uint32_t>(quad) * 4;
        const std::size_t index = static_cast<std::size_t>(quad) * 6;
        indices[index + 0] = vertex + 0;
        indices[index + 1] = vertex + 1;
        indices[index + 2] = vertex + 2;
        indices[index + 3] = vertex + 2;
        indices[index + 4] = vertex + 3;
        indices[index + 5] = vertex + 0;
    }

    glGenVertexArrays(1, &m_Vao);
    glGenBuffers(1, &m_Vbo);
    glGenBuffers(1, &m_Ebo);

    glBindVertexArray(m_Vao);

    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m_Vertices.size() * sizeof(Vertex)), nullptr, GL_DYNAMIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_Ebo);
    glBufferData(
        GL_ELEMENT_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint32_t)),
        indices.data(),
        GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, color)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, texCoord)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, texIndex)));

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

Renderer2D::~Renderer2D() {
    if (m_Ebo != 0) {
        glDeleteBuffers(1, &m_Ebo);
        m_Ebo = 0;
    }
    if (m_Vbo != 0) {
        glDeleteBuffers(1, &m_Vbo);
        m_Vbo = 0;
    }
    if (m_Vao != 0) {
        glDeleteVertexArrays(1, &m_Vao);
        m_Vao = 0;
    }
}

void Renderer2D::Begin(const Camera& camera, bool resetStats) {
    if (resetStats) {
        m_Stats = {};
    }
    ResetBatch();

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    Shader* shader = m_Resources.Get(m_Shader);
    if (shader == nullptr || !shader->IsValid()) {
        m_BatchActive = false;
        return;
    }

    m_BatchActive = true;
    shader->Bind();
    shader->SetMat4("u_ViewProjection", camera.ViewProjection());

    int samplers[kMaxTextureSlots];
    for (int slot = 0; slot < kMaxTextureSlots; ++slot) {
        samplers[slot] = slot;
    }
    shader->SetIntArray("u_Textures", samplers, kMaxTextureSlots);
}

void Renderer2D::DrawQuad(const glm::mat4& transform, const glm::vec4& tint, const Texture* texture) {
    DrawQuad(transform, tint, texture, glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 1.0f));
}

void Renderer2D::DrawQuad(
    const glm::mat4& transform,
    const glm::vec4& tint,
    const Texture* texture,
    const glm::vec2& uvMin,
    const glm::vec2& uvMax) {
    Submit(transform, tint, texture, uvMin, uvMax);
}

void Renderer2D::DrawQuad(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& tint,
    const Texture* texture) {
    DrawQuad(FlatTransform(position, rotationRadians, scale), tint, texture);
}

void Renderer2D::DrawQuad(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& tint,
    const Texture* texture,
    const glm::vec2& uvMin,
    const glm::vec2& uvMax) {
    DrawQuad(FlatTransform(position, rotationRadians, scale), tint, texture, uvMin, uvMax);
}

void Renderer2D::DrawTriangle(const glm::mat4& transform, const glm::vec4& color) {
    if (!m_BatchActive) {
        return;
    }
    const glm::vec2 local[4] = {
        {0.0f, 0.5f},
        {-0.5f, -0.5f},
        {0.5f, -0.5f},
        {0.5f, -0.5f},
    };
    SubmitLocalQuad(local, transform, color);
}

void Renderer2D::DrawTriangle(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& color) {
    DrawTriangle(FlatTransform(position, rotationRadians, scale), color);
}

void Renderer2D::DrawDiamond(const glm::mat4& transform, const glm::vec4& color) {
    if (!m_BatchActive) {
        return;
    }
    const glm::vec2 local[4] = {
        {0.0f, -0.5f},
        {0.5f, 0.0f},
        {0.0f, 0.5f},
        {-0.5f, 0.0f},
    };
    SubmitLocalQuad(local, transform, color);
}

void Renderer2D::DrawDiamond(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& color) {
    DrawDiamond(FlatTransform(position, rotationRadians, scale), color);
}

void Renderer2D::DrawCircle(const glm::mat4& transform, const glm::vec4& color, int segments) {
    DrawRegularPolygon(transform, color, segments < 3 ? 3 : segments, 0.0f);
}

void Renderer2D::DrawCircle(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& color,
    int segments) {
    DrawCircle(FlatTransform(position, rotationRadians, scale), color, segments);
}

void Renderer2D::DrawRegularPolygon(
    const glm::mat4& transform,
    const glm::vec4& color,
    int sides,
    float startAngle) {
    if (!m_BatchActive || sides < 3) {
        return;
    }
    constexpr float kTwoPi = 6.28318530718f;

    auto point = [&](int index) -> glm::vec2 {
        const float angle = startAngle + (static_cast<float>(index % sides) / static_cast<float>(sides)) * kTwoPi;
        return glm::vec2(std::cos(angle) * 0.5f, std::sin(angle) * 0.5f);
    };

    for (int i = 0; i < sides; i += 2) {
        const glm::vec2 p0 = point(i);
        const glm::vec2 p1 = point(i + 1);
        const glm::vec2 p2 = (i + 1 < sides) ? point(i + 2) : p1;
        const glm::vec2 local[4] = {
            {0.0f, 0.0f},
            p0,
            p1,
            p2,
        };
        SubmitLocalQuad(local, transform, color);
    }
}

void Renderer2D::DrawRegularPolygon(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& color,
    int sides,
    float startAngle) {
    DrawRegularPolygon(FlatTransform(position, rotationRadians, scale), color, sides, startAngle);
}

void Renderer2D::DrawStar(const glm::mat4& transform, const glm::vec4& color, int points, float innerRatio) {
    if (!m_BatchActive || points < 3) {
        return;
    }
    constexpr float kTwoPi = 6.28318530718f;
    constexpr float kHalfPi = 1.57079632679f;
    const int total = points * 2;

    auto vertex = [&](int index) -> glm::vec2 {
        const int wrapped = index % total;
        const float angle = kHalfPi + (static_cast<float>(wrapped) / static_cast<float>(total)) * kTwoPi;
        const float radius = (wrapped % 2 == 0) ? 0.5f : (0.5f * innerRatio);
        return glm::vec2(std::cos(angle) * radius, std::sin(angle) * radius);
    };

    for (int i = 0; i < total; i += 2) {
        const glm::vec2 local[4] = {
            {0.0f, 0.0f},
            vertex(i),
            vertex(i + 1),
            vertex(i + 2),
        };
        SubmitLocalQuad(local, transform, color);
    }
}

void Renderer2D::DrawStar(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& color,
    int points,
    float innerRatio) {
    DrawStar(FlatTransform(position, rotationRadians, scale), color, points, innerRatio);
}

void Renderer2D::SubmitLocalQuad(const glm::vec2 local[4], const glm::mat4& transform, const glm::vec4& color) {
    if (m_QuadCount >= kMaxQuads) {
        Flush();
    }
    const int slot = FindTextureSlot(m_White);
    Vertex* vertex = &m_Vertices[static_cast<std::size_t>(m_QuadCount) * 4];
    for (int corner = 0; corner < 4; ++corner) {
        const glm::vec4 world = transform * glm::vec4(local[corner], 0.0f, 1.0f);
        vertex[corner].position[0] = world.x;
        vertex[corner].position[1] = world.y;
        vertex[corner].position[2] = world.z;
        vertex[corner].color[0] = color.x;
        vertex[corner].color[1] = color.y;
        vertex[corner].color[2] = color.z;
        vertex[corner].color[3] = color.w;
        vertex[corner].texCoord[0] = 0.0f;
        vertex[corner].texCoord[1] = 0.0f;
        vertex[corner].texIndex = static_cast<float>(slot);
    }
    ++m_QuadCount;
    ++m_Stats.quadCount;
}

void Renderer2D::Submit(
    const glm::mat4& transform,
    const glm::vec4& tint,
    const Texture* texture,
    const glm::vec2& uvMin,
    const glm::vec2& uvMax) {
    if (!m_BatchActive) {
        return;
    }

    if (texture == nullptr) {
        texture = &m_White;
    }
    if (m_QuadCount >= kMaxQuads) {
        Flush();
    }
    const int slot = FindTextureSlot(*texture);

    const glm::vec4 local[4] = {
        {-0.5f, -0.5f, 0.0f, 1.0f},
        {0.5f, -0.5f, 0.0f, 1.0f},
        {0.5f, 0.5f, 0.0f, 1.0f},
        {-0.5f, 0.5f, 0.0f, 1.0f},
    };
    const glm::vec2 uv[4] = {
        uvMin,
        glm::vec2(uvMax.x, uvMin.y),
        uvMax,
        glm::vec2(uvMin.x, uvMax.y),
    };

    Vertex* vertex = &m_Vertices[static_cast<std::size_t>(m_QuadCount) * 4];
    for (int corner = 0; corner < 4; ++corner) {
        const glm::vec4 world = transform * local[corner];
        vertex[corner].position[0] = world.x;
        vertex[corner].position[1] = world.y;
        vertex[corner].position[2] = world.z;
        vertex[corner].color[0] = tint.x;
        vertex[corner].color[1] = tint.y;
        vertex[corner].color[2] = tint.z;
        vertex[corner].color[3] = tint.w;
        vertex[corner].texCoord[0] = uv[corner].x;
        vertex[corner].texCoord[1] = uv[corner].y;
        vertex[corner].texIndex = static_cast<float>(slot);
    }

    ++m_QuadCount;
    ++m_Stats.quadCount;
}

void Renderer2D::End() {
    if (m_BatchActive) {
        Flush();
    }
    m_BatchActive = false;
    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}

bool Renderer2D::ReloadShader() {
    Shader* shader = m_Resources.Get(m_Shader);
    if (shader == nullptr) {
        return false;
    }
    return shader->Reload();
}

void Renderer2D::Flush() {
    if (m_QuadCount <= 0) {
        return;
    }
    Shader* shader = m_Resources.Get(m_Shader);
    if (shader == nullptr || !shader->IsValid()) {
        ResetBatch();
        return;
    }

    const GLsizeiptr bytes = static_cast<GLsizeiptr>(static_cast<std::size_t>(m_QuadCount) * 4 * sizeof(Vertex));
    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(m_Vertices.size() * sizeof(Vertex)),
        nullptr,
        GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, m_Vertices.data());

    for (int slot = 0; slot < kMaxTextureSlots; ++slot) {
        if (slot < m_TextureSlotCount && m_TextureSlots[static_cast<std::size_t>(slot)] != nullptr) {
            m_TextureSlots[static_cast<std::size_t>(slot)]->Bind(slot);
        } else {
            m_White.Bind(slot);
        }
    }

    glBindVertexArray(m_Vao);
    glDrawElements(GL_TRIANGLES, m_QuadCount * 6, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    ++m_Stats.drawCalls;
    ResetBatch();
}

void Renderer2D::ResetBatch() {
    m_QuadCount = 0;
    m_TextureSlots[0] = &m_White;
    for (int slot = 1; slot < kMaxTextureSlots; ++slot) {
        m_TextureSlots[static_cast<std::size_t>(slot)] = nullptr;
    }
    m_TextureSlotCount = 1;
}

int Renderer2D::FindTextureSlot(const Texture& texture) {
    for (int slot = 0; slot < m_TextureSlotCount; ++slot) {
        const Texture* bound = m_TextureSlots[static_cast<std::size_t>(slot)];
        if (bound != nullptr && bound->Id() == texture.Id()) {
            return slot;
        }
    }

    if (m_TextureSlotCount >= kMaxTextureSlots) {
        Flush();
    }

    const int slot = m_TextureSlotCount;
    m_TextureSlots[static_cast<std::size_t>(slot)] = &texture;
    ++m_TextureSlotCount;
    return slot;
}

}  // namespace hyko

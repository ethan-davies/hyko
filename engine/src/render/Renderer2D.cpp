#include "hyko/Renderer2D.h"

#include "hyko/ResourceManager.h"
#include "hyko/Shading.h"

#include <glad/gl.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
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

bool SameUniforms(const std::vector<ShaderUniform>& current, std::span<const ShaderUniform> next) {
    if (current.size() != next.size()) {
        return false;
    }
    for (std::size_t index = 0; index < current.size(); ++index) {
        if (current[index] != next[index]) {
            return false;
        }
    }
    return true;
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

void Renderer2D::Begin(const Camera& camera, bool resetStats, float timeSeconds) {
    if (resetStats) {
        m_Stats = {};
    }
    ResetBatch();
    m_Time = timeSeconds;
    m_ViewProjection = camera.ViewProjection();
    m_Camera = camera;
    m_HasCamera = true;
    m_DepthTest = false;
    m_Blend = BlendMode::Alpha;
    m_Custom = nullptr;
    m_Uniforms.clear();
    m_CustomTexture = nullptr;

    glEnable(GL_BLEND);
    ApplyBlendMode(BlendMode::Alpha);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    const Shader* shader = ActiveProgram();
    if (shader == nullptr || !shader->IsValid()) {
        m_BatchActive = false;
        return;
    }

    m_BatchActive = true;
    if (camera.Projection() == ProjectionMode::Orthographic) {
        glm::vec3 corners[4];
        camera.ViewRectCorners(corners);
        Aabb bounds;
        bounds.min = glm::vec2(corners[0].x, corners[0].y);
        bounds.max = bounds.min;
        for (int i = 1; i < 4; ++i) {
            bounds.min.x = std::min(bounds.min.x, corners[i].x);
            bounds.min.y = std::min(bounds.min.y, corners[i].y);
            bounds.max.x = std::max(bounds.max.x, corners[i].x);
            bounds.max.y = std::max(bounds.max.y, corners[i].y);
        }
        m_CullBounds = bounds;
    } else {
        m_CullBounds.reset();
    }
    shader->Bind();
    shader->SetMat4("u_ViewProjection", m_ViewProjection);
    shader->SetFloat("u_Time", m_Time);

    int samplers[kMaxTextureSlots];
    for (int slot = 0; slot < kMaxTextureSlots; ++slot) {
        samplers[slot] = slot;
    }
    shader->SetIntArray("u_Textures", samplers, kMaxTextureSlots);

    GLboolean scissor = GL_FALSE;
    glGetBooleanv(GL_SCISSOR_TEST, &scissor);
    m_ScissorWasEnabled = scissor == GL_TRUE;
    if (m_ScissorWasEnabled) {
        glGetIntegerv(GL_SCISSOR_BOX, m_BaseScissor);
    } else {
        GLint viewport[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, viewport);
        m_BaseScissor[0] = viewport[0];
        m_BaseScissor[1] = viewport[1];
        m_BaseScissor[2] = viewport[2];
        m_BaseScissor[3] = viewport[3];
    }
    m_ClipStack.clear();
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
    Submit2D(position, 0.0f, rotationRadians, scale, tint, texture, glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 1.0f));
}

void Renderer2D::DrawQuad(
    const glm::vec2& position,
    float rotationRadians,
    const glm::vec2& scale,
    const glm::vec4& tint,
    const Texture* texture,
    const glm::vec2& uvMin,
    const glm::vec2& uvMax) {
    Submit2D(position, 0.0f, rotationRadians, scale, tint, texture, uvMin, uvMax);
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
    const float texIndex = static_cast<float>(slot);
    const glm::vec3 axisX(transform[0]);
    const glm::vec3 axisY(transform[1]);
    const glm::vec3 origin(transform[3]);

    Vertex* vertex = &m_Vertices[static_cast<std::size_t>(m_QuadCount) * 4];
    for (int corner = 0; corner < 4; ++corner) {
        const float lx = local[corner].x;
        const float ly = local[corner].y;
        vertex[corner].position[0] = origin.x + axisX.x * lx + axisY.x * ly;
        vertex[corner].position[1] = origin.y + axisX.y * lx + axisY.y * ly;
        vertex[corner].position[2] = origin.z + axisX.z * lx + axisY.z * ly;
        vertex[corner].color[0] = color.x;
        vertex[corner].color[1] = color.y;
        vertex[corner].color[2] = color.z;
        vertex[corner].color[3] = color.w;
        vertex[corner].texCoord[0] = 0.0f;
        vertex[corner].texCoord[1] = 0.0f;
        vertex[corner].texIndex = texIndex;
    }
    ++m_QuadCount;
    ++m_Stats.quadCount;
}

void Renderer2D::Submit2D(
    const glm::vec2& position,
    float z,
    float rotationRadians,
    const glm::vec2& scale,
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
    const float texIndex = static_cast<float>(slot);

    const float hx = scale.x * 0.5f;
    const float hy = scale.y * 0.5f;
    float rx = hx;
    float ry = 0.0f;
    float ux = 0.0f;
    float uy = hy;
    if (rotationRadians != 0.0f) {
        const float c = std::cos(rotationRadians);
        const float s = std::sin(rotationRadians);
        rx = c * hx;
        ry = s * hx;
        ux = -s * hy;
        uy = c * hy;
    }

    Vertex* vertex = &m_Vertices[static_cast<std::size_t>(m_QuadCount) * 4];
    // Bottom-left
    vertex[0].position[0] = position.x - rx - ux;
    vertex[0].position[1] = position.y - ry - uy;
    vertex[0].position[2] = z;
    vertex[0].texCoord[0] = uvMin.x;
    vertex[0].texCoord[1] = uvMin.y;
    // Bottom-right
    vertex[1].position[0] = position.x + rx - ux;
    vertex[1].position[1] = position.y + ry - uy;
    vertex[1].position[2] = z;
    vertex[1].texCoord[0] = uvMax.x;
    vertex[1].texCoord[1] = uvMin.y;
    // Top-right
    vertex[2].position[0] = position.x + rx + ux;
    vertex[2].position[1] = position.y + ry + uy;
    vertex[2].position[2] = z;
    vertex[2].texCoord[0] = uvMax.x;
    vertex[2].texCoord[1] = uvMax.y;
    // Top-left
    vertex[3].position[0] = position.x - rx + ux;
    vertex[3].position[1] = position.y - ry + uy;
    vertex[3].position[2] = z;
    vertex[3].texCoord[0] = uvMin.x;
    vertex[3].texCoord[1] = uvMax.y;

    for (int corner = 0; corner < 4; ++corner) {
        vertex[corner].color[0] = tint.x;
        vertex[corner].color[1] = tint.y;
        vertex[corner].color[2] = tint.z;
        vertex[corner].color[3] = tint.w;
        vertex[corner].texIndex = texIndex;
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
    const float texIndex = static_cast<float>(slot);

    const glm::vec3 halfX = glm::vec3(transform[0]) * 0.5f;
    const glm::vec3 halfY = glm::vec3(transform[1]) * 0.5f;
    const glm::vec3 origin(transform[3]);

    Vertex* vertex = &m_Vertices[static_cast<std::size_t>(m_QuadCount) * 4];
    // Bottom-left (-0.5, -0.5)
    vertex[0].position[0] = origin.x - halfX.x - halfY.x;
    vertex[0].position[1] = origin.y - halfX.y - halfY.y;
    vertex[0].position[2] = origin.z - halfX.z - halfY.z;
    vertex[0].texCoord[0] = uvMin.x;
    vertex[0].texCoord[1] = uvMin.y;
    // Bottom-right (+0.5, -0.5)
    vertex[1].position[0] = origin.x + halfX.x - halfY.x;
    vertex[1].position[1] = origin.y + halfX.y - halfY.y;
    vertex[1].position[2] = origin.z + halfX.z - halfY.z;
    vertex[1].texCoord[0] = uvMax.x;
    vertex[1].texCoord[1] = uvMin.y;
    // Top-right (+0.5, +0.5)
    vertex[2].position[0] = origin.x + halfX.x + halfY.x;
    vertex[2].position[1] = origin.y + halfX.y + halfY.y;
    vertex[2].position[2] = origin.z + halfX.z + halfY.z;
    vertex[2].texCoord[0] = uvMax.x;
    vertex[2].texCoord[1] = uvMax.y;
    // Top-left (-0.5, +0.5)
    vertex[3].position[0] = origin.x - halfX.x + halfY.x;
    vertex[3].position[1] = origin.y - halfX.y + halfY.y;
    vertex[3].position[2] = origin.z - halfX.z + halfY.z;
    vertex[3].texCoord[0] = uvMin.x;
    vertex[3].texCoord[1] = uvMax.y;

    for (int corner = 0; corner < 4; ++corner) {
        vertex[corner].color[0] = tint.x;
        vertex[corner].color[1] = tint.y;
        vertex[corner].color[2] = tint.z;
        vertex[corner].color[3] = tint.w;
        vertex[corner].texIndex = texIndex;
    }

    ++m_QuadCount;
    ++m_Stats.quadCount;
}

void Renderer2D::SetDrawState(BlendMode blend, const Shader* shader, std::span<const ShaderUniform> uniforms) {
    if (!m_BatchActive) {
        return;
    }
    if (shader == nullptr || !shader->IsValid()) {
        shader = nullptr;
        uniforms = {};
    }
    if (blend == m_Blend && shader == m_Custom && SameUniforms(m_Uniforms, uniforms)) {
        return;
    }
    Flush();
    m_Blend = blend;
    m_Custom = shader;
    m_Uniforms.assign(uniforms.begin(), uniforms.end());
    m_CustomTexture = nullptr;
    ApplyBlendMode(m_Blend);
}

void Renderer2D::SetDepthTest(bool enabled) {
    if (enabled == m_DepthTest) {
        return;
    }
    if (m_BatchActive) {
        Flush();
    }
    m_DepthTest = enabled;
    if (enabled) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
    } else {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
    }
}

void Renderer2D::End() {
    if (m_BatchActive) {
        Flush();
    }
    m_ClipStack.clear();
    ApplyClip();
    if (m_DepthTest) {
        m_DepthTest = false;
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
    }
    m_BatchActive = false;
    m_Custom = nullptr;
    m_Uniforms.clear();
    m_CustomTexture = nullptr;
    m_Blend = BlendMode::Alpha;
    ApplyBlendMode(BlendMode::Alpha);
    m_CullBounds.reset();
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

const Shader* Renderer2D::ActiveProgram() const {
    if (m_Custom != nullptr && m_Custom->IsValid()) {
        return m_Custom;
    }
    return m_Resources.Get(m_Shader);
}

Renderer2D::ScissorRect Renderer2D::BoundsToScissor(const Aabb& bounds) const {
    ScissorRect scissor;
    scissor.x = m_BaseScissor[0];
    scissor.y = m_BaseScissor[1];
    scissor.width = m_BaseScissor[2];
    scissor.height = m_BaseScissor[3];
    const int vpW = m_Camera.ViewportWidth();
    const int vpH = m_Camera.ViewportHeight();
    if (!m_HasCamera || vpW <= 0 || vpH <= 0) {
        return scissor;
    }
    const glm::vec2 pixels(static_cast<float>(vpW), static_cast<float>(vpH));
    const glm::vec2 a = m_Camera.WorldToScreen(bounds.min, pixels);
    const glm::vec2 b = m_Camera.WorldToScreen(bounds.max, pixels);
    const float left = std::min(a.x, b.x);
    const float right = std::max(a.x, b.x);
    const float top = std::min(a.y, b.y);
    const float bottom = std::max(a.y, b.y);
    scissor.x = m_Camera.ViewportX() + static_cast<int>(std::floor(left));
    scissor.y = m_Camera.ViewportY() + static_cast<int>(std::floor(static_cast<float>(vpH) - bottom));
    scissor.width = std::max(0, static_cast<int>(std::ceil(right)) - static_cast<int>(std::floor(left)));
    scissor.height = std::max(0, static_cast<int>(std::ceil(bottom)) - static_cast<int>(std::floor(top)));
    return scissor;
}

void Renderer2D::ApplyClip() {
    if (m_ClipStack.empty()) {
        if (m_ScissorWasEnabled) {
            glEnable(GL_SCISSOR_TEST);
            glScissor(m_BaseScissor[0], m_BaseScissor[1], m_BaseScissor[2], m_BaseScissor[3]);
        } else {
            glDisable(GL_SCISSOR_TEST);
        }
        return;
    }
    int x0 = m_BaseScissor[0];
    int y0 = m_BaseScissor[1];
    int x1 = m_BaseScissor[0] + m_BaseScissor[2];
    int y1 = m_BaseScissor[1] + m_BaseScissor[3];
    for (const ScissorRect& clip : m_ClipStack) {
        x0 = std::max(x0, clip.x);
        y0 = std::max(y0, clip.y);
        x1 = std::min(x1, clip.x + clip.width);
        y1 = std::min(y1, clip.y + clip.height);
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
}

void Renderer2D::PushClip(const Aabb& bounds) {
    if (m_BatchActive) {
        Flush();
    }
    m_ClipStack.push_back(BoundsToScissor(bounds));
    ApplyClip();
}

void Renderer2D::PopClip() {
    if (m_BatchActive) {
        Flush();
    }
    if (!m_ClipStack.empty()) {
        m_ClipStack.pop_back();
    }
    ApplyClip();
}

void Renderer2D::Flush() {
    if (m_QuadCount <= 0) {
        return;
    }
    const Shader* shader = ActiveProgram();
    if (shader == nullptr || !shader->IsValid()) {
        ResetBatch();
        m_CustomTexture = nullptr;
        return;
    }

    ApplyBlendMode(m_Blend);
    shader->Bind();
    shader->SetMat4("u_ViewProjection", m_ViewProjection);
    shader->SetFloat("u_Time", m_Time);

    if (m_Custom != nullptr) {
        const Texture* texture = m_CustomTexture != nullptr ? m_CustomTexture : &m_White;
        texture->Bind(0);
        shader->SetInt("u_Texture", 0);
        const float width = static_cast<float>(std::max(texture->Width(), 1));
        const float height = static_cast<float>(std::max(texture->Height(), 1));
        shader->SetVec2("u_TexelSize", glm::vec2(1.0f / width, 1.0f / height));
        ApplyUserUniforms(*shader, m_Uniforms, m_Resources, m_White, 1);
    } else {
        int samplers[kMaxTextureSlots];
        for (int slot = 0; slot < kMaxTextureSlots; ++slot) {
            samplers[slot] = slot;
        }
        shader->SetIntArray("u_Textures", samplers, kMaxTextureSlots);
        for (int slot = 0; slot < kMaxTextureSlots; ++slot) {
            if (slot < m_TextureSlotCount && m_TextureSlots[static_cast<std::size_t>(slot)] != nullptr) {
                m_TextureSlots[static_cast<std::size_t>(slot)]->Bind(slot);
            } else {
                m_White.Bind(slot);
            }
        }
    }

    const GLsizeiptr bytes = static_cast<GLsizeiptr>(static_cast<std::size_t>(m_QuadCount) * 4 * sizeof(Vertex));
    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(m_Vertices.size() * sizeof(Vertex)),
        nullptr,
        GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, m_Vertices.data());

    glBindVertexArray(m_Vao);
    glDrawElements(GL_TRIANGLES, m_QuadCount * 6, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    ++m_Stats.drawCalls;
    ResetBatch();
    m_CustomTexture = nullptr;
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
    if (m_Custom != nullptr) {
        if (m_QuadCount > 0 && m_CustomTexture != nullptr && m_CustomTexture->Id() != texture.Id()) {
            Flush();
        }
        m_CustomTexture = &texture;
        return 0;
    }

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

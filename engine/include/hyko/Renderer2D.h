#pragma once

#include "hyko/Aabb.h"
#include "hyko/Camera.h"
#include "hyko/Handle.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"
#include "hyko/Texture.h"

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace hyko {

class ResourceManager;

class Renderer2D {
public:
    struct Statistics {
        std::uint32_t drawCalls = 0;
        std::uint32_t quadCount = 0;
    };

    Renderer2D(ResourceManager& resources, ShaderHandle shader);
    ~Renderer2D();

    Renderer2D(const Renderer2D&) = delete;
    Renderer2D& operator=(const Renderer2D&) = delete;

    // `resetStats` is false for a later pass in the same frame, so the counts keep growing.
    // `timeSeconds` is written to `u_Time` on the active shader.
    void Begin(const Camera& camera, bool resetStats = true, float timeSeconds = 0.0f);
    // Flushes when the blend mode, shader, or uniform values change.
    // A null or invalid shader uses the built-in quad shader.
    void SetDrawState(BlendMode blend, const Shader* shader, std::span<const ShaderUniform> uniforms);
    // Read-only depth test for perspective billboards. Flushes before the state changes.
    void SetDepthTest(bool enabled);
    const Camera* ActiveCamera() const { return m_HasCamera ? &m_Camera : nullptr; }
    void DrawQuad(
        const glm::mat4& transform,
        const glm::vec4& tint,
        const Texture* texture = nullptr);
    void DrawQuad(
        const glm::mat4& transform,
        const glm::vec4& tint,
        const Texture* texture,
        const glm::vec2& uvMin,
        const glm::vec2& uvMax);
    void DrawQuad(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& tint,
        const Texture* texture = nullptr);
    void DrawQuad(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& tint,
        const Texture* texture,
        const glm::vec2& uvMin,
        const glm::vec2& uvMax);
    void DrawTriangle(const glm::mat4& transform, const glm::vec4& color);
    void DrawTriangle(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& color);
    void DrawDiamond(const glm::mat4& transform, const glm::vec4& color);
    void DrawDiamond(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& color);
    void DrawCircle(const glm::mat4& transform, const glm::vec4& color, int segments = 32);
    void DrawCircle(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& color,
        int segments = 32);
    void DrawRegularPolygon(
        const glm::mat4& transform,
        const glm::vec4& color,
        int sides,
        float startAngle = 0.0f);
    void DrawRegularPolygon(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& color,
        int sides,
        float startAngle = 0.0f);
    void DrawStar(
        const glm::mat4& transform,
        const glm::vec4& color,
        int points = 5,
        float innerRatio = 0.42f);
    void DrawStar(
        const glm::vec2& position,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& color,
        int points = 5,
        float innerRatio = 0.42f);
    void End();
    // Pixel clip in the active camera, intersected with the scissor captured at Begin.
    // Flushes before the scissor changes. Push and pop must be balanced before End.
    void PushClip(const Aabb& bounds);
    void PopClip();

    // Counts since the last Begin that reset them.
    const Statistics& Stats() const { return m_Stats; }
    // World-space XY cull bounds for the active orthographic camera, or empty for perspective.
    const std::optional<Aabb>& CullBounds() const { return m_CullBounds; }

    bool ReloadShader();

private:
    static constexpr int kMaxQuads = 10000;
    static constexpr int kMaxVertices = kMaxQuads * 4;
    static constexpr int kMaxTextureSlots = 16;

    struct Vertex {
        float position[3];
        float color[4];
        float texCoord[2];
        float texIndex;
    };

    void Submit(
        const glm::mat4& transform,
        const glm::vec4& tint,
        const Texture* texture,
        const glm::vec2& uvMin,
        const glm::vec2& uvMax);
    void Submit2D(
        const glm::vec2& position,
        float z,
        float rotationRadians,
        const glm::vec2& scale,
        const glm::vec4& tint,
        const Texture* texture,
        const glm::vec2& uvMin,
        const glm::vec2& uvMax);
    void SubmitLocalQuad(const glm::vec2 local[4], const glm::mat4& transform, const glm::vec4& color);
    void Flush();
    void ResetBatch();
    void ApplyClip();
    struct ScissorRect {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };
    ScissorRect BoundsToScissor(const Aabb& bounds) const;
    int FindTextureSlot(const Texture& texture);
    const Shader* ActiveProgram() const;

    ResourceManager& m_Resources;
    ShaderHandle m_Shader;
    Texture m_White;
    std::uint32_t m_Vao = 0;
    std::uint32_t m_Vbo = 0;
    std::uint32_t m_Ebo = 0;
    std::vector<Vertex> m_Vertices;
    std::array<const Texture*, kMaxTextureSlots> m_TextureSlots{};
    int m_TextureSlotCount = 0;
    int m_QuadCount = 0;
    bool m_BatchActive = false;
    BlendMode m_Blend = BlendMode::Alpha;
    const Shader* m_Custom = nullptr;
    std::vector<ShaderUniform> m_Uniforms;
    const Texture* m_CustomTexture = nullptr;
    glm::mat4 m_ViewProjection{1.0f};
    Camera m_Camera;
    bool m_HasCamera = false;
    bool m_DepthTest = false;
    float m_Time = 0.0f;
    std::optional<Aabb> m_CullBounds;
    Statistics m_Stats;
    bool m_ScissorWasEnabled = false;
    int m_BaseScissor[4] = {0, 0, 0, 0};
    std::vector<ScissorRect> m_ClipStack;
};

}  // namespace hyko

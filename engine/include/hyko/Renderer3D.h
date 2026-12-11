#pragma once

#include "hyko/Camera.h"
#include "hyko/Components.h"
#include "hyko/Environment.h"
#include "hyko/Frustum.h"
#include "hyko/Handle.h"
#include "hyko/ShadowMap.h"
#include "hyko/Texture.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <span>
#include <vector>

namespace hyko {

class Mesh;
class ResourceManager;
class Shader;

enum class ViewMode {
    Lit = 0,
    Unlit = 1,
    Wireframe = 2,
    Normals = 3,
    LightingOnly = 4,
};

// One depth-tested pass. Begin turns on depth testing and backface culling.
// Sprites are drawn afterward with the depth test off.
class Renderer3D {
public:
    static constexpr int kMaxPointLights = 4;
    static constexpr int kMaxSpotLights = 4;
    static constexpr int kCascadeCount = ShadowMap::kCascades;

    struct DirectionalLight {
        // Direction the light travels, from the source toward the scene.
        glm::vec3 direction{-0.35f, -1.0f, -0.4f};
        glm::vec3 color{1.0f};
        float intensity = 1.0f;
        bool castShadows = false;
    };

    struct PointLight {
        glm::vec3 position{0.0f};
        glm::vec3 color{1.0f};
        float intensity = 1.0f;
        float range = 10.0f;
        bool castShadows = false;
    };

    struct SpotLight {
        glm::vec3 position{0.0f};
        glm::vec3 direction{0.0f, -1.0f, 0.0f};
        glm::vec3 color{1.0f};
        float intensity = 1.0f;
        float range = 10.0f;
        float innerCos = 0.94f;
        float outerCos = 0.82f;
        bool castShadows = false;
    };

    struct ShadowCaster {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        Aabb3 bounds{};
        // Empty leaves the mesh rigid. Otherwise a bone palette in mesh-local space.
        std::vector<glm::mat4> bones;
    };

    struct Statistics {
        std::uint32_t drawCalls = 0;
        std::uint32_t opaqueDraws = 0;
        std::uint32_t transparentDraws = 0;
        std::uint32_t skinnedDraws = 0;
        std::uint32_t triangles = 0;
        std::uint32_t vertices = 0;
        std::uint32_t shadowDrawCalls = 0;
        std::uint32_t shadowTriangles = 0;
        std::uint32_t pointLights = 0;
        std::uint32_t spotLights = 0;
        std::uint32_t shadowLights = 0;
        bool skyboxDrawn = false;
    };

    Renderer3D(ResourceManager& resources, ShaderHandle shader);
    ~Renderer3D();

    Renderer3D(const Renderer3D&) = delete;
    Renderer3D& operator=(const Renderer3D&) = delete;

    void SetDirectionalLight(const DirectionalLight& light);
    void SetPointLights(std::span<const PointLight> lights);
    void SetSpotLights(std::span<const SpotLight> lights);
    // Null hides the sky and falls back to a flat ambient term.
    void SetSkybox(const SkyboxComponent* sky, const glm::vec3& sunDirection);
    void SetViewMode(ViewMode mode) { m_ViewMode = mode; }
    ViewMode GetViewMode() const { return m_ViewMode; }

    void Begin(const Camera& camera, float timeSeconds = 0.0f, bool resetStats = true);
    const Camera& ViewCamera() const { return m_Camera; }
    const Statistics& Stats() const { return m_Stats; }
    void RenderShadows(std::span<const ShadowCaster> casters);
    void DrawSkybox();
    // `shader` replaces the built-in lit shader when it is valid.
    // A null map samples a white (or flat-normal) texture, so scalar factors still apply.
    // Transparent draws leave the depth buffer unchanged.
    void Draw(
        const Mesh& mesh,
        const glm::mat4& model,
        const MaterialComponent& material,
        const Texture* albedo,
        const Texture* normal,
        const Texture* metallicRoughness,
        const Texture* ao,
        const Texture* emissive,
        const Shader* shader,
        bool transparent,
        std::span<const glm::mat4> bones);
    void DrawOutline(
        const Mesh& mesh,
        const glm::mat4& model,
        std::span<const glm::mat4> bones,
        const glm::vec4& color,
        float thicknessPx,
        int viewportWidth,
        int viewportHeight);
    void End();

private:
    void ApplyFrameUniforms(const Shader& shader) const;
    void ApplyMaterial(
        const Shader& shader,
        const MaterialComponent& material,
        const Texture* albedo,
        const Texture* normal,
        const Texture* metallicRoughness,
        const Texture* ao,
        const Texture* emissive) const;
    void DrawDepth(const Shader& shader, const glm::mat4& viewProjection, std::span<const ShadowCaster> casters);
    void ApplyBones(const Shader& shader, std::span<const glm::mat4> bones) const;

    ResourceManager& m_Resources;
    ShaderHandle m_Shader;
    ShaderHandle m_DepthShader;
    ShaderHandle m_PointShader;
    ShaderHandle m_OutlineShader;
    Environment m_Environment;
    ShadowMap m_Shadows;
    Camera m_Camera;
    DirectionalLight m_Directional;
    std::array<PointLight, kMaxPointLights> m_Points{};
    std::array<SpotLight, kMaxSpotLights> m_Spots{};
    int m_PointCount = 0;
    int m_SpotCount = 0;
    bool m_DirShadow = false;
    std::array<glm::mat4, kCascadeCount> m_CascadeMatrices{};
    std::array<float, kCascadeCount> m_CascadeSplits{};
    std::array<int, kMaxPointLights> m_PointShadowIndex{};
    std::array<int, kMaxSpotLights> m_SpotShadowIndex{};
    std::array<glm::mat4, ShadowMap::kSpotShadows> m_SpotMatrices{};
    bool m_Active = false;
    ViewMode m_ViewMode = ViewMode::Lit;
    float m_Time = 0.0f;
    Texture m_White;
    Texture m_FlatNormal;
    std::uint32_t m_BoneUbo = 0;
    Statistics m_Stats{};
};

}  // namespace hyko

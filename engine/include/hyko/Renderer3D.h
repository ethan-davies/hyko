#pragma once

#include "hyko/Camera.h"
#include "hyko/Components.h"
#include "hyko/Handle.h"
#include "hyko/Texture.h"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <span>

namespace hyko {

class Mesh;
class ResourceManager;
class Shader;

// One depth-tested pass. Begin turns on depth testing and backface culling.
// Sprites are drawn afterward with the depth test off.
class Renderer3D {
public:
    static constexpr int kMaxPointLights = 4;

    struct DirectionalLight {
        // Direction the light travels, from the source toward the scene.
        glm::vec3 direction{-0.35f, -1.0f, -0.4f};
        glm::vec3 color{1.0f};
        float intensity = 1.0f;
    };

    struct PointLight {
        glm::vec3 position{0.0f};
        glm::vec3 color{1.0f};
        float intensity = 1.0f;
        float range = 10.0f;
    };

    Renderer3D(ResourceManager& resources, ShaderHandle shader);
    ~Renderer3D() = default;

    Renderer3D(const Renderer3D&) = delete;
    Renderer3D& operator=(const Renderer3D&) = delete;

    void SetDirectionalLight(const DirectionalLight& light);
    void SetPointLights(std::span<const PointLight> lights);

    void Begin(const Camera& camera);
    // `shader` replaces the built-in lit shader when it is valid.
    // A null albedo samples a white texture, so `material.albedo` still tints the mesh.
    void Draw(
        const Mesh& mesh,
        const glm::mat4& model,
        const MaterialComponent& material,
        const Texture* albedo,
        const Shader* shader);
    void End();

private:
    void ApplyFrameUniforms(const Shader& shader) const;
    void ApplyMaterial(const Shader& shader, const MaterialComponent& material, const Texture* albedo) const;

    ResourceManager& m_Resources;
    ShaderHandle m_Shader;
    Camera m_Camera;
    DirectionalLight m_Directional;
    std::array<PointLight, kMaxPointLights> m_Points{};
    int m_PointCount = 0;
    bool m_Active = false;
    Texture m_White;
};

}  // namespace hyko

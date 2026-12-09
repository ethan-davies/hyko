#include "hyko/Renderer3D.h"

#include "hyko/Mesh.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Texture.h"

#include <glad/gl.h>

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/mat3x3.hpp>

#include <algorithm>
#include <cmath>
#include <string>

namespace hyko {

Renderer3D::Renderer3D(ResourceManager& resources, ShaderHandle shader)
    : m_Resources(resources)
    , m_Shader(shader)
    , m_White(Texture::White()) {
    m_Directional.direction = glm::normalize(glm::vec3(-0.35f, -1.0f, -0.4f));
}

void Renderer3D::SetDirectionalLight(const DirectionalLight& light) {
    m_Directional = light;
    if (glm::dot(m_Directional.direction, m_Directional.direction) > 1.0e-8f) {
        m_Directional.direction = glm::normalize(m_Directional.direction);
    } else {
        m_Directional.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    }
}

void Renderer3D::SetPointLights(std::span<const PointLight> lights) {
    m_PointCount = static_cast<int>(std::min(lights.size(), static_cast<std::size_t>(kMaxPointLights)));
    for (int index = 0; index < m_PointCount; ++index) {
        m_Points[static_cast<std::size_t>(index)] = lights[static_cast<std::size_t>(index)];
    }
}

void Renderer3D::Begin(const Camera& camera) {
    m_Camera = camera;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    const Shader* shader = m_Resources.Get(m_Shader);
    m_Active = shader != nullptr && shader->IsValid();
}

void Renderer3D::ApplyFrameUniforms(const Shader& shader) const {
    shader.SetMat4("u_ViewProjection", m_Camera.ViewProjection());
    shader.SetVec3("u_CameraPosition", m_Camera.Position());
    shader.SetVec3("u_DirLightDirection", m_Directional.direction);
    shader.SetVec3("u_DirLightColor", m_Directional.color);
    shader.SetFloat("u_DirLightIntensity", m_Directional.intensity);
    shader.SetInt("u_PointLightCount", m_PointCount);
    for (int index = 0; index < kMaxPointLights; ++index) {
        const PointLight& light = m_Points[static_cast<std::size_t>(index)];
        const std::string slot = std::to_string(index);
        shader.SetVec3("u_PointLightPositions[" + slot + "]", light.position);
        shader.SetVec3("u_PointLightColors[" + slot + "]", light.color);
        shader.SetFloat("u_PointLightIntensities[" + slot + "]", light.intensity);
        shader.SetFloat("u_PointLightRanges[" + slot + "]", light.range);
    }
    shader.SetInt("u_AlbedoMap", 0);
}

void Renderer3D::ApplyMaterial(const Shader& shader, const MaterialComponent& material, const Texture* albedo) const {
    const Texture* texture = albedo != nullptr ? albedo : &m_White;
    texture->Bind(0);
    shader.SetVec4("u_Albedo", material.albedo);
    shader.SetFloat("u_Metallic", material.metallic);
    shader.SetFloat("u_Roughness", material.roughness);
    shader.SetVec3("u_Emissive", material.emissive);
}

void Renderer3D::Draw(
    const Mesh& mesh,
    const glm::mat4& model,
    const MaterialComponent& material,
    const Texture* albedo,
    const Shader* shader) {
    if (!m_Active || mesh.IndexCount() == 0) {
        return;
    }
    const Shader* program = m_Resources.Get(m_Shader);
    if (shader != nullptr && shader->IsValid()) {
        program = shader;
    }
    if (program == nullptr || !program->IsValid()) {
        return;
    }

    glm::mat3 normal(1.0f);
    const glm::mat3 linear(model);
    if (std::abs(glm::determinant(linear)) > 1.0e-8f) {
        normal = glm::transpose(glm::inverse(linear));
    }

    program->Bind();
    ApplyFrameUniforms(*program);
    ApplyMaterial(*program, material, albedo);
    program->SetMat4("u_Model", model);
    program->SetMat3("u_NormalMatrix", normal);
    mesh.Draw();
}

void Renderer3D::End() {}

}  // namespace hyko

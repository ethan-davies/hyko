#include "hyko/Renderer3D.h"

#include "hyko/AssetPath.h"
#include "hyko/Mesh.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"

#include <glad/gl.h>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat3x3.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace hyko {
namespace {

struct SavedPass {
    std::int32_t framebuffer = 0;
    std::int32_t viewport[4]{};
    std::int32_t scissorBox[4]{};
    std::int32_t polygonMode[2]{GL_FILL, GL_FILL};
    std::int32_t cullFace = GL_BACK;
    std::uint8_t scissor = GL_FALSE;
    std::uint8_t cull = GL_FALSE;
    std::uint8_t depth = GL_FALSE;
    std::uint8_t blend = GL_FALSE;
    std::uint8_t depthMask = GL_TRUE;
    std::uint8_t polygonOffset = GL_FALSE;
    float clearColor[4]{0.0f, 0.0f, 0.0f, 1.0f};

    void Save() {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
        glGetIntegerv(GL_POLYGON_MODE, polygonMode);
        glGetIntegerv(GL_CULL_FACE_MODE, &cullFace);
        scissor = glIsEnabled(GL_SCISSOR_TEST);
        cull = glIsEnabled(GL_CULL_FACE);
        depth = glIsEnabled(GL_DEPTH_TEST);
        blend = glIsEnabled(GL_BLEND);
        polygonOffset = glIsEnabled(GL_POLYGON_OFFSET_FILL);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clearColor);
    }

    void Restore() const {
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<std::uint32_t>(framebuffer));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
        scissor ? glEnable(GL_SCISSOR_TEST) : glDisable(GL_SCISSOR_TEST);
        glPolygonMode(GL_FRONT_AND_BACK, static_cast<std::uint32_t>(polygonMode[0]));
        glCullFace(static_cast<std::uint32_t>(cullFace));
        cull ? glEnable(GL_CULL_FACE) : glDisable(GL_CULL_FACE);
        depth ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST);
        blend ? glEnable(GL_BLEND) : glDisable(GL_BLEND);
        polygonOffset ? glEnable(GL_POLYGON_OFFSET_FILL) : glDisable(GL_POLYGON_OFFSET_FILL);
        glDepthMask(depthMask);
        glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
};

glm::vec3 UpFor(const glm::vec3& direction) {
    return std::abs(direction.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
}

glm::mat4 PointFaceView(int face, const glm::vec3& position) {
    const glm::vec3 directions[6] = {
        {1.0f, 0.0f, 0.0f},
        {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, -1.0f},
    };
    const glm::vec3 ups[6] = {
        {0.0f, -1.0f, 0.0f},
        {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f},
        {0.0f, 0.0f, -1.0f},
        {0.0f, -1.0f, 0.0f},
        {0.0f, -1.0f, 0.0f},
    };
    return glm::lookAt(position, position + directions[face], ups[face]);
}

void BindRaw(int slot, std::uint32_t target, std::uint32_t id) {
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(target, id);
}

}  // namespace

Renderer3D::Renderer3D(ResourceManager& resources, ShaderHandle shader)
    : m_Resources(resources)
    , m_Shader(shader)
    , m_DepthShader(resources.LoadShader(AssetPath("shaders/depth.vert"), AssetPath("shaders/depth.frag")))
    , m_PointShader(resources.LoadShader(AssetPath("shaders/depth.vert"), AssetPath("shaders/depth_point.frag")))
    , m_OutlineShader(resources.LoadShader(AssetPath("shaders/outline.vert"), AssetPath("shaders/outline.frag")))
    , m_Environment(resources)
    , m_White(Texture::White())
    , m_FlatNormal(Texture::Create(1, 1, std::array<unsigned char, 4>{128, 128, 255, 255}.data())) {
    m_Directional.direction = glm::normalize(glm::vec3(-0.35f, -1.0f, -0.4f));
    m_PointShadowIndex.fill(-1);
    m_SpotShadowIndex.fill(-1);
    glGenBuffers(1, &m_BoneUbo);
    glBindBuffer(GL_UNIFORM_BUFFER, m_BoneUbo);
    glBufferData(GL_UNIFORM_BUFFER, static_cast<GLsizeiptr>(sizeof(glm::mat4) * static_cast<std::size_t>(kMaxBones)), nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

Renderer3D::~Renderer3D() {
    if (m_BoneUbo != 0) {
        glDeleteBuffers(1, &m_BoneUbo);
        m_BoneUbo = 0;
    }
}

void Renderer3D::SetDirectionalLight(const DirectionalLight& light) {
    m_Directional = light;
    if (glm::dot(m_Directional.direction, m_Directional.direction) > 1.0e-8f) {
        m_Directional.direction = glm::normalize(m_Directional.direction);
    } else {
        m_Directional.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    }
    m_Directional.intensity = std::max(m_Directional.intensity, 0.0f);
}

void Renderer3D::SetPointLights(std::span<const PointLight> lights) {
    m_PointCount = static_cast<int>(std::min(lights.size(), static_cast<std::size_t>(kMaxPointLights)));
    for (int index = 0; index < m_PointCount; ++index) {
        PointLight light = lights[static_cast<std::size_t>(index)];
        light.intensity = std::max(light.intensity, 0.0f);
        light.range = std::max(light.range, 0.05f);
        m_Points[static_cast<std::size_t>(index)] = light;
    }
    m_PointShadowIndex.fill(-1);
}

void Renderer3D::SetSpotLights(std::span<const SpotLight> lights) {
    m_SpotCount = static_cast<int>(std::min(lights.size(), static_cast<std::size_t>(kMaxSpotLights)));
    for (int index = 0; index < m_SpotCount; ++index) {
        SpotLight light = lights[static_cast<std::size_t>(index)];
        light.intensity = std::max(light.intensity, 0.0f);
        light.range = std::max(light.range, 0.05f);
        if (glm::dot(light.direction, light.direction) > 1.0e-8f) {
            light.direction = glm::normalize(light.direction);
        } else {
            light.direction = glm::vec3(0.0f, -1.0f, 0.0f);
        }
        light.innerCos = std::clamp(light.innerCos, -1.0f, 1.0f);
        light.outerCos = std::clamp(light.outerCos, -1.0f, 1.0f);
        if (light.innerCos < light.outerCos) {
            std::swap(light.innerCos, light.outerCos);
        }
        m_Spots[static_cast<std::size_t>(index)] = light;
    }
    m_SpotShadowIndex.fill(-1);
}

void Renderer3D::SetSkybox(const SkyboxComponent* sky, const glm::vec3& sunDirection) {
    m_Environment.Sync(sky, sunDirection);
}

void Renderer3D::Begin(const Camera& camera, float timeSeconds, bool resetStats) {
    if (resetStats) {
        m_Stats = {};
    }
    m_Camera = camera;
    m_Time = timeSeconds;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_BLEND);
    ApplyBlendMode(BlendMode::Alpha);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    m_Shadows.Ensure();

    const Shader* shader = m_Resources.Get(m_Shader);
    m_Active = shader != nullptr && shader->IsValid();
}

void Renderer3D::DrawDepth(const Shader& shader, const glm::mat4& viewProjection, std::span<const ShadowCaster> casters) {
    const Frustum frustum = Frustum::FromViewProjection(viewProjection);
    shader.Bind();
    shader.SetMat4("u_LightViewProjection", viewProjection);
    for (const ShadowCaster& caster : casters) {
        if (caster.mesh == nullptr || caster.mesh->IndexCount() == 0 || !frustum.Intersects(caster.bounds)) {
            continue;
        }
        shader.SetMat4("u_Model", caster.model);
        ApplyBones(shader, caster.bones);
        caster.mesh->Draw();
        ++m_Stats.shadowDrawCalls;
        m_Stats.shadowTriangles += caster.mesh->IndexCount() / 3u;
    }
}

void Renderer3D::ApplyBones(const Shader& shader, std::span<const glm::mat4> bones) const {
    shader.BindUniformBlock("BonePalette", 0);
    const bool skinned = !bones.empty();
    shader.SetInt("u_Skinned", skinned ? 1 : 0);
    if (m_BoneUbo == 0) {
        return;
    }
    std::array<glm::mat4, kMaxBones> palette;
    palette.fill(glm::mat4(1.0f));
    const std::size_t count = std::min(bones.size(), palette.size());
    for (std::size_t index = 0; index < count; ++index) {
        palette[index] = bones[index];
    }
    glBindBuffer(GL_UNIFORM_BUFFER, m_BoneUbo);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, static_cast<GLsizeiptr>(sizeof(palette)), palette.data());
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, m_BoneUbo);
}

void Renderer3D::RenderShadows(std::span<const ShadowCaster> casters) {
    m_DirShadow = false;
    m_PointShadowIndex.fill(-1);
    m_SpotShadowIndex.fill(-1);
    if (m_ViewMode == ViewMode::Unlit || m_ViewMode == ViewMode::Normals) {
        return;
    }
    if (!m_Shadows.Ready()) {
        return;
    }
    const Shader* depth = m_Resources.Get(m_DepthShader);
    const Shader* point = m_Resources.Get(m_PointShader);
    if (depth == nullptr || !depth->IsValid() || point == nullptr || !point->IsValid()) {
        return;
    }

    SavedPass saved;
    saved.Save();
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    if (m_Directional.castShadows && m_Directional.intensity > 0.0f) {
        glm::vec3 corners[8];
        m_Camera.FrustumCorners(corners);
        std::array<DirectionalCascade, kCascadeCount> cascades{};
        BuildDirectionalCascades(
            corners,
            m_Camera.NearClip(),
            m_Camera.FarClip(),
            m_Directional.direction,
            kCascadeCount,
            static_cast<float>(ShadowMap::kCascadeSize),
            0.55f,
            cascades.data());
        const float span = m_Camera.FarClip() - m_Camera.NearClip();
        for (int cascade = 0; cascade < kCascadeCount; ++cascade) {
            m_CascadeMatrices[static_cast<std::size_t>(cascade)] = cascades[static_cast<std::size_t>(cascade)].viewProjection;
            const float t = std::abs(span) > 1.0e-4f
                ? (cascades[static_cast<std::size_t>(cascade)].splitFar - m_Camera.NearClip()) / span
                : 1.0f;
            const float clamped = std::clamp(t, 0.0f, 1.0f);
            const glm::vec3 sample = corners[0] * (1.0f - clamped) + corners[4] * clamped;
            const glm::vec4 view = m_Camera.View() * glm::vec4(sample, 1.0f);
            m_CascadeSplits[static_cast<std::size_t>(cascade)] = -view.z;
            m_Shadows.BeginDirectional(cascade);
            DrawDepth(*depth, m_CascadeMatrices[static_cast<std::size_t>(cascade)], casters);
        }
        m_DirShadow = true;
    }

    int spotShadow = 0;
    for (int index = 0; index < m_SpotCount && spotShadow < ShadowMap::kSpotShadows; ++index) {
        const SpotLight& light = m_Spots[static_cast<std::size_t>(index)];
        if (!light.castShadows || light.intensity <= 0.0f) {
            continue;
        }
        const float outer = std::acos(std::clamp(light.outerCos, -1.0f, 1.0f));
        const float fov = std::clamp(outer * 2.0f, glm::radians(1.0f), glm::radians(179.0f));
        const glm::mat4 view = glm::lookAt(light.position, light.position + light.direction, UpFor(light.direction));
        const glm::mat4 viewProjection = glm::perspective(fov, 1.0f, 0.05f, light.range) * view;
        m_SpotMatrices[static_cast<std::size_t>(spotShadow)] = viewProjection;
        m_SpotShadowIndex[static_cast<std::size_t>(index)] = spotShadow;
        m_Shadows.BeginSpot(spotShadow);
        DrawDepth(*depth, viewProjection, casters);
        ++spotShadow;
    }

    int pointShadow = 0;
    for (int index = 0; index < m_PointCount && pointShadow < ShadowMap::kPointShadows; ++index) {
        const PointLight& light = m_Points[static_cast<std::size_t>(index)];
        if (!light.castShadows || light.intensity <= 0.0f) {
            continue;
        }
        const glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.05f, light.range);
        m_PointShadowIndex[static_cast<std::size_t>(index)] = pointShadow;
        point->Bind();
        point->SetVec3("u_LightPosition", light.position);
        point->SetFloat("u_Range", light.range);
        for (int face = 0; face < 6; ++face) {
            const glm::mat4 viewProjection = projection * PointFaceView(face, light.position);
            m_Shadows.BeginPointFace(pointShadow, face);
            const Frustum frustum = Frustum::FromViewProjection(viewProjection);
            point->Bind();
            point->SetMat4("u_LightViewProjection", viewProjection);
            point->SetVec3("u_LightPosition", light.position);
            point->SetFloat("u_Range", light.range);
            for (const ShadowCaster& caster : casters) {
                if (caster.mesh == nullptr || caster.mesh->IndexCount() == 0 || !frustum.Intersects(caster.bounds)) {
                    continue;
                }
                point->SetMat4("u_Model", caster.model);
                caster.mesh->Draw();
                ++m_Stats.shadowDrawCalls;
                m_Stats.shadowTriangles += caster.mesh->IndexCount() / 3u;
            }
        }
        ++pointShadow;
    }

    const std::uint32_t shadowLightCount =
        static_cast<std::uint32_t>((m_DirShadow ? 1 : 0) + spotShadow + pointShadow);
    m_Stats.shadowLights = std::max(m_Stats.shadowLights, shadowLightCount);
    saved.Restore();
}

void Renderer3D::DrawSkybox() {
    if (m_Environment.Active()) {
        m_Stats.skyboxDrawn = true;
    }
    m_Environment.Draw(m_Camera);
}

void Renderer3D::ApplyFrameUniforms(const Shader& shader) const {
    shader.SetFloat("u_Time", m_Time);
    shader.SetMat4("u_ViewProjection", m_Camera.ViewProjection());
    shader.SetMat4("u_View", m_Camera.View());
    shader.SetVec3("u_CameraPosition", m_Camera.Position());
    shader.SetFloat("u_Ibl", m_Environment.Ibl() ? 1.0f : 0.0f);
    shader.SetFloat("u_PrefilterMaxMip", m_Environment.PrefilterMaxMip());
    shader.SetVec3("u_DirLightDirection", m_Directional.direction);
    shader.SetVec3("u_DirLightColor", m_Directional.color);
    shader.SetFloat("u_DirLightIntensity", m_Directional.intensity);
    shader.SetInt("u_DirShadow", m_DirShadow ? 1 : 0);
    shader.SetInt("u_CascadeCount", m_DirShadow ? kCascadeCount : 0);
    shader.SetFloat("u_DirShadowSize", static_cast<float>(ShadowMap::kCascadeSize));
    for (int index = 0; index < kCascadeCount; ++index) {
        const std::string slot = std::to_string(index);
        shader.SetMat4("u_CascadeMatrices[" + slot + "]", m_CascadeMatrices[static_cast<std::size_t>(index)]);
        shader.SetFloat("u_CascadeSplits[" + slot + "]", m_CascadeSplits[static_cast<std::size_t>(index)]);
    }

    shader.SetInt("u_PointLightCount", m_PointCount);
    shader.SetFloat("u_PointShadowSize", static_cast<float>(ShadowMap::kPointSize));
    for (int index = 0; index < kMaxPointLights; ++index) {
        const PointLight& light = m_Points[static_cast<std::size_t>(index)];
        const std::string slot = std::to_string(index);
        shader.SetVec3("u_PointLightPositions[" + slot + "]", light.position);
        shader.SetVec3("u_PointLightColors[" + slot + "]", light.color);
        shader.SetFloat("u_PointLightIntensities[" + slot + "]", light.intensity);
        shader.SetFloat("u_PointLightRanges[" + slot + "]", light.range);
        shader.SetInt("u_PointShadowIndices[" + slot + "]", m_PointShadowIndex[static_cast<std::size_t>(index)]);
    }

    shader.SetInt("u_SpotLightCount", m_SpotCount);
    shader.SetFloat("u_SpotShadowSize", static_cast<float>(ShadowMap::kSpotSize));
    for (int index = 0; index < kMaxSpotLights; ++index) {
        const SpotLight& light = m_Spots[static_cast<std::size_t>(index)];
        const std::string slot = std::to_string(index);
        shader.SetVec3("u_SpotLightPositions[" + slot + "]", light.position);
        shader.SetVec3("u_SpotLightDirections[" + slot + "]", light.direction);
        shader.SetVec3("u_SpotLightColors[" + slot + "]", light.color);
        shader.SetFloat("u_SpotLightIntensities[" + slot + "]", light.intensity);
        shader.SetFloat("u_SpotLightRanges[" + slot + "]", light.range);
        shader.SetFloat("u_SpotLightInnerCos[" + slot + "]", light.innerCos);
        shader.SetFloat("u_SpotLightOuterCos[" + slot + "]", light.outerCos);
        shader.SetInt("u_SpotShadowIndices[" + slot + "]", m_SpotShadowIndex[static_cast<std::size_t>(index)]);
    }
    for (int index = 0; index < ShadowMap::kSpotShadows; ++index) {
        shader.SetMat4("u_SpotShadowMatrices[" + std::to_string(index) + "]", m_SpotMatrices[static_cast<std::size_t>(index)]);
    }

    shader.SetInt("u_ViewMode", static_cast<int>(m_ViewMode));
    shader.SetInt("u_AlbedoMap", 0);
    shader.SetInt("u_NormalMap", 1);
    shader.SetInt("u_MetallicRoughnessMap", 2);
    shader.SetInt("u_AoMap", 3);
    shader.SetInt("u_EmissiveMap", 4);
    shader.SetInt("u_IrradianceMap", 5);
    shader.SetInt("u_PrefilterMap", 6);
    shader.SetInt("u_BrdfLut", 7);
    shader.SetInt("u_DirShadowMap", 8);
    shader.SetInt("u_SpotShadow0", 9);
    shader.SetInt("u_SpotShadow1", 10);
    shader.SetInt("u_PointShadow0", 11);
    shader.SetInt("u_PointShadow1", 12);

    m_Environment.BindIbl(5, 6, 7);
    if (m_Shadows.Ready()) {
        BindRaw(8, GL_TEXTURE_2D_ARRAY, m_Shadows.DirectionalArray());
        BindRaw(9, GL_TEXTURE_2D, m_Shadows.SpotTexture(0));
        BindRaw(10, GL_TEXTURE_2D, m_Shadows.SpotTexture(1));
        BindRaw(11, GL_TEXTURE_CUBE_MAP, m_Shadows.PointCube(0));
        BindRaw(12, GL_TEXTURE_CUBE_MAP, m_Shadows.PointCube(1));
    }
    glActiveTexture(GL_TEXTURE0);
}

void Renderer3D::ApplyMaterial(
    const Shader& shader,
    const MaterialComponent& material,
    const Texture* albedo,
    const Texture* normal,
    const Texture* metallicRoughness,
    const Texture* ao,
    const Texture* emissive) const {
    (albedo != nullptr ? albedo : &m_White)->Bind(0);
    (normal != nullptr ? normal : &m_FlatNormal)->Bind(1);
    (metallicRoughness != nullptr ? metallicRoughness : &m_White)->Bind(2);
    (ao != nullptr ? ao : &m_White)->Bind(3);
    (emissive != nullptr ? emissive : &m_White)->Bind(4);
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
    const Texture* normal,
    const Texture* metallicRoughness,
    const Texture* ao,
    const Texture* emissive,
    const Shader* shader,
    bool transparent,
    std::span<const glm::mat4> bones) {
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

    glm::mat3 normalMatrix(1.0f);
    const glm::mat3 linear(model);
    if (std::abs(glm::determinant(linear)) > 1.0e-8f) {
        normalMatrix = glm::transpose(glm::inverse(linear));
    }

    glDepthMask(transparent ? GL_FALSE : GL_TRUE);
    ApplyBlendMode(material.blend);
    program->Bind();
    ApplyFrameUniforms(*program);
    ApplyMaterial(*program, material, albedo, normal, metallicRoughness, ao, emissive);
    ApplyUserUniforms(*program, material.uniforms, m_Resources, m_White, 13);
    program->SetMat4("u_Model", model);
    program->SetMat3("u_NormalMatrix", normalMatrix);
    ApplyBones(*program, bones);
    mesh.Draw();

    ++m_Stats.drawCalls;
    if (transparent) {
        ++m_Stats.transparentDraws;
    } else {
        ++m_Stats.opaqueDraws;
    }
    if (!bones.empty()) {
        ++m_Stats.skinnedDraws;
    }
    m_Stats.triangles += mesh.IndexCount() / 3u;
    m_Stats.vertices += mesh.VertexCount();
}

void Renderer3D::DrawOutline(
    const Mesh& mesh,
    const glm::mat4& model,
    std::span<const glm::mat4> bones,
    const glm::vec4& color,
    float thicknessPx,
    int viewportWidth,
    int viewportHeight) {
    if (mesh.IndexCount() == 0 || viewportWidth <= 0 || viewportHeight <= 0 || thicknessPx <= 0.0f) {
        return;
    }
    const Shader* shader = m_Resources.Get(m_OutlineShader);
    if (shader == nullptr || !shader->IsValid()) {
        return;
    }

    SavedPass saved;
    saved.Save();

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);

    shader->Bind();
    shader->SetMat4("u_Model", model);
    shader->SetMat4("u_ViewProjection", m_Camera.ViewProjection());
    shader->SetVec4("u_Color", color);
    ApplyBones(*shader, bones);

    // Pass 1: mark the exact mesh silhouette in the stencil buffer.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    shader->SetVec2("u_ScreenOffset", glm::vec2(0.0f));
    mesh.Draw();

    // Pass 2: expand the silhouette radially in screen space where stencil != 1,
    // marking each drawn outline pixel so overlapping taps never double-blend.
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    ApplyBlendMode(BlendMode::Alpha);
    glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

    const float ndcX = (2.0f * thicknessPx) / static_cast<float>(viewportWidth);
    const float ndcY = (2.0f * thicknessPx) / static_cast<float>(viewportHeight);
    constexpr float kDiag = 0.70710678f;
    const std::array<glm::vec2, 8> offsets = {
        glm::vec2(ndcX, 0.0f),
        glm::vec2(-ndcX, 0.0f),
        glm::vec2(0.0f, ndcY),
        glm::vec2(0.0f, -ndcY),
        glm::vec2(ndcX * kDiag, ndcY * kDiag),
        glm::vec2(-ndcX * kDiag, ndcY * kDiag),
        glm::vec2(ndcX * kDiag, -ndcY * kDiag),
        glm::vec2(-ndcX * kDiag, -ndcY * kDiag),
    };
    for (const glm::vec2& offset : offsets) {
        shader->SetVec2("u_ScreenOffset", offset);
        mesh.Draw();
    }

    glStencilMask(0xFF);
    glDisable(GL_STENCIL_TEST);
    saved.Restore();
}

void Renderer3D::End() {
    m_Stats.pointLights = std::max(m_Stats.pointLights, static_cast<std::uint32_t>(m_PointCount));
    m_Stats.spotLights = std::max(m_Stats.spotLights, static_cast<std::uint32_t>(m_SpotCount));
    glDepthMask(GL_TRUE);
    glCullFace(GL_BACK);
    ApplyBlendMode(BlendMode::Alpha);
}

}  // namespace hyko

#include "hyko/Environment.h"

#include "hyko/AssetPack.h"
#include "hyko/AssetPath.h"
#include "hyko/Camera.h"
#include "hyko/Log.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"

#include <glad/gl.h>

#include <glm/common.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "stb_image.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

namespace hyko {
namespace {

struct SavedState {
    std::int32_t framebuffer = 0;
    std::int32_t viewport[4]{};
    std::int32_t polygonMode[2]{GL_FILL, GL_FILL};
    std::uint8_t depth = GL_FALSE;
    std::uint8_t cull = GL_FALSE;
    std::uint8_t blend = GL_FALSE;
    std::uint8_t depthMask = GL_TRUE;

    void Save() {
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_POLYGON_MODE, polygonMode);
        depth = glIsEnabled(GL_DEPTH_TEST);
        cull = glIsEnabled(GL_CULL_FACE);
        blend = glIsEnabled(GL_BLEND);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    }

    void Restore() const {
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<std::uint32_t>(framebuffer));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glPolygonMode(GL_FRONT_AND_BACK, static_cast<std::uint32_t>(polygonMode[0]));
        depth ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST);
        cull ? glEnable(GL_CULL_FACE) : glDisable(GL_CULL_FACE);
        blend ? glEnable(GL_BLEND) : glDisable(GL_BLEND);
        glDepthMask(depthMask);
    }
};

std::uint32_t MakeCubemap(int size, int mips) {
    std::uint32_t id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_CUBE_MAP, id);
    for (int mip = 0; mip < mips; ++mip) {
        const int mipSize = std::max(1, size >> mip);
        std::vector<float> zeros(static_cast<std::size_t>(mipSize) * static_cast<std::size_t>(mipSize) * 4, 0.0f);
        for (int face = 0; face < 6; ++face) {
            glTexImage2D(
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                mip,
                GL_RGBA16F,
                mipSize,
                mipSize,
                0,
                GL_RGBA,
                GL_FLOAT,
                zeros.data());
        }
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(
        GL_TEXTURE_CUBE_MAP,
        GL_TEXTURE_MIN_FILTER,
        mips > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    if (mips > 1) {
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, mips - 1);
    }
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    return id;
}

void FillCube(std::vector<glm::vec3>& vertices, const glm::vec3& normal, const glm::vec3& tangent, const glm::vec3& bitangent) {
    const glm::vec3 corners[4] = {
        normal - tangent - bitangent,
        normal + tangent - bitangent,
        normal + tangent + bitangent,
        normal - tangent + bitangent,
    };
    const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int index : order) {
        vertices.push_back(corners[index]);
    }
}

glm::mat4 FaceView(int face) {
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
    return glm::lookAt(glm::vec3(0.0f), directions[face], ups[face]);
}

glm::vec3 Quantize(const glm::vec3& value) {
    return glm::round(value * 200.0f) / 200.0f;
}

}  // namespace

Environment::Environment(ResourceManager& resources)
    : m_Resources(resources) {
    m_Sky = resources.LoadShader(AssetPath("shaders/skybox.vert"), AssetPath("shaders/skybox.frag"));
    m_Capture = resources.LoadShader(AssetPath("shaders/capture.vert"), AssetPath("shaders/capture_procedural.frag"));
    m_Procedural = m_Capture;
    m_Equirect = resources.LoadShader(AssetPath("shaders/capture.vert"), AssetPath("shaders/capture_equirect.frag"));
    m_Irradiance = resources.LoadShader(AssetPath("shaders/capture.vert"), AssetPath("shaders/irradiance.frag"));
    m_Prefilter = resources.LoadShader(AssetPath("shaders/capture.vert"), AssetPath("shaders/prefilter.frag"));
    m_Brdf = resources.LoadShader(AssetPath("shaders/brdf.vert"), AssetPath("shaders/brdf.frag"));

    std::vector<glm::vec3> vertices;
    vertices.reserve(36);
    FillCube(vertices, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
    FillCube(vertices, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f});
    FillCube(vertices, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
    FillCube(vertices, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    FillCube(vertices, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    FillCube(vertices, {0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

    glGenVertexArrays(1, &m_Cube);
    glGenBuffers(1, &m_CubeBuffer);
    glBindVertexArray(m_Cube);
    glBindBuffer(GL_ARRAY_BUFFER, m_CubeBuffer);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(glm::vec3)), vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(glm::vec3), nullptr);
    glBindVertexArray(0);

    const float triangle[9] = {-1.0f, -1.0f, 0.0f, 3.0f, -1.0f, 0.0f, -1.0f, 3.0f, 0.0f};
    glGenVertexArrays(1, &m_Triangle);
    glGenBuffers(1, &m_TriangleBuffer);
    glBindVertexArray(m_Triangle);
    glBindBuffer(GL_ARRAY_BUFFER, m_TriangleBuffer);
    glBufferData(GL_ARRAY_BUFFER, sizeof(triangle), triangle, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glGenFramebuffers(1, &m_Fbo);
    m_Dummy = MakeCubemap(1, 1);
    m_Environment = MakeCubemap(1, 1);
    const unsigned char black[4] = {0, 0, 0, 255};
    glGenTextures(1, &m_FallbackLut);
    glBindTexture(GL_TEXTURE_2D, m_FallbackLut);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, black);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

Environment::~Environment() {
    const std::uint32_t textures[] = {
        m_Environment, m_IrradianceMap, m_PrefilterMap, m_BrdfLut, m_FallbackLut, m_Dummy, m_Hdri};
    for (const std::uint32_t texture : textures) {
        if (texture != 0) {
            glDeleteTextures(1, &texture);
        }
    }
    if (m_Fbo != 0) {
        glDeleteFramebuffers(1, &m_Fbo);
    }
    if (m_CubeBuffer != 0) {
        glDeleteBuffers(1, &m_CubeBuffer);
    }
    if (m_TriangleBuffer != 0) {
        glDeleteBuffers(1, &m_TriangleBuffer);
    }
    if (m_Cube != 0) {
        glDeleteVertexArrays(1, &m_Cube);
    }
    if (m_Triangle != 0) {
        glDeleteVertexArrays(1, &m_Triangle);
    }
}

bool Environment::ShadersReady() const {
    const Shader* procedural = m_Resources.Get(m_Procedural);
    const Shader* equirect = m_Resources.Get(m_Equirect);
    const Shader* irradiance = m_Resources.Get(m_Irradiance);
    const Shader* prefilter = m_Resources.Get(m_Prefilter);
    const Shader* sky = m_Resources.Get(m_Sky);
    return procedural != nullptr && procedural->IsValid() && equirect != nullptr && equirect->IsValid() &&
        irradiance != nullptr && irradiance->IsValid() && prefilter != nullptr && prefilter->IsValid() &&
        sky != nullptr && sky->IsValid();
}

void Environment::RenderToCubemap(std::uint32_t cubemap, int size, int mip, const Shader& shader) const {
    glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);
    const glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);
    const int mipSize = std::max(1, size >> mip);
    shader.Bind();
    glViewport(0, 0, mipSize, mipSize);
    for (int face = 0; face < 6; ++face) {
        shader.SetMat4("u_ViewProjection", projection * FaceView(face));
        glFramebufferTexture2D(
            GL_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            cubemap,
            mip);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindVertexArray(m_Cube);
        glDrawArrays(GL_TRIANGLES, 0, 36);
    }
    glBindVertexArray(0);
}

void Environment::EnsureBrdf() {
    if (m_BrdfReady) {
        return;
    }
    const Shader* shader = m_Resources.Get(m_Brdf);
    if (shader == nullptr || !shader->IsValid() || m_Triangle == 0) {
        return;
    }
    constexpr int kSize = 256;
    glGenTextures(1, &m_BrdfLut);
    glBindTexture(GL_TEXTURE_2D, m_BrdfLut);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, kSize, kSize, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_BrdfLut, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        Error("BRDF lookup framebuffer is incomplete");
        glDeleteTextures(1, &m_BrdfLut);
        m_BrdfLut = 0;
        return;
    }
    glViewport(0, 0, kSize, kSize);
    shader->Bind();
    glClear(GL_COLOR_BUFFER_BIT);
    glBindVertexArray(m_Triangle);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    m_BrdfReady = true;
}

void Environment::Bake(const Key& key, bool hdri) {
    if (m_Environment != 0) {
        glDeleteTextures(1, &m_Environment);
        m_Environment = 0;
    }
    const int size = hdri ? 256 : 128;
    m_EnvSize = size;
    m_Environment = MakeCubemap(size, 1);

    SavedState saved;
    saved.Save();
    glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

    if (hdri && m_Hdri != 0) {
        const Shader* shader = m_Resources.Get(m_Equirect);
        if (shader != nullptr && shader->IsValid()) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, m_Hdri);
            shader->Bind();
            shader->SetInt("u_Equirect", 0);
            shader->SetFloat("u_Exposure", key.exposure);
            RenderToCubemap(m_Environment, size, 0, *shader);
        }
    } else {
        const Shader* shader = m_Resources.Get(m_Procedural);
        if (shader != nullptr && shader->IsValid()) {
            shader->Bind();
            shader->SetVec3("u_Zenith", key.zenith);
            shader->SetVec3("u_Horizon", key.horizon);
            shader->SetVec3("u_Ground", key.ground);
            shader->SetVec3("u_SunDirection", key.sun);
            shader->SetFloat("u_SunSize", key.sunSize);
            shader->SetFloat("u_Exposure", key.exposure);
            RenderToCubemap(m_Environment, size, 0, *shader);
        }
    }

    if (key.ibl) {
        EnsureBrdf();
        if (m_IrradianceMap != 0) {
            glDeleteTextures(1, &m_IrradianceMap);
        }
        constexpr int kIrradiance = 32;
        m_IrradianceMap = MakeCubemap(kIrradiance, 1);
        const Shader* irradiance = m_Resources.Get(m_Irradiance);
        if (irradiance != nullptr && irradiance->IsValid()) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_CUBE_MAP, m_Environment);
            irradiance->Bind();
            irradiance->SetInt("u_Environment", 0);
            RenderToCubemap(m_IrradianceMap, kIrradiance, 0, *irradiance);
        }

        if (m_PrefilterMap != 0) {
            glDeleteTextures(1, &m_PrefilterMap);
        }
        constexpr int kPrefilter = 128;
        constexpr int kMips = 5;
        m_PrefilterMap = MakeCubemap(kPrefilter, kMips);
        m_PrefilterMaxMip = static_cast<float>(kMips - 1);
        const Shader* prefilter = m_Resources.Get(m_Prefilter);
        if (prefilter != nullptr && prefilter->IsValid()) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_CUBE_MAP, m_Environment);
            prefilter->Bind();
            prefilter->SetInt("u_Environment", 0);
            for (int mip = 0; mip < kMips; ++mip) {
                const float roughness = static_cast<float>(mip) / static_cast<float>(kMips - 1);
                prefilter->SetFloat("u_Roughness", roughness);
                RenderToCubemap(m_PrefilterMap, kPrefilter, mip, *prefilter);
            }
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    saved.Restore();
}

void Environment::Sync(const SkyboxComponent* sky, const glm::vec3& sunDirection) {
    if (sky == nullptr || !ShadersReady()) {
        m_Active = false;
        m_Ibl = false;
        return;
    }

    Key key;
    key.mode = sky->mode == SkyboxMode::Hdri ? 1 : 0;
    key.zenith = sky->zenith;
    key.horizon = sky->horizon;
    key.ground = sky->ground;
    key.sun = Quantize(sunDirection);
    key.sunSize = std::max(sky->sunSize, 0.0f);
    key.exposure = std::max(sky->exposure, 0.0f);
    key.ibl = sky->ibl;
    bool hdri = false;
    if (sky->mode == SkyboxMode::Hdri) {
        const std::filesystem::path file = sky->resolvedHdri.empty() ? std::filesystem::path(sky->hdriPath) : sky->resolvedHdri;
        key.path = file.generic_string();
        std::error_code error;
        key.stamp = std::filesystem::last_write_time(file, error);
        if (error || key.stamp == std::filesystem::file_time_type{}) {
            key.mode = 0;
        } else {
            hdri = true;
        }
    }

    if (m_Active && key == m_Key) {
        m_Ibl = key.ibl && m_IrradianceMap != 0 && m_PrefilterMap != 0 && m_BrdfReady;
        return;
    }

    if (hdri) {
        const std::filesystem::path file(key.path);
        stbi_set_flip_vertically_on_load(1);
        int width = 0;
        int height = 0;
        int channels = 0;
        std::vector<std::uint8_t> hdriBytes;
        float* pixels = nullptr;
        if (ReadFileBytes(file, hdriBytes) && !hdriBytes.empty() && hdriBytes.size() <= static_cast<std::size_t>(INT_MAX)) {
            pixels = stbi_loadf_from_memory(
                hdriBytes.data(),
                static_cast<int>(hdriBytes.size()),
                &width,
                &height,
                &channels,
                3);
        }
        if (pixels == nullptr || width <= 0 || height <= 0) {
            Error("Failed to load skybox {}", file.generic_string());
            if (pixels != nullptr) {
                stbi_image_free(pixels);
            }
            hdri = false;
            key.mode = 0;
        } else {
            if (m_Hdri != 0) {
                glDeleteTextures(1, &m_Hdri);
            }
            glGenTextures(1, &m_Hdri);
            glBindTexture(GL_TEXTURE_2D, m_Hdri);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, width, height, 0, GL_RGB, GL_FLOAT, pixels);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
            stbi_image_free(pixels);
        }
    }

    Bake(key, hdri);
    m_Key = key;
    m_Active = m_Environment != 0;
    m_Ibl = key.ibl && m_IrradianceMap != 0 && m_PrefilterMap != 0 && m_BrdfLut != 0;
}

void Environment::Draw(const Camera& camera) const {
    if (!m_Active) {
        return;
    }
    const Shader* shader = m_Resources.Get(m_Sky);
    if (shader == nullptr || !shader->IsValid() || m_Cube == 0) {
        return;
    }
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    const bool depth = glIsEnabled(GL_DEPTH_TEST);
    const bool cull = glIsEnabled(GL_CULL_FACE);
    std::uint8_t depthMask = GL_TRUE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    std::int32_t polygonMode[2] = {GL_FILL, GL_FILL};
    glGetIntegerv(GL_POLYGON_MODE, polygonMode);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    shader->Bind();
    shader->SetMat4("u_View", camera.View());
    shader->SetMat4("u_Projection", camera.ProjectionMatrix());
    shader->SetInt("u_Sky", 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, m_Environment);
    glBindVertexArray(m_Cube);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

    glDepthMask(depthMask);
    depth ? glEnable(GL_DEPTH_TEST) : glDisable(GL_DEPTH_TEST);
    cull ? glEnable(GL_CULL_FACE) : glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, static_cast<std::uint32_t>(polygonMode[0]));
}

void Environment::BindIbl(int irradianceSlot, int prefilterSlot, int brdfSlot) const {
    const std::uint32_t irradiance = m_Ibl ? m_IrradianceMap : m_Dummy;
    const std::uint32_t prefilter = m_Ibl ? m_PrefilterMap : m_Dummy;
    glActiveTexture(GL_TEXTURE0 + irradianceSlot);
    glBindTexture(GL_TEXTURE_CUBE_MAP, irradiance != 0 ? irradiance : m_Dummy);
    glActiveTexture(GL_TEXTURE0 + prefilterSlot);
    glBindTexture(GL_TEXTURE_CUBE_MAP, prefilter != 0 ? prefilter : m_Dummy);
    glActiveTexture(GL_TEXTURE0 + brdfSlot);
    glBindTexture(GL_TEXTURE_2D, m_BrdfLut != 0 ? m_BrdfLut : m_FallbackLut);
    glActiveTexture(GL_TEXTURE0);
}

}  // namespace hyko

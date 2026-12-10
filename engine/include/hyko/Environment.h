#pragma once

#include "hyko/Components.h"
#include "hyko/Handle.h"

#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <string>

namespace hyko {

class Camera;
class ResourceManager;
class Shader;

// Bakes a skybox into an environment cubemap and, when requested, irradiance,
// prefiltered specular, and a shared BRDF lookup. Draws the sky as a cube.
class Environment {
public:
    explicit Environment(ResourceManager& resources);
    ~Environment();

    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;

    // Null clears the sky. Rebakes only when the description changes.
    void Sync(const SkyboxComponent* sky, const glm::vec3& sunDirection);
    bool Active() const { return m_Active; }
    bool Ibl() const { return m_Active && m_Ibl; }
    float PrefilterMaxMip() const { return m_PrefilterMaxMip; }

    void Draw(const Camera& camera) const;
    void BindIbl(int irradianceSlot, int prefilterSlot, int brdfSlot) const;

private:
    struct Key {
        int mode = 0;
        glm::vec3 zenith{0.0f};
        glm::vec3 horizon{0.0f};
        glm::vec3 ground{0.0f};
        glm::vec3 sun{0.0f};
        float sunSize = 0.0f;
        float exposure = 1.0f;
        bool ibl = false;
        std::string path;
        std::filesystem::file_time_type stamp{};
        bool operator==(const Key&) const = default;
    };

    bool ShadersReady() const;
    void Bake(const Key& key, bool hdri);
    void RenderToCubemap(std::uint32_t cubemap, int size, int mip, const Shader& shader) const;
    void EnsureBrdf();

    ResourceManager& m_Resources;
    ShaderHandle m_Sky;
    ShaderHandle m_Capture;
    ShaderHandle m_Procedural;
    ShaderHandle m_Equirect;
    ShaderHandle m_Irradiance;
    ShaderHandle m_Prefilter;
    ShaderHandle m_Brdf;
    std::uint32_t m_Cube = 0;
    std::uint32_t m_CubeBuffer = 0;
    std::uint32_t m_Triangle = 0;
    std::uint32_t m_TriangleBuffer = 0;
    std::uint32_t m_Fbo = 0;
    std::uint32_t m_Environment = 0;
    std::uint32_t m_IrradianceMap = 0;
    std::uint32_t m_PrefilterMap = 0;
    std::uint32_t m_BrdfLut = 0;
    std::uint32_t m_FallbackLut = 0;
    std::uint32_t m_Dummy = 0;
    std::uint32_t m_Hdri = 0;
    int m_EnvSize = 0;
    float m_PrefilterMaxMip = 0.0f;
    bool m_Active = false;
    bool m_Ibl = false;
    bool m_BrdfReady = false;
    Key m_Key{};
};

}  // namespace hyko

#pragma once

#include "hyko/Camera.h"
#include "hyko/Framebuffer.h"
#include "hyko/Handle.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hyko {

class Renderer2D;
class ResourceManager;
class Scene;

// 2D lightmap renderer supporting ambient color, point/spot lights,
// stencil-based 2D shadow casters, and optional normal-mapped sprites.
class Lighting2D {
public:
    explicit Lighting2D(ResourceManager& resources);
    ~Lighting2D();

    Lighting2D(const Lighting2D&) = delete;
    Lighting2D& operator=(const Lighting2D&) = delete;

    // Renders the 2D lightmap for `scene` and composites it multiplicatively
    // onto the currently bound framebuffer within the given viewport rect.
    void RenderAndComposite(
        const Scene& scene,
        const Camera& camera,
        Renderer2D& renderer2D,
        const ResourceManager& resources,
        int viewportX,
        int viewportY,
        int viewportWidth,
        int viewportHeight);

private:
    void EnsureFramebuffers(int width, int height, bool needNormals);

    ResourceManager& m_Resources;
    ShaderHandle m_LightShader;
    ShaderHandle m_ShadowShader;
    ShaderHandle m_CompositeShader;

    std::unique_ptr<Framebuffer> m_LightmapFbo;
    std::unique_ptr<Framebuffer> m_NormalFbo;

    std::uint32_t m_QuadVao = 0;
    std::uint32_t m_QuadVbo = 0;
    std::uint32_t m_ShadowVao = 0;
    std::uint32_t m_ShadowVbo = 0;
    std::uint32_t m_FullscreenVao = 0;
    std::uint32_t m_FullscreenVbo = 0;
};

}  // namespace hyko

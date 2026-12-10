#pragma once

#include "hyko/Components.h"
#include "hyko/Framebuffer.h"
#include "hyko/Handle.h"

#include <cstdint>
#include <memory>

namespace hyko {

class ResourceManager;

// HDR scene target plus a ping-pong chain for bloom, grading, FXAA, and present.
class PostProcessStack {
public:
    explicit PostProcessStack(ResourceManager& resources);
    ~PostProcessStack();

    PostProcessStack(const PostProcessStack&) = delete;
    PostProcessStack& operator=(const PostProcessStack&) = delete;

    void Resize(int viewportWidth, int viewportHeight, const PostProcessSettings& settings);
    Framebuffer& SceneTarget();
    int SceneWidth() const { return m_SceneWidth; }
    int SceneHeight() const { return m_SceneHeight; }
    // Content rect inside the destination, origin at the bottom-left, in pixels.
    void PresentRect(int& x, int& y, int& width, int& height) const;
    // Top-left destination pixel to top-left scene pixel. False in the letterbox.
    bool MapToScene(float framebufferX, float framebufferYTop, int framebufferHeight, float& sceneX, float& sceneYTop) const;

    // Reads the scene target and draws the LDR image into the framebuffer that is currently bound.
    void Apply(const PostProcessSettings& settings);
    // Covers the currently bound framebuffer. A clear transition draws nothing.
    void DrawTransition(const ScreenTransitionPlayback& playback);

private:
    void Ensure(
        std::unique_ptr<Framebuffer>& target,
        int width,
        int height,
        FramebufferFormat format,
        bool depth,
        bool nearest);
    void DrawQuad() const;
    void BindTexture(int slot, std::uint32_t texture) const;

    ResourceManager& m_Resources;
    ShaderHandle m_BloomShader;
    ShaderHandle m_CompositeShader;
    ShaderHandle m_FxaaShader;
    ShaderHandle m_PresentShader;
    ShaderHandle m_TransitionShader;

    std::unique_ptr<Framebuffer> m_Scene;
    std::unique_ptr<Framebuffer> m_Bloom[2];
    std::unique_ptr<Framebuffer> m_Ldr[2];

    std::uint32_t m_Vao = 0;
    std::uint32_t m_Vbo = 0;
    int m_ViewWidth = 0;
    int m_ViewHeight = 0;
    int m_SceneWidth = 0;
    int m_SceneHeight = 0;
    int m_PresentX = 0;
    int m_PresentY = 0;
    int m_PresentW = 0;
    int m_PresentH = 0;
    int m_PixelScale = 1;
};

}  // namespace hyko

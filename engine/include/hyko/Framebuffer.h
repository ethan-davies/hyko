#pragma once

#include <cstdint>

namespace hyko {

enum class FramebufferFormat {
    RGBA8,
    RGBA16F,
};

class Framebuffer {
public:
    Framebuffer(int width, int height);
    // `nearest` selects point sampling. Color-only targets omit the depth buffer.
    Framebuffer(int width, int height, FramebufferFormat format, bool depth = true, bool nearest = false);
    ~Framebuffer();

    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    void Resize(int width, int height);
    void Bind() const;
    void Unbind() const;
    void BlitToScreen(int dstWidth, int dstHeight) const;

    std::uint32_t Id() const { return m_Fbo; }
    std::uint32_t ColorTexture() const { return m_Color; }
    int Width() const { return m_Width; }
    int Height() const { return m_Height; }

private:
    void Attach(int width, int height);
    void DestroyAttachments();

    std::uint32_t m_Fbo = 0;
    std::uint32_t m_Color = 0;
    std::uint32_t m_Depth = 0;
    int m_Width = 0;
    int m_Height = 0;
    FramebufferFormat m_Format = FramebufferFormat::RGBA8;
    bool m_DepthEnabled = true;
    bool m_Nearest = false;
};

}  // namespace hyko

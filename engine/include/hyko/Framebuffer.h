#pragma once

#include <cstdint>

namespace hyko {

class Framebuffer {
public:
    Framebuffer(int width, int height);
    ~Framebuffer();

    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;

    void Resize(int width, int height);
    void Bind() const;
    void Unbind() const;
    void BlitToScreen(int dstWidth, int dstHeight) const;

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
};

}  // namespace hyko

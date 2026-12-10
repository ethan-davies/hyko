#include "hyko/Framebuffer.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <stdexcept>

namespace hyko {

Framebuffer::Framebuffer(int width, int height)
    : Framebuffer(width, height, FramebufferFormat::RGBA8, true, false) {}

Framebuffer::Framebuffer(int width, int height, FramebufferFormat format, bool depth, bool nearest)
    : m_Format(format)
    , m_DepthEnabled(depth)
    , m_Nearest(nearest) {
    glGenFramebuffers(1, &m_Fbo);
    try {
        if (width > 0 && height > 0) {
            Attach(width, height);
        }
    } catch (...) {
        DestroyAttachments();
        glDeleteFramebuffers(1, &m_Fbo);
        m_Fbo = 0;
        throw;
    }
}

Framebuffer::~Framebuffer() {
    DestroyAttachments();
    if (m_Fbo != 0) {
        glDeleteFramebuffers(1, &m_Fbo);
        m_Fbo = 0;
    }
}

void Framebuffer::Resize(int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    if (width == m_Width && height == m_Height) {
        return;
    }
    DestroyAttachments();
    Attach(width, height);
}

void Framebuffer::Bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);
    glViewport(0, 0, m_Width, m_Height);
}

void Framebuffer::Unbind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Framebuffer::BlitToScreen(int dstWidth, int dstHeight) const {
    if (m_Width <= 0 || m_Height <= 0 || dstWidth <= 0 || dstHeight <= 0) {
        return;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, m_Fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(
        0,
        0,
        m_Width,
        m_Height,
        0,
        0,
        dstWidth,
        dstHeight,
        GL_COLOR_BUFFER_BIT,
        GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Framebuffer::Attach(int width, int height) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_Fbo);

    const bool hdr = m_Format == FramebufferFormat::RGBA16F;
    const GLint filter = m_Nearest ? GL_NEAREST : GL_LINEAR;
    glGenTextures(1, &m_Color);
    glBindTexture(GL_TEXTURE_2D, m_Color);
    glTexImage2D(
        GL_TEXTURE_2D,
        0,
        hdr ? GL_RGBA16F : GL_RGBA8,
        width,
        height,
        0,
        GL_RGBA,
        hdr ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE,
        nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_Color, 0);

    if (m_DepthEnabled) {
        glGenRenderbuffers(1, &m_Depth);
        glBindRenderbuffer(GL_RENDERBUFFER, m_Depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_Depth);
    }

    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        Error("Framebuffer is incomplete ({:#x}) at {}x{}", static_cast<unsigned>(status), width, height);
        DestroyAttachments();
        throw std::runtime_error("Incomplete framebuffer");
    }

    m_Width = width;
    m_Height = height;
}

void Framebuffer::DestroyAttachments() {
    if (m_Color != 0) {
        glDeleteTextures(1, &m_Color);
        m_Color = 0;
    }
    if (m_Depth != 0) {
        glDeleteRenderbuffers(1, &m_Depth);
        m_Depth = 0;
    }
    m_Width = 0;
    m_Height = 0;
}

}  // namespace hyko

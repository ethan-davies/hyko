#include "hyko/ShadowMap.h"

#include "hyko/Log.h"

#include <glad/gl.h>

namespace hyko {
namespace {

void DepthParameters(std::uint32_t target) {
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    glTexParameterfv(target, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(target, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(target, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
}

bool Complete(const char* name) {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        return true;
    }
    Error("Shadow framebuffer is incomplete ({})", name);
    return false;
}

}  // namespace

ShadowMap::ShadowMap() = default;

ShadowMap::~ShadowMap() {
    if (m_DirArray != 0) {
        glDeleteTextures(1, &m_DirArray);
    }
    if (m_DirFbo != 0) {
        glDeleteFramebuffers(1, &m_DirFbo);
    }
    for (const std::uint32_t texture : m_SpotTex) {
        if (texture != 0) {
            glDeleteTextures(1, &texture);
        }
    }
    if (m_SpotFbo != 0) {
        glDeleteFramebuffers(1, &m_SpotFbo);
    }
    for (const std::uint32_t texture : m_PointCube) {
        if (texture != 0) {
            glDeleteTextures(1, &texture);
        }
    }
    if (m_PointDepth != 0) {
        glDeleteRenderbuffers(1, &m_PointDepth);
    }
    if (m_PointFbo != 0) {
        glDeleteFramebuffers(1, &m_PointFbo);
    }
}

void ShadowMap::Ensure() {
    if (m_Ready) {
        return;
    }

    glGenTextures(1, &m_DirArray);
    glBindTexture(GL_TEXTURE_2D_ARRAY, m_DirArray);
    glTexImage3D(
        GL_TEXTURE_2D_ARRAY,
        0,
        GL_DEPTH_COMPONENT24,
        kCascadeSize,
        kCascadeSize,
        kCascades,
        0,
        GL_DEPTH_COMPONENT,
        GL_FLOAT,
        nullptr);
    DepthParameters(GL_TEXTURE_2D_ARRAY);
    glGenFramebuffers(1, &m_DirFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_DirFbo);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, m_DirArray, 0, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool directional = Complete("directional");

    glGenFramebuffers(1, &m_SpotFbo);
    for (int index = 0; index < kSpotShadows; ++index) {
        glGenTextures(1, &m_SpotTex[index]);
        glBindTexture(GL_TEXTURE_2D, m_SpotTex[index]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kSpotSize, kSpotSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        DepthParameters(GL_TEXTURE_2D);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_SpotFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_SpotTex[0], 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool spot = Complete("spot");

    glGenFramebuffers(1, &m_PointFbo);
    glGenRenderbuffers(1, &m_PointDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, m_PointDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, kPointSize, kPointSize);
    for (int light = 0; light < kPointShadows; ++light) {
        glGenTextures(1, &m_PointCube[light]);
        glBindTexture(GL_TEXTURE_CUBE_MAP, m_PointCube[light]);
        for (int face = 0; face < 6; ++face) {
            glTexImage2D(
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                0,
                GL_R32F,
                kPointSize,
                kPointSize,
                0,
                GL_RED,
                GL_FLOAT,
                nullptr);
        }
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_PointFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X, m_PointCube[0], 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_PointDepth);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_NONE);
    const bool point = Complete("point");

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    m_Ready = directional && spot && point;
}

void ShadowMap::BeginDirectional(int cascade) {
    glBindFramebuffer(GL_FRAMEBUFFER, m_DirFbo);
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, m_DirArray, 0, cascade);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glViewport(0, 0, kCascadeSize, kCascadeSize);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void ShadowMap::BeginSpot(int index) {
    if (index < 0 || index >= kSpotShadows) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_SpotFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_SpotTex[index], 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    glViewport(0, 0, kSpotSize, kSpotSize);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void ShadowMap::BeginPointFace(int light, int face) {
    if (light < 0 || light >= kPointShadows || face < 0 || face >= 6) {
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_PointFbo);
    glFramebufferTexture2D(
        GL_FRAMEBUFFER,
        GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
        m_PointCube[light],
        0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, m_PointDepth);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glViewport(0, 0, kPointSize, kPointSize);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

std::uint32_t ShadowMap::SpotTexture(int index) const {
    if (index < 0 || index >= kSpotShadows) {
        return 0;
    }
    return m_SpotTex[index];
}

std::uint32_t ShadowMap::PointCube(int light) const {
    if (light < 0 || light >= kPointShadows) {
        return 0;
    }
    return m_PointCube[light];
}

}  // namespace hyko

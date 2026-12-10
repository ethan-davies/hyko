#include "hyko/PostProcessStack.h"

#include "hyko/AssetPath.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Texture.h"

#include <glad/gl.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>

namespace hyko {

namespace {

bool LutStrip(const Texture* texture, int& size) {
    if (texture == nullptr || texture->Height() <= 0) {
        return false;
    }
    const int height = texture->Height();
    if (texture->Width() != height * height) {
        return false;
    }
    size = height;
    return true;
}

}  // namespace

PostProcessStack::PostProcessStack(ResourceManager& resources)
    : m_Resources(resources)
    , m_BloomShader(resources.LoadShader(AssetPath("shaders/lightmap_composite.vert"), AssetPath("shaders/post_bloom.frag")))
    , m_CompositeShader(
          resources.LoadShader(AssetPath("shaders/lightmap_composite.vert"), AssetPath("shaders/post_composite.frag")))
    , m_FxaaShader(resources.LoadShader(AssetPath("shaders/lightmap_composite.vert"), AssetPath("shaders/post_fxaa.frag")))
    , m_PresentShader(
          resources.LoadShader(AssetPath("shaders/lightmap_composite.vert"), AssetPath("shaders/post_present.frag")))
    , m_TransitionShader(
          resources.LoadShader(AssetPath("shaders/lightmap_composite.vert"), AssetPath("shaders/post_transition.frag"))) {
    const float verts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
    };
    glGenVertexArrays(1, &m_Vao);
    glGenBuffers(1, &m_Vbo);
    glBindVertexArray(m_Vao);
    glBindBuffer(GL_ARRAY_BUFFER, m_Vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<const void*>(sizeof(float) * 2));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

PostProcessStack::~PostProcessStack() {
    if (m_Vbo != 0) {
        glDeleteBuffers(1, &m_Vbo);
        m_Vbo = 0;
    }
    if (m_Vao != 0) {
        glDeleteVertexArrays(1, &m_Vao);
        m_Vao = 0;
    }
}

void PostProcessStack::Ensure(
    std::unique_ptr<Framebuffer>& target,
    int width,
    int height,
    FramebufferFormat format,
    bool depth,
    bool nearest) {
    if (width <= 0 || height <= 0) {
        return;
    }
    if (!target) {
        target = std::make_unique<Framebuffer>(width, height, format, depth, nearest);
        return;
    }
    target->Resize(width, height);
}

void PostProcessStack::Resize(int viewportWidth, int viewportHeight, const PostProcessSettings& settings) {
    if (viewportWidth <= 0 || viewportHeight <= 0) {
        return;
    }
    const int scale = std::clamp(settings.pixelScale, 1, 8);
    const int sceneWidth = scale <= 1 ? viewportWidth : std::max(1, viewportWidth / scale);
    const int sceneHeight = scale <= 1 ? viewportHeight : std::max(1, viewportHeight / scale);
    m_ViewWidth = viewportWidth;
    m_ViewHeight = viewportHeight;
    m_SceneWidth = sceneWidth;
    m_SceneHeight = sceneHeight;
    m_PixelScale = scale;
    if (scale <= 1) {
        m_PresentX = 0;
        m_PresentY = 0;
        m_PresentW = viewportWidth;
        m_PresentH = viewportHeight;
    } else {
        m_PresentW = sceneWidth * scale;
        m_PresentH = sceneHeight * scale;
        m_PresentX = (viewportWidth - m_PresentW) / 2;
        m_PresentY = (viewportHeight - m_PresentH) / 2;
    }

    Ensure(m_Scene, sceneWidth, sceneHeight, FramebufferFormat::RGBA16F, true, false);
    const int bloomWidth = std::max(1, sceneWidth / 2);
    const int bloomHeight = std::max(1, sceneHeight / 2);
    Ensure(m_Bloom[0], bloomWidth, bloomHeight, FramebufferFormat::RGBA16F, false, false);
    Ensure(m_Bloom[1], bloomWidth, bloomHeight, FramebufferFormat::RGBA16F, false, false);
    Ensure(m_Ldr[0], sceneWidth, sceneHeight, FramebufferFormat::RGBA8, false, false);
    Ensure(m_Ldr[1], sceneWidth, sceneHeight, FramebufferFormat::RGBA8, false, false);
}

Framebuffer& PostProcessStack::SceneTarget() {
    if (!m_Scene) {
        Resize(1, 1, PostProcessSettings{});
    }
    return *m_Scene;
}

void PostProcessStack::PresentRect(int& x, int& y, int& width, int& height) const {
    x = m_PresentX;
    y = m_PresentY;
    width = m_PresentW;
    height = m_PresentH;
}

bool PostProcessStack::MapToScene(
    float framebufferX,
    float framebufferYTop,
    int framebufferHeight,
    float& sceneX,
    float& sceneYTop) const {
    if (m_SceneWidth <= 0 || m_SceneHeight <= 0 || m_PresentW <= 0 || m_PresentH <= 0 || framebufferHeight <= 0) {
        return false;
    }
    const float framebufferYBottom = static_cast<float>(framebufferHeight) - framebufferYTop;
    if (framebufferX < static_cast<float>(m_PresentX) || framebufferYBottom < static_cast<float>(m_PresentY) ||
        framebufferX >= static_cast<float>(m_PresentX + m_PresentW) ||
        framebufferYBottom >= static_cast<float>(m_PresentY + m_PresentH)) {
        return false;
    }
    const float u = (framebufferX - static_cast<float>(m_PresentX)) / static_cast<float>(m_PresentW);
    const float vBottom = (framebufferYBottom - static_cast<float>(m_PresentY)) / static_cast<float>(m_PresentH);
    sceneX = u * static_cast<float>(m_SceneWidth);
    sceneYTop = (1.0f - vBottom) * static_cast<float>(m_SceneHeight);
    return true;
}

void PostProcessStack::DrawQuad() const {
    glBindVertexArray(m_Vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

void PostProcessStack::BindTexture(int slot, std::uint32_t texture) const {
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(GL_TEXTURE_2D, texture);
}

void PostProcessStack::Apply(const PostProcessSettings& settings) {
    if (m_Scene == nullptr || m_Ldr[0] == nullptr || m_Scene->ColorTexture() == 0 || m_ViewWidth <= 0 || m_ViewHeight <= 0) {
        return;
    }
    GLint destination = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &destination);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    const Shader* bloomShader = m_Resources.Get(m_BloomShader);
    const Shader* compositeShader = m_Resources.Get(m_CompositeShader);
    const Shader* fxaaShader = m_Resources.Get(m_FxaaShader);
    const Shader* presentShader = m_Resources.Get(m_PresentShader);
    const bool shadersReady = compositeShader != nullptr && compositeShader->IsValid() && presentShader != nullptr &&
        presentShader->IsValid();
    if (!shadersReady) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, m_Scene->Id());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(destination));
        glBlitFramebuffer(
            0,
            0,
            m_Scene->Width(),
            m_Scene->Height(),
            0,
            0,
            m_ViewWidth,
            m_ViewHeight,
            GL_COLOR_BUFFER_BIT,
            GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(destination));
        return;
    }

    const bool useBloom = settings.bloom && settings.bloomIntensity > 0.0f && bloomShader != nullptr && bloomShader->IsValid() &&
        m_Bloom[0] != nullptr && m_Bloom[1] != nullptr;
    if (useBloom) {
        bloomShader->Bind();
        bloomShader->SetInt("u_Source", 0);
        bloomShader->SetInt("u_Mode", 0);
        bloomShader->SetFloat("u_Threshold", settings.bloomThreshold);
        bloomShader->SetFloat("u_Knee", settings.bloomKnee);
        bloomShader->SetVec2("u_Direction", glm::vec2(1.0f, 0.0f));
        bloomShader->SetVec2(
            "u_Texel",
            glm::vec2(1.0f / static_cast<float>(m_Bloom[0]->Width()), 1.0f / static_cast<float>(m_Bloom[0]->Height())));
        BindTexture(0, m_Scene->ColorTexture());
        m_Bloom[0]->Bind();
        DrawQuad();

        const float radius = std::max(settings.bloomRadius, 0.0f);
        const glm::vec2 texel(
            radius / static_cast<float>(m_Bloom[0]->Width()),
            radius / static_cast<float>(m_Bloom[0]->Height()));
        bloomShader->SetInt("u_Mode", 1);
        bloomShader->SetVec2("u_Texel", texel);
        for (int iteration = 0; iteration < 2; ++iteration) {
            bloomShader->SetVec2("u_Direction", glm::vec2(1.0f, 0.0f));
            BindTexture(0, m_Bloom[0]->ColorTexture());
            m_Bloom[1]->Bind();
            DrawQuad();
            bloomShader->SetVec2("u_Direction", glm::vec2(0.0f, 1.0f));
            BindTexture(0, m_Bloom[1]->ColorTexture());
            m_Bloom[0]->Bind();
            DrawQuad();
        }
    }

    int lutSize = 0;
    const Texture* lut = m_Resources.Get(settings.lut);
    const bool useLut = LutStrip(lut, lutSize);
    compositeShader->Bind();
    compositeShader->SetInt("u_Scene", 0);
    compositeShader->SetInt("u_Bloom", 1);
    compositeShader->SetInt("u_Lut", 2);
    compositeShader->SetInt("u_Aces", settings.aces ? 1 : 0);
    compositeShader->SetInt("u_BloomEnabled", useBloom ? 1 : 0);
    compositeShader->SetInt("u_LutEnabled", useLut ? 1 : 0);
    compositeShader->SetFloat("u_Exposure", settings.exposure);
    compositeShader->SetFloat("u_Contrast", settings.contrast);
    compositeShader->SetFloat("u_Saturation", settings.saturation);
    compositeShader->SetFloat("u_BloomIntensity", useBloom ? settings.bloomIntensity : 0.0f);
    compositeShader->SetFloat("u_Vignette", settings.vignetteIntensity);
    compositeShader->SetFloat("u_VignetteSmooth", settings.vignetteSmoothness);
    BindTexture(0, m_Scene->ColorTexture());
    BindTexture(1, useBloom ? m_Bloom[0]->ColorTexture() : m_Scene->ColorTexture());
    if (useLut) {
        lut->Bind(2);
    } else {
        BindTexture(2, m_Scene->ColorTexture());
    }
    m_Ldr[0]->Bind();
    DrawQuad();

    const bool useFxaa = settings.fxaa && m_PixelScale <= 1 && fxaaShader != nullptr && fxaaShader->IsValid() && m_Ldr[1] != nullptr;
    std::uint32_t source = m_Ldr[0]->ColorTexture();
    if (useFxaa) {
        fxaaShader->Bind();
        fxaaShader->SetInt("u_Source", 0);
        fxaaShader->SetVec2(
            "u_Texel",
            glm::vec2(1.0f / static_cast<float>(m_Ldr[0]->Width()), 1.0f / static_cast<float>(m_Ldr[0]->Height())));
        BindTexture(0, m_Ldr[0]->ColorTexture());
        m_Ldr[1]->Bind();
        DrawQuad();
        source = m_Ldr[1]->ColorTexture();
    }

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(destination));
    glViewport(0, 0, m_ViewWidth, m_ViewHeight);
    presentShader->Bind();
    presentShader->SetInt("u_Source", 0);
    presentShader->SetVec4(
        "u_Rect",
        glm::vec4(
            static_cast<float>(m_PresentX),
            static_cast<float>(m_PresentY),
            static_cast<float>(m_PresentW),
            static_cast<float>(m_PresentH)));
    presentShader->SetVec2("u_DestSize", glm::vec2(static_cast<float>(m_ViewWidth), static_cast<float>(m_ViewHeight)));
    presentShader->SetVec2("u_SceneSize", glm::vec2(static_cast<float>(m_SceneWidth), static_cast<float>(m_SceneHeight)));
    presentShader->SetInt("u_Nearest", m_PixelScale > 1 ? 1 : 0);
    BindTexture(0, source);
    DrawQuad();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}

void PostProcessStack::DrawTransition(const ScreenTransitionPlayback& playback) {
    if (playback.kind == ScreenTransitionKind::None || playback.progress <= 0.0f) {
        return;
    }
    const Shader* shader = m_Resources.Get(m_TransitionShader);
    if (shader == nullptr || !shader->IsValid() || m_Vao == 0) {
        return;
    }
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    shader->Bind();
    shader->SetVec3("u_Color", playback.color);
    shader->SetVec2("u_Direction", playback.direction);
    shader->SetFloat("u_Progress", std::clamp(playback.progress, 0.0f, 1.0f));
    shader->SetFloat("u_Softness", playback.softness);
    shader->SetInt("u_Kind", playback.kind == ScreenTransitionKind::Wipe ? 2 : 1);
    DrawQuad();
    glDisable(GL_BLEND);
    glUseProgram(0);
}

}  // namespace hyko

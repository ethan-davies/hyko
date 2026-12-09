#include "hyko/Lighting2D.h"

#include "hyko/AssetPath.h"
#include "hyko/Renderer2D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/Shader.h"
#include "hyko/SpriteAsset.h"

#include <glad/gl.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace hyko {

namespace {

struct ShadowPolygon {
    std::vector<glm::vec2> vertices;
    glm::vec2 center{0.0f};
    float boundingRadius = 0.0f;
};

std::vector<ShadowPolygon> CollectShadowPolygons(const Scene& scene) {
    std::vector<ShadowPolygon> result;
    for (const Entity& entity : scene.Entities()) {
        if (!entity.shadowCaster2D || !scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const ShadowCaster2DComponent& caster = *entity.shadowCaster2D;
        const Scene::WorldTransform world = scene.GetWorldTransform(entity.id);

        std::vector<glm::vec2> localPts;
        if (caster.points.size() >= 3) {
            localPts = caster.points;
        } else {
            const glm::vec2 minP = caster.offset - caster.halfExtents;
            const glm::vec2 maxP = caster.offset + caster.halfExtents;
            localPts = {
                {minP.x, minP.y},
                {maxP.x, minP.y},
                {maxP.x, maxP.y},
                {minP.x, maxP.y},
            };
        }

        ShadowPolygon poly;
        poly.vertices.reserve(localPts.size());
        glm::vec2 sum(0.0f);
        for (const glm::vec2& p : localPts) {
            const glm::vec4 wp = world.matrix * glm::vec4(p.x, p.y, 0.0f, 1.0f);
            const glm::vec2 pt(wp.x, wp.y);
            poly.vertices.push_back(pt);
            sum += pt;
        }
        poly.center = sum / static_cast<float>(poly.vertices.size());
        float maxDistSq = 0.0f;
        for (const glm::vec2& pt : poly.vertices) {
            const glm::vec2 d = pt - poly.center;
            maxDistSq = std::max(maxDistSq, d.x * d.x + d.y * d.y);
        }
        poly.boundingRadius = std::sqrt(maxDistSq);
        result.push_back(std::move(poly));
    }
    return result;
}

bool HasAnyNormalMappedSprite(const Scene& scene, const ResourceManager& resources) {
    for (const Entity& entity : scene.Entities()) {
        if (!entity.sprite || !scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        if (!entity.sprite->normalMap.IsNull() && resources.Get(entity.sprite->normalMap) != nullptr) {
            return true;
        }
    }
    return false;
}

void RenderNormalBuffer(
    const Scene& scene,
    const Camera& camera,
    Renderer2D& renderer2D,
    const ResourceManager& resources) {
    renderer2D.Begin(camera, false);
    for (const Entity& entity : scene.Entities()) {
        if (!entity.sprite || !scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const SpriteComponent& sprite = *entity.sprite;
        if (sprite.normalMap.IsNull()) {
            continue;
        }
        const Texture* normalTex = resources.Get(sprite.normalMap);
        if (normalTex == nullptr) {
            continue;
        }

        glm::vec2 uvMin(0.0f, 0.0f);
        glm::vec2 uvMax(1.0f, 1.0f);
        glm::vec2 pivot(0.5f, 0.5f);
        if (!sprite.asset.IsNull()) {
            if (const SpriteAsset* asset = resources.Get(sprite.asset)) {
                pivot = asset->Metadata().pivot;
                int frameIndex = sprite.frame;
                if (!sprite.animation.empty()) {
                    if (const SpriteClip* clip = asset->FindClip(sprite.animation)) {
                        if (!clip->frames.empty()) {
                            frameIndex = clip->frames[static_cast<std::size_t>(
                                std::clamp(sprite.frame, 0, static_cast<int>(clip->frames.size()) - 1))];
                        }
                    }
                }
                const TextureRegion sub = asset->Frame(frameIndex);
                uvMin = sub.uvMin;
                uvMax = sub.uvMax;
            }
        }
        if (sprite.flipX) {
            std::swap(uvMin.x, uvMax.x);
        }
        if (sprite.flipY) {
            std::swap(uvMin.y, uvMax.y);
        }

        const Scene::WorldTransform world = scene.GetWorldTransform(entity.id);
        glm::mat4 transform = world.matrix;
        const glm::vec2 pivotOffset(0.5f - pivot.x, 0.5f - pivot.y);
        if (pivotOffset.x != 0.0f || pivotOffset.y != 0.0f) {
            transform = glm::translate(transform, glm::vec3(pivotOffset, 0.0f));
        }
        renderer2D.DrawQuad(transform, glm::vec4(1.0f), normalTex, uvMin, uvMax);
    }
    renderer2D.End();
}

}  // namespace

Lighting2D::Lighting2D(ResourceManager& resources)
    : m_Resources(resources)
    , m_LightShader(resources.LoadShader(AssetPath("shaders/light2d.vert"), AssetPath("shaders/light2d.frag")))
    , m_ShadowShader(resources.LoadShader(AssetPath("shaders/shadow2d.vert"), AssetPath("shaders/shadow2d.frag")))
    , m_CompositeShader(
          resources.LoadShader(AssetPath("shaders/lightmap_composite.vert"), AssetPath("shaders/lightmap_composite.frag"))) {
    // Dynamic 2D quad VAO/VBO for per-light world quads.
    glGenVertexArrays(1, &m_QuadVao);
    glGenBuffers(1, &m_QuadVbo);
    glBindVertexArray(m_QuadVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_QuadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 2 * 6, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);

    // Dynamic 2D triangle VAO/VBO for shadow volumes.
    glGenVertexArrays(1, &m_ShadowVao);
    glGenBuffers(1, &m_ShadowVbo);
    glBindVertexArray(m_ShadowVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_ShadowVbo);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);

    // Static fullscreen quad VAO/VBO for lightmap composite.
    const float fullscreenVerts[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
    };
    glGenVertexArrays(1, &m_FullscreenVao);
    glGenBuffers(1, &m_FullscreenVbo);
    glBindVertexArray(m_FullscreenVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_FullscreenVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(fullscreenVerts), fullscreenVerts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 4, reinterpret_cast<const void*>(sizeof(float) * 2));

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

Lighting2D::~Lighting2D() {
    if (m_QuadVbo != 0) {
        glDeleteBuffers(1, &m_QuadVbo);
    }
    if (m_QuadVao != 0) {
        glDeleteVertexArrays(1, &m_QuadVao);
    }
    if (m_ShadowVbo != 0) {
        glDeleteBuffers(1, &m_ShadowVbo);
    }
    if (m_ShadowVao != 0) {
        glDeleteVertexArrays(1, &m_ShadowVao);
    }
    if (m_FullscreenVbo != 0) {
        glDeleteBuffers(1, &m_FullscreenVbo);
    }
    if (m_FullscreenVao != 0) {
        glDeleteVertexArrays(1, &m_FullscreenVao);
    }
}

void Lighting2D::EnsureFramebuffers(int width, int height, bool needNormals) {
    if (!m_LightmapFbo) {
        m_LightmapFbo = std::make_unique<Framebuffer>(width, height);
    } else {
        m_LightmapFbo->Resize(width, height);
    }
    if (needNormals) {
        if (!m_NormalFbo) {
            m_NormalFbo = std::make_unique<Framebuffer>(width, height);
        } else {
            m_NormalFbo->Resize(width, height);
        }
    }
}

void Lighting2D::RenderAndComposite(
    const Scene& scene,
    const Camera& camera,
    Renderer2D& renderer2D,
    const ResourceManager& resources,
    int viewportX,
    int viewportY,
    int viewportWidth,
    int viewportHeight) {
    const Lighting2DSettings& settings = scene.Lighting2D();
    if (!settings.enabled || viewportWidth <= 0 || viewportHeight <= 0) {
        return;
    }

    const Shader* lightShader = m_Resources.Get(m_LightShader);
    const Shader* shadowShader = m_Resources.Get(m_ShadowShader);
    const Shader* compositeShader = m_Resources.Get(m_CompositeShader);
    if (lightShader == nullptr || !lightShader->IsValid() || compositeShader == nullptr || !compositeShader->IsValid()) {
        return;
    }

    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    const GLboolean scissorWasEnabled = glIsEnabled(GL_SCISSOR_TEST);
    const GLboolean depthWasEnabled = glIsEnabled(GL_DEPTH_TEST);

    const bool useNormals = HasAnyNormalMappedSprite(scene, resources);
    EnsureFramebuffers(viewportWidth, viewportHeight, useNormals);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);

    if (useNormals && m_NormalFbo) {
        m_NormalFbo->Bind();
        glClearColor(0.5f, 0.5f, 1.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        RenderNormalBuffer(scene, camera, renderer2D, resources);
    }

    m_LightmapFbo->Bind();
    const glm::vec3 ambient = glm::max(settings.ambientColor * settings.ambientIntensity, glm::vec3(0.0f));
    glClearColor(ambient.r, ambient.g, ambient.b, 1.0f);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    const glm::mat4 viewProj = camera.ViewProjection();
    const Aabb viewBounds = camera.ViewBoundsXY();
    const std::vector<ShadowPolygon> casters =
        settings.enableShadows ? CollectShadowPolygons(scene) : std::vector<ShadowPolygon>{};
    std::vector<glm::vec2> shadowTriangles;

    for (const Entity& entity : scene.Entities()) {
        if (!entity.light2D || !scene.IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const Light2DComponent& light = *entity.light2D;
        if (light.radius <= 0.0f || light.intensity <= 0.0f) {
            continue;
        }

        const Scene::WorldTransform world = scene.GetWorldTransform(entity.id);
        const glm::vec2 lightPos(world.position.x, world.position.y);

        // Frustum cull against camera XY bounds.
        if (lightPos.x + light.radius < viewBounds.min.x || lightPos.x - light.radius > viewBounds.max.x ||
            lightPos.y + light.radius < viewBounds.min.y || lightPos.y - light.radius > viewBounds.max.y) {
            continue;
        }

        const bool useShadows =
            light.castShadows && settings.enableShadows && !casters.empty() && shadowShader != nullptr && shadowShader->IsValid();

        if (useShadows) {
            shadowTriangles.clear();
            const float extrudeDist = light.radius * 2.5f;
            for (const ShadowPolygon& poly : casters) {
                const glm::vec2 toCenter = poly.center - lightPos;
                const float maxDist = light.radius + poly.boundingRadius;
                if (toCenter.x * toCenter.x + toCenter.y * toCenter.y > maxDist * maxDist) {
                    continue;
                }
                const std::size_t n = poly.vertices.size();
                for (std::size_t i = 0; i < n; ++i) {
                    const glm::vec2 a = poly.vertices[i];
                    const glm::vec2 b = poly.vertices[(i + 1) % n];
                    const glm::vec2 dirA = a - lightPos;
                    const glm::vec2 dirB = b - lightPos;
                    const float lenA = std::sqrt(dirA.x * dirA.x + dirA.y * dirA.y);
                    const float lenB = std::sqrt(dirB.x * dirB.x + dirB.y * dirB.y);
                    if (lenA < 1e-5f || lenB < 1e-5f) {
                        continue;
                    }
                    const glm::vec2 aExt = a + (dirA / lenA) * extrudeDist;
                    const glm::vec2 bExt = b + (dirB / lenB) * extrudeDist;
                    shadowTriangles.push_back(a);
                    shadowTriangles.push_back(b);
                    shadowTriangles.push_back(bExt);
                    shadowTriangles.push_back(a);
                    shadowTriangles.push_back(bExt);
                    shadowTriangles.push_back(aExt);
                }
            }

            if (!shadowTriangles.empty()) {
                glEnable(GL_STENCIL_TEST);
                glClear(GL_STENCIL_BUFFER_BIT);
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                glStencilFunc(GL_ALWAYS, 1, 0xFF);
                glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

                shadowShader->Bind();
                shadowShader->SetMat4("u_ViewProjection", viewProj);
                glBindVertexArray(m_ShadowVao);
                glBindBuffer(GL_ARRAY_BUFFER, m_ShadowVbo);
                glBufferData(
                    GL_ARRAY_BUFFER,
                    static_cast<GLsizeiptr>(shadowTriangles.size() * sizeof(glm::vec2)),
                    shadowTriangles.data(),
                    GL_DYNAMIC_DRAW);
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(shadowTriangles.size()));

                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glStencilFunc(GL_EQUAL, 0, 0xFF);
                glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
            }
        }

        // Draw additive light quad.
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);

        lightShader->Bind();
        lightShader->SetMat4("u_ViewProjection", viewProj);
        lightShader->SetVec3("u_LightPos", glm::vec3(lightPos.x, lightPos.y, std::max(0.05f, light.zHeight)));
        lightShader->SetVec3("u_LightColor", light.color);
        lightShader->SetFloat("u_LightIntensity", light.intensity);
        lightShader->SetFloat("u_LightRadius", light.radius);
        lightShader->SetFloat("u_LightFalloff", std::max(0.05f, light.falloff));
        lightShader->SetInt("u_LightType", light.type == Light2DType::Spot ? 1 : 0);

        const float angle = world.ZRadians();
        const glm::vec3 spotDir(std::cos(angle), std::sin(angle), 0.0f);
        const float innerDeg = std::clamp(light.innerAngleDegrees, 0.0f, 180.0f);
        const float outerDeg = std::clamp(std::max(light.outerAngleDegrees, innerDeg), 0.0f, 180.0f);
        lightShader->SetVec3("u_SpotDir", spotDir);
        lightShader->SetFloat("u_InnerCos", std::cos(glm::radians(innerDeg)));
        lightShader->SetFloat("u_OuterCos", std::cos(glm::radians(outerDeg)));

        if (useNormals && m_NormalFbo) {
            lightShader->SetInt("u_UseNormalMap", 1);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, m_NormalFbo->ColorTexture());
            lightShader->SetInt("u_NormalMap", 0);
        } else {
            lightShader->SetInt("u_UseNormalMap", 0);
        }

        const float x0 = lightPos.x - light.radius;
        const float x1 = lightPos.x + light.radius;
        const float y0 = lightPos.y - light.radius;
        const float y1 = lightPos.y + light.radius;
        const float quadVerts[12] = {
            x0, y0, x1, y0, x1, y1,
            x0, y0, x1, y1, x0, y1,
        };
        glBindVertexArray(m_QuadVao);
        glBindBuffer(GL_ARRAY_BUFFER, m_QuadVbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quadVerts), quadVerts);
        glDrawArrays(GL_TRIANGLES, 0, 6);

        glDisable(GL_STENCIL_TEST);
    }

    // Multiplicative composite onto target framebuffer.
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(viewportX, viewportY, viewportWidth, viewportHeight);
    if (scissorWasEnabled) {
        glEnable(GL_SCISSOR_TEST);
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_ZERO);

    compositeShader->Bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_LightmapFbo->ColorTexture());
    compositeShader->SetInt("u_Lightmap", 0);

    glBindVertexArray(m_FullscreenVao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);

    // Restore standard blend & depth state.
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (depthWasEnabled) {
        glEnable(GL_DEPTH_TEST);
    }
}

}  // namespace hyko

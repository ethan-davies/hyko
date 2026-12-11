#include "hyko/Scene.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Font.h"
#include "hyko/Camera.h"
#include "hyko/Frustum.h"
#include "hyko/Mesh.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"

#include "scene/SceneDetail.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
void Scene::RenderMeshes(Renderer3D& renderer, ResourceManager& resources) const {
    struct DrawItem {
        const Mesh* mesh = nullptr;
        glm::mat4 model{1.0f};
        MaterialComponent material;
        const Texture* albedo = nullptr;
        const Texture* normal = nullptr;
        const Texture* metallicRoughness = nullptr;
        const Texture* ao = nullptr;
        const Texture* emissive = nullptr;
        const Shader* shader = nullptr;
        DrawOrder order;
        Aabb3 bounds;
        std::vector<glm::mat4> bones;
        bool castShadows = true;
    };

    const Camera& camera = renderer.ViewCamera();
    const Frustum frustum = Frustum::FromViewProjection(camera.ViewProjection());
    std::vector<DrawItem> draws;
    draws.reserve(m_Entities.size());

    for (const Entity& entity : m_Entities) {
        if (!entity.mesh || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const Mesh* mesh = resources.Get(entity.mesh->mesh);
        if (mesh == nullptr && entity.mesh->meshPath.empty()) {
            mesh = resources.Get(resources.Primitive(entity.mesh->primitive));
        }
        if (mesh == nullptr || mesh->IndexCount() == 0) {
            continue;
        }

        DrawItem item;
        item.mesh = mesh;
        item.model = GetWorldTransform(entity.id).matrix;
        const MeshBounds& local = mesh->Bounds();
        item.bounds = TransformedBounds(local.min, local.max, item.model);
        const Sphere sphere = BoundingSphere(item.bounds);
        if (!frustum.Intersects(sphere) && !frustum.Intersects(item.bounds)) {
            continue;
        }

        if (entity.material) {
            item.material = *entity.material;
            item.albedo = resources.Get(item.material.albedoTexture);
            item.normal = resources.Get(item.material.normalTexture);
            item.metallicRoughness = resources.Get(item.material.metallicRoughnessTexture);
            item.ao = resources.Get(item.material.aoTexture);
            item.emissive = resources.Get(item.material.emissiveTexture);
            item.shader = resources.Get(item.material.shader);
        }
        if (item.albedo == nullptr) {
            item.albedo = resources.Get(mesh->DefaultMap(MeshMap::Albedo));
        }
        if (item.normal == nullptr) {
            item.normal = resources.Get(mesh->DefaultMap(MeshMap::Normal));
        }
        if (item.metallicRoughness == nullptr) {
            item.metallicRoughness = resources.Get(mesh->DefaultMap(MeshMap::MetallicRoughness));
        }
        if (item.ao == nullptr) {
            item.ao = resources.Get(mesh->DefaultMap(MeshMap::Occlusion));
        }
        if (item.emissive == nullptr) {
            item.emissive = resources.Get(mesh->DefaultMap(MeshMap::Emissive));
        }

        item.order.transparent =
            item.material.albedo.a < 0.999f || item.material.blend != BlendMode::Alpha;
        item.order.id = entity.id;
        const glm::vec4 view = camera.View() * glm::vec4(sphere.center, 1.0f);
        item.order.viewDepth = -view.z;

        const Skeleton& skeleton = mesh->GetSkeleton();
        if (!skeleton.empty()) {
            const auto wrap = [](float time, float duration, bool loop) {
                if (!(duration > 0.0f)) {
                    return std::max(0.0f, time);
                }
                if (!loop) {
                    return std::clamp(time, 0.0f, duration);
                }
                time = std::fmod(time, duration);
                if (time < 0.0f) {
                    time += duration;
                }
                return time;
            };
            const AnimatorState* state = nullptr;
            if (entity.animator) {
                for (const AnimatorState& candidate : entity.animator->states) {
                    if (candidate.name == entity.animator->current) {
                        state = &candidate;
                        break;
                    }
                }
            }
            const SkeletalClip* clip = state != nullptr ? skeleton.FindClip(state->clip) : nullptr;
            std::vector<JointPose> pose;
            if (clip == nullptr) {
                SampleClip(skeleton, SkeletalClip{}, 0.0f, pose);
            } else {
                const bool loop = state->loop;
                const float time = wrap(entity.animator->time, clip->duration, loop);
                SampleClip(skeleton, *clip, time, pose);
                if (entity.animator->blend < 1.0f && !entity.animator->previous.empty()) {
                    if (const SkeletalClip* previous = skeleton.FindClip(entity.animator->previous)) {
                        std::vector<JointPose> from;
                        const float previousTime = wrap(entity.animator->previousTime, previous->duration, entity.animator->previousLoop);
                        SampleClip(skeleton, *previous, previousTime, from);
                        BlendJointPoses(from, pose, entity.animator->blend, pose);
                    }
                }
            }
            BuildBonePalette(skeleton, pose, item.bones);
        }
        draws.push_back(std::move(item));
    }

    for (const Entity& entity : m_Entities) {
        if (!entity.particles || entity.particles->renderMode != ParticleRenderMode::Mesh ||
            !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        const auto poolIt = m_ParticlePools.find(entity.id);
        if (poolIt == m_ParticlePools.end()) {
            continue;
        }
        const ParticleEmitterComponent& emitter = *entity.particles;
        const Mesh* mesh = emitter.meshPath.empty() ? nullptr : resources.Get(emitter.mesh);
        if (mesh == nullptr) {
            mesh = resources.Get(resources.Primitive(emitter.meshPrimitive));
        }
        if (mesh == nullptr || mesh->IndexCount() == 0) {
            continue;
        }
        const WorldTransform world = GetWorldTransform(entity.id);
        const MeshBounds& local = mesh->Bounds();
        for (const Particle& particle : poolIt->second.particles) {
            if (!ParticleAlive(particle.age, particle.lifetime)) {
                continue;
            }
            const float t = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
            const float size = std::max(glm::mix(particle.sizeStart, particle.sizeEnd, t), 0.0f);
            const glm::vec3 position = ParticleWorldPosition(world, particle.position, emitter.localSpace);
            glm::vec3 axis = particle.spinAxis;
            if (glm::dot(axis, axis) < 1.0e-8f) {
                axis = glm::vec3(0.0f, 1.0f, 0.0f);
            } else {
                axis = glm::normalize(axis);
            }
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), position) *
                glm::mat4_cast(glm::angleAxis(particle.rotation, axis)) *
                glm::scale(glm::mat4(1.0f), glm::vec3(size));
            const Aabb3 bounds = TransformedBounds(local.min, local.max, model);
            const Sphere sphere = BoundingSphere(bounds);
            if (!frustum.Intersects(sphere) && !frustum.Intersects(bounds)) {
                continue;
            }

            DrawItem item;
            item.mesh = mesh;
            item.model = model;
            item.castShadows = false;
            item.material.albedo = glm::mix(particle.colorStart, particle.colorEnd, t);
            item.material.metallic = 0.0f;
            item.material.roughness = 1.0f;
            item.material.blend = emitter.blend;
            item.bounds = bounds;
            item.order.transparent =
                item.material.albedo.a < 0.999f || item.material.blend != BlendMode::Alpha;
            item.order.id = entity.id;
            const glm::vec4 view = camera.View() * glm::vec4(sphere.center, 1.0f);
            item.order.viewDepth = -view.z;
            draws.push_back(std::move(item));
        }
    }

    std::sort(draws.begin(), draws.end(), [](const DrawItem& a, const DrawItem& b) {
        return DrawPrecedes(a.order, b.order);
    });

    Renderer3D::DirectionalLight directional;
    directional.intensity = 0.0f;
    directional.castShadows = false;
    bool anyLight = false;
    bool haveDirectional = false;
    std::array<Renderer3D::PointLight, Renderer3D::kMaxPointLights> points{};
    std::array<Renderer3D::SpotLight, Renderer3D::kMaxSpotLights> spots{};
    int pointCount = 0;
    int spotCount = 0;

    const SkyboxComponent* sky = nullptr;
    for (const Entity& entity : m_Entities) {
        if (!IsActiveInHierarchy(entity.id)) {
            continue;
        }
        if (sky == nullptr && entity.skybox) {
            sky = &(*entity.skybox);
        }
        if (!entity.light3D) {
            continue;
        }
        const WorldTransform world = GetWorldTransform(entity.id);
        glm::vec3 direction = world.rotation * glm::vec3(0.0f, -1.0f, 0.0f);
        if (glm::dot(direction, direction) > 1.0e-8f) {
            direction = glm::normalize(direction);
        } else {
            direction = glm::vec3(0.0f, -1.0f, 0.0f);
        }
        const Light3DComponent& light = *entity.light3D;
        anyLight = true;
        if (light.type == Light3DType::Directional) {
            if (haveDirectional) {
                continue;
            }
            haveDirectional = true;
            directional.direction = direction;
            directional.color = light.color;
            directional.intensity = light.intensity;
            directional.castShadows = light.castShadows;
        } else if (light.type == Light3DType::Point) {
            if (pointCount >= Renderer3D::kMaxPointLights) {
                continue;
            }
            Renderer3D::PointLight& slot = points[static_cast<std::size_t>(pointCount++)];
            slot.position = world.position;
            slot.color = light.color;
            slot.intensity = light.intensity;
            slot.range = light.range;
            slot.castShadows = light.castShadows;
        } else if (pointCount >= 0 && spotCount < Renderer3D::kMaxSpotLights) {
            float inner = std::cos(glm::radians(light.innerAngleDegrees));
            float outer = std::cos(glm::radians(light.outerAngleDegrees));
            if (inner < outer) {
                std::swap(inner, outer);
            }
            Renderer3D::SpotLight& slot = spots[static_cast<std::size_t>(spotCount++)];
            slot.position = world.position;
            slot.direction = direction;
            slot.color = light.color;
            slot.intensity = light.intensity;
            slot.range = light.range;
            slot.innerCos = inner;
            slot.outerCos = outer;
            slot.castShadows = light.castShadows;
        }
    }

    if (!anyLight) {
        directional = Renderer3D::DirectionalLight{};
        directional.castShadows = false;
    }
    renderer.SetDirectionalLight(directional);
    renderer.SetPointLights(std::span<const Renderer3D::PointLight>(points.data(), static_cast<std::size_t>(pointCount)));
    renderer.SetSpotLights(std::span<const Renderer3D::SpotLight>(spots.data(), static_cast<std::size_t>(spotCount)));
    const glm::vec3 sun = haveDirectional || !anyLight ? directional.direction : glm::vec3(0.0f, -1.0f, 0.0f);
    renderer.SetSkybox(sky, sun);

    std::vector<Renderer3D::ShadowCaster> casters;
    casters.reserve(draws.size());
    for (const DrawItem& item : draws) {
        if (item.order.transparent || item.mesh == nullptr || !item.castShadows) {
            continue;
        }
        Renderer3D::ShadowCaster caster;
        caster.mesh = item.mesh;
        caster.model = item.model;
        caster.bounds = item.bounds;
        caster.bones = item.bones;
        casters.push_back(caster);
    }
    renderer.RenderShadows(casters);
    renderer.DrawSkybox();
    for (const DrawItem& item : draws) {
        renderer.Draw(
            *item.mesh,
            item.model,
            item.material,
            item.albedo,
            item.normal,
            item.metallicRoughness,
            item.ao,
            item.emissive,
            item.shader,
            item.order.transparent,
            item.bones);
    }
}

void Scene::RenderMeshOutline(
    EntityId id,
    Renderer3D& renderer,
    ResourceManager& resources,
    const glm::vec4& color,
    float thicknessPx,
    int viewportWidth,
    int viewportHeight) const {
    const Entity* entity = Find(id);
    if (entity == nullptr || !entity->mesh || !entity->transform || !IsActiveInHierarchy(id)) {
        return;
    }
    const Mesh* mesh = resources.Get(entity->mesh->mesh);
    if (mesh == nullptr && entity->mesh->meshPath.empty()) {
        mesh = resources.Get(resources.Primitive(entity->mesh->primitive));
    }
    if (mesh == nullptr || mesh->IndexCount() == 0) {
        return;
    }

    const glm::mat4 model = GetWorldTransform(id).matrix;
    std::vector<glm::mat4> bones;
    const Skeleton& skeleton = mesh->GetSkeleton();
    if (!skeleton.empty()) {
        const auto wrap = [](float time, float duration, bool loop) {
            if (!(duration > 0.0f)) {
                return std::max(0.0f, time);
            }
            if (!loop) {
                return std::clamp(time, 0.0f, duration);
            }
            time = std::fmod(time, duration);
            if (time < 0.0f) {
                time += duration;
            }
            return time;
        };
        const AnimatorState* state = nullptr;
        if (entity->animator) {
            for (const AnimatorState& candidate : entity->animator->states) {
                if (candidate.name == entity->animator->current) {
                    state = &candidate;
                    break;
                }
            }
        }
        const SkeletalClip* clip = state != nullptr ? skeleton.FindClip(state->clip) : nullptr;
        std::vector<JointPose> pose;
        if (clip == nullptr) {
            SampleClip(skeleton, SkeletalClip{}, 0.0f, pose);
        } else {
            const float time = wrap(entity->animator->time, clip->duration, state->loop);
            SampleClip(skeleton, *clip, time, pose);
            if (entity->animator->blend < 1.0f && !entity->animator->previous.empty()) {
                if (const SkeletalClip* previous = skeleton.FindClip(entity->animator->previous)) {
                    std::vector<JointPose> from;
                    const float previousTime =
                        wrap(entity->animator->previousTime, previous->duration, entity->animator->previousLoop);
                    SampleClip(skeleton, *previous, previousTime, from);
                    BlendJointPoses(from, pose, entity->animator->blend, pose);
                }
            }
        }
        BuildBonePalette(skeleton, pose, bones);
    }

    renderer.DrawOutline(*mesh, model, bones, color, thicknessPx, viewportWidth, viewportHeight);
}
}  // namespace hyko

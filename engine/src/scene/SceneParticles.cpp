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
namespace {

constexpr float kTau = 6.28318530718f;

float SampleSigned(std::mt19937& rng, float variance) {
    if (variance == 0.0f) {
        return 0.0f;
    }
    return std::uniform_real_distribution<float>(-1.0f, 1.0f)(rng) * variance;
}

float SampleUnit(std::mt19937& rng) {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);
}

glm::vec3 RandomUnitVector(std::mt19937& rng) {
    const float z = std::uniform_real_distribution<float>(-1.0f, 1.0f)(rng);
    const float angle = SampleUnit(rng) * kTau;
    const float radius = std::sqrt(std::max(0.0f, 1.0f - z * z));
    return glm::vec3(radius * std::cos(angle), radius * std::sin(angle), z);
}

void OrthonormalBasis(const glm::vec3& axis, glm::vec3& tangent, glm::vec3& bitangent) {
    const glm::vec3 helper = std::abs(axis.y) < 0.999f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
    tangent = glm::normalize(glm::cross(helper, axis));
    bitangent = glm::cross(axis, tangent);
}

glm::vec3 VariedVelocity(const ParticleEmitterComponent& emitter, std::mt19937& rng) {
    return glm::vec3(
        emitter.velocity.x + SampleSigned(rng, emitter.velocityVariance.x),
        emitter.velocity.y + SampleSigned(rng, emitter.velocityVariance.y),
        emitter.velocity.z + SampleSigned(rng, emitter.velocityVariance.z));
}

int SheetFrame(const ParticleEmitterComponent& emitter, const SpriteAsset* sprite, float age) {
    if (sprite == nullptr || sprite->FrameCount() <= 0 || emitter.sheetFps <= 0.0f) {
        return emitter.frame;
    }
    const int count = sprite->FrameCount();
    int index = emitter.frame + static_cast<int>(std::floor(age * emitter.sheetFps));
    index %= count;
    if (index < 0) {
        index += count;
    }
    return index;
}

}  // namespace

void Scene::DrawParticles(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const {
    if (!entity.particles || entity.particles->renderMode == ParticleRenderMode::Mesh) {
        return;
    }
    const ParticleEmitterComponent& emitter = *entity.particles;
    const auto it = m_ParticlePools.find(entity.id);
    if (it == m_ParticlePools.end() || it->second.particles.empty()) {
        return;
    }

    const SpriteAsset* sprite = (!emitter.spritePath.empty()) ? resources.Get(emitter.asset) : nullptr;
    const WorldTransform world = GetWorldTransform(entity.id);
    const Camera* camera = renderer.ActiveCamera();
    const bool depthTest = camera != nullptr && camera->Projection() == ProjectionMode::Perspective;
    const glm::vec3 cameraRight = camera != nullptr ? camera->Right() : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 cameraUp = camera != nullptr ? camera->Up() : glm::vec3(0.0f, 1.0f, 0.0f);
    const std::optional<Aabb>& cull = renderer.CullBounds();
    if (depthTest) {
        renderer.SetDepthTest(true);
    }

    for (const Particle& particle : it->second.particles) {
        if (!ParticleAlive(particle.age, particle.lifetime)) {
            continue;
        }
        const float t = std::clamp(particle.age / particle.lifetime, 0.0f, 1.0f);
        const float size = std::max(glm::mix(particle.sizeStart, particle.sizeEnd, t), 0.0f);
        const glm::vec3 position = ParticleWorldPosition(world, particle.position, emitter.localSpace);
        if (cull) {
            const float half = size * 0.5f;
            const Aabb particleBounds{
                glm::vec2(position.x - half, position.y - half),
                glm::vec2(position.x + half, position.y + half),
            };
            if (!particleBounds.Overlaps(*cull)) {
                continue;
            }
        }

        const float c = std::cos(particle.rotation);
        const float s = std::sin(particle.rotation);
        const glm::vec3 axisX = (cameraRight * c + cameraUp * s) * size;
        const glm::vec3 axisY = (cameraUp * c - cameraRight * s) * size;
        glm::mat4 transform(1.0f);
        transform[0] = glm::vec4(axisX, 0.0f);
        transform[1] = glm::vec4(axisY, 0.0f);
        transform[2] = glm::vec4(glm::cross(cameraRight, cameraUp), 0.0f);
        transform[3] = glm::vec4(position, 1.0f);

        const glm::vec4 color = glm::mix(particle.colorStart, particle.colorEnd, t);
        UseSurface(renderer, &resources, emitter.blend, nullptr);
        if (sprite != nullptr) {
            const TextureRegion region = sprite->Frame(SheetFrame(emitter, sprite, particle.age));
            renderer.DrawQuad(transform, color, region.texture, region.uvMin, region.uvMax);
        } else {
            renderer.DrawQuad(transform, color, nullptr);
        }
    }

    if (depthTest) {
        renderer.SetDepthTest(false);
    }
}


Scene::ParticlePool* Scene::PrepareParticlePool(EntityId id) {
    Entity* entity = Find(id);
    if (entity == nullptr || !entity->particles) {
        return nullptr;
    }
    ParticleEmitterComponent& emitter = *entity->particles;
    ParticlePool& pool = m_ParticlePools[id];
    const int maxParticles = std::clamp(emitter.maxParticles, 1, 4096);
    if (pool.particles.size() != static_cast<std::size_t>(maxParticles)) {
        pool.spawnAccumulator = 0.0f;
        pool.particles.clear();
        pool.particles.resize(static_cast<std::size_t>(maxParticles));
        for (Particle& particle : pool.particles) {
            particle.age = -1.0f;
        }
    }
    if (!pool.playbackReady) {
        pool.rng.seed(static_cast<std::uint32_t>(id) * 1664525u + 1013904223u);
        pool.emitting = emitter.playOnStart;
        pool.emissionTime = 0.0f;
        pool.playbackReady = true;
    }
    return &pool;
}

void Scene::SpawnParticle(ParticlePool& pool, const ParticleEmitterComponent& emitter, const WorldTransform& world) {
    if (emitter.lifetime <= 0.0f || pool.particles.empty()) {
        return;
    }

    std::size_t index = 0;
    bool foundDead = false;
    for (std::size_t i = 0; i < pool.particles.size(); ++i) {
        if (pool.particles[i].age < 0.0f) {
            index = i;
            foundDead = true;
            break;
        }
    }
    if (!foundDead) {
        index = 0;
        for (std::size_t i = 1; i < pool.particles.size(); ++i) {
            if (pool.particles[i].age > pool.particles[index].age) {
                index = i;
            }
        }
    }

    const float radius = std::max(emitter.shapeRadius, 0.0f);
    const glm::vec3 varied = VariedVelocity(emitter, pool.rng);
    glm::vec3 localPos(0.0f);
    glm::vec3 localVel = varied;

    switch (emitter.shape) {
    case ParticleShape::Circle: {
        const float angle = SampleUnit(pool.rng) * kTau;
        float distance = radius;
        if (!emitter.shapeEdge) {
            distance *= std::sqrt(SampleUnit(pool.rng));
        }
        localPos = glm::vec3(std::cos(angle) * distance, std::sin(angle) * distance, 0.0f);
        break;
    }
    case ParticleShape::Box:
        localPos = glm::vec3(
            SampleSigned(pool.rng, emitter.shapeSize.x),
            SampleSigned(pool.rng, emitter.shapeSize.y),
            SampleSigned(pool.rng, emitter.shapeSize.z));
        break;
    case ParticleShape::Cone: {
        glm::vec3 axis = varied;
        float speed = glm::length(axis);
        if (speed < 1.0e-6f) {
            axis = glm::vec3(0.0f, 1.0f, 0.0f);
            speed = 0.0f;
        } else {
            axis /= speed;
        }
        glm::vec3 tangent(1.0f, 0.0f, 0.0f);
        glm::vec3 bitangent(0.0f, 0.0f, 1.0f);
        OrthonormalBasis(axis, tangent, bitangent);
        const float maxAngle = glm::radians(std::clamp(emitter.shapeAngleDegrees, 0.0f, 180.0f));
        const float cosMax = std::cos(maxAngle);
        const float cosTheta = cosMax + (1.0f - cosMax) * SampleUnit(pool.rng);
        const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
        const float phi = SampleUnit(pool.rng) * kTau;
        const glm::vec3 direction =
            axis * cosTheta + tangent * (sinTheta * std::cos(phi)) + bitangent * (sinTheta * std::sin(phi));
        const float disc = radius * std::sqrt(SampleUnit(pool.rng));
        const float discAngle = SampleUnit(pool.rng) * kTau;
        localPos = tangent * (disc * std::cos(discAngle)) + bitangent * (disc * std::sin(discAngle));
        localVel = direction * speed;
        break;
    }
    case ParticleShape::Sphere:
    case ParticleShape::Hemisphere: {
        glm::vec3 direction = RandomUnitVector(pool.rng);
        if (emitter.shape == ParticleShape::Hemisphere && direction.y < 0.0f) {
            direction.y = -direction.y;
        }
        if (glm::dot(direction, direction) > 1.0e-8f) {
            direction = glm::normalize(direction);
        } else {
            direction = glm::vec3(0.0f, 1.0f, 0.0f);
        }
        float distance = radius;
        if (!emitter.shapeEdge) {
            distance *= std::cbrt(SampleUnit(pool.rng));
        }
        localPos = direction * distance;
        localVel = direction * glm::length(varied);
        break;
    }
    case ParticleShape::Point:
        break;
    }

    Particle& particle = pool.particles[index];
    if (emitter.localSpace) {
        particle.position = localPos;
        particle.velocity = localVel;
    } else {
        particle.position = glm::vec3(world.matrix * glm::vec4(localPos, 1.0f));
        particle.velocity = world.rotation * localVel;
    }
    particle.spinAxis = RandomUnitVector(pool.rng);
    particle.rotation = glm::radians(emitter.rotationDegrees + SampleSigned(pool.rng, emitter.rotationVarianceDegrees));
    particle.angularVelocity = glm::radians(
        emitter.angularVelocityDegrees + SampleSigned(pool.rng, emitter.angularVelocityVarianceDegrees));
    particle.age = 0.0f;
    particle.lifetime = emitter.lifetime;
    particle.colorStart = emitter.colorStart;
    particle.colorEnd = emitter.colorEnd;
    particle.sizeStart = emitter.sizeStart;
    particle.sizeEnd = emitter.sizeEnd;
}

void Scene::PlayParticles(EntityId id) {
    ParticlePool* pool = PrepareParticlePool(id);
    if (pool == nullptr) {
        return;
    }
    pool->emitting = true;
    pool->emissionTime = 0.0f;
}

void Scene::StopParticles(EntityId id) {
    ParticlePool* pool = PrepareParticlePool(id);
    if (pool == nullptr) {
        return;
    }
    pool->emitting = false;
}

void Scene::BurstParticles(EntityId id, int count) {
    Entity* entity = Find(id);
    if (entity == nullptr || !entity->particles) {
        return;
    }
    ParticlePool* pool = PrepareParticlePool(id);
    if (pool == nullptr) {
        return;
    }
    const int maxParticles = std::clamp(entity->particles->maxParticles, 1, 4096);
    count = std::clamp(count, 0, maxParticles);
    const WorldTransform world = GetWorldTransform(id);
    for (int i = 0; i < count; ++i) {
        SpawnParticle(*pool, *entity->particles, world);
    }
}

bool Scene::ParticlesPlaying(EntityId id) const {
    const auto it = m_ParticlePools.find(id);
    if (it != m_ParticlePools.end() && it->second.playbackReady) {
        return it->second.emitting;
    }
    const Entity* entity = Find(id);
    return entity != nullptr && entity->particles && entity->particles->playOnStart;
}

void Scene::SimulateParticles(float dt) {
    if (dt <= 0.0f) {
        return;
    }
    for (Entity& entity : m_Entities) {
        if (!entity.particles || !IsActiveInHierarchy(entity.id)) {
            continue;
        }
        ParticlePool* pool = PrepareParticlePool(entity.id);
        if (pool == nullptr) {
            continue;
        }
        ParticleEmitterComponent& emitter = *entity.particles;
        const WorldTransform world = GetWorldTransform(entity.id);
        glm::vec3 gravity(0.0f, -emitter.gravityScale, 0.0f);
        if (emitter.localSpace) {
            gravity = glm::inverse(world.rotation) * gravity;
        }
        const float drag = std::max(emitter.drag, 0.0f);
        const float dragScale = drag > 0.0f ? std::exp(-drag * dt) : 1.0f;

        for (Particle& particle : pool->particles) {
            if (particle.age < 0.0f) {
                continue;
            }
            particle.age += dt;
            particle.velocity += gravity * dt;
            particle.velocity *= dragScale;
            particle.position += particle.velocity * dt;
            particle.rotation += particle.angularVelocity * dt;
            if (particle.age >= particle.lifetime) {
                particle.age = -1.0f;
            }
        }

        const bool withinDuration = emitter.looping || pool->emissionTime < std::max(emitter.duration, 0.0f);
        if (!pool->emitting || !withinDuration || emitter.spawnRate <= 0.0f || emitter.lifetime <= 0.0f) {
            if (pool->emitting && !emitter.looping && !withinDuration) {
                pool->emitting = false;
            }
            continue;
        }
        if (!emitter.looping) {
            pool->emissionTime += dt;
        }
        pool->spawnAccumulator += emitter.spawnRate * dt;
        while (pool->spawnAccumulator >= 1.0f) {
            pool->spawnAccumulator -= 1.0f;
            SpawnParticle(*pool, emitter, world);
        }
        if (!emitter.looping && pool->emissionTime >= emitter.duration) {
            pool->emitting = false;
        }
    }
}

std::size_t Scene::ActiveParticleCount(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return 0;
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return 0;
    }
    std::size_t count = 0;
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            ++count;
        }
    }
    return count;
}

std::vector<glm::vec2> Scene::ActiveParticlePositions(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return {};
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return {};
    }
    const WorldTransform world = GetWorldTransform(emitter);
    std::vector<glm::vec2> positions;
    positions.reserve(it->second.particles.size());
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            positions.push_back(XY(ParticleWorldPosition(world, particle.position, entity->particles->localSpace)));
        }
    }
    return positions;
}

std::vector<glm::vec3> Scene::ActiveParticleVelocities(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return {};
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return {};
    }
    const WorldTransform world = GetWorldTransform(emitter);
    std::vector<glm::vec3> velocities;
    velocities.reserve(it->second.particles.size());
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            velocities.push_back(ParticleWorldVelocity(world, particle.velocity, entity->particles->localSpace));
        }
    }
    return velocities;
}

std::vector<float> Scene::ActiveParticleRotations(EntityId emitter) const {
    const Entity* entity = Find(emitter);
    if (entity == nullptr || !entity->particles) {
        return {};
    }
    const auto it = m_ParticlePools.find(emitter);
    if (it == m_ParticlePools.end()) {
        return {};
    }
    std::vector<float> rotations;
    rotations.reserve(it->second.particles.size());
    for (const Particle& particle : it->second.particles) {
        if (ParticleAlive(particle.age, particle.lifetime)) {
            rotations.push_back(particle.rotation);
        }
    }
    return rotations;
}
}  // namespace hyko

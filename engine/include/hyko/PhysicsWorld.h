#pragma once

#include "hyko/EntityId.h"

#include <glm/vec2.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace hyko {

class EventBus;
class Scene;

// Box2D world for one play session. Not part of the scene, so a play snapshot stays a plain copy.
// One world unit is one meter. Gravity is (0, -10).
class PhysicsWorld {
public:
    struct Touch {
        EntityId a = kNullEntity;
        EntityId b = kNullEntity;
        bool enter = true;
        // Points from `a` toward `b` on enter.
        glm::vec2 normal{0.0f, 0.0f};
        glm::vec2 point{0.0f, 0.0f};
        bool isSensor = false;
    };

    struct RayHit {
        bool hit = false;
        EntityId entity = kNullEntity;
        glm::vec2 point{0.0f, 0.0f};
        glm::vec2 normal{0.0f, 0.0f};
        float fraction = 1.0f;
    };

    struct DebugRay {
        glm::vec2 origin{0.0f, 0.0f};
        glm::vec2 end{0.0f, 0.0f};
        bool hit = false;
        glm::vec2 hitPoint{0.0f, 0.0f};
    };

    PhysicsWorld();
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // Seconds in one physics step. Script fixed updates use the same value.
    static constexpr float kFixedDeltaTime = 1.0f / 60.0f;
    // Wall-clock spikes never produce more than this many steps in one call.
    static constexpr int kMaxFixedSteps = 5;

    // Called immediately before each fixed step, with `kFixedDeltaTime`.
    using FixedStepCallback = void (*)(void* user, float fixedDt);

    // Fixed 1/60 steps, at most five per call. Writes dynamic and kinematic poses back to the scene.
    // Contacts are the begin and end events from those steps. Also enqueues CollisionEvent when `events` is set.
    // `beforeStep` runs before each integration. The world is reconciled again afterward so kinematic
    // poses, new bodies, and destroyed bodies from that callback take part in the step.
    void Step(
        Scene& scene,
        float dt,
        EventBus* events,
        FixedStepCallback beforeStep = nullptr,
        void* user = nullptr);
    const std::vector<Touch>& Contacts() const;
    const std::vector<DebugRay>& DebugRays() const;
    void ClearDebugRays();

    void SetGravity(glm::vec2 gravity);
    glm::vec2 Gravity() const;
    void SetFixedDeltaTime(float fixedDt);
    float FixedDeltaTime() const;
    // Remainder of the fixed step, 0 at a just-finished step and 1 just before the next one.
    float InterpolationAlpha() const;

    void SetVelocity(EntityId id, glm::vec2 velocity);
    glm::vec2 Velocity(EntityId id) const;
    void ApplyForce(EntityId id, glm::vec2 force);
    void ApplyImpulse(EntityId id, glm::vec2 impulse);
    void SetAngularVelocity(EntityId id, float radiansPerSecond);
    float AngularVelocity(EntityId id) const;
    void SetGravityScale(EntityId id, float scale);
    // Closest hit along `translation` (direction times distance), starting at `origin`.
    RayHit Raycast(
        glm::vec2 origin,
        glm::vec2 translation,
        std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    // All hits along `translation`, sorted closest-first by `fraction`.
    std::vector<RayHit> RaycastAll(
        glm::vec2 origin,
        glm::vec2 translation,
        std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    // Deduplicated entity ids overlapping a world-space circle.
    std::vector<EntityId> OverlapCircle(
        glm::vec2 center,
        float radius,
        std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    // Deduplicated entity ids overlapping a world-space oriented box.
    std::vector<EntityId> OverlapBox(
        glm::vec2 center,
        glm::vec2 halfExtents,
        float angleRadians = 0.0f,
        std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    // Moves a dynamic body to the entity's current world pose. Kinematic bodies follow the scene every step.
    void Teleport(Scene& scene, EntityId id);
    void Forget(EntityId id);

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

}  // namespace hyko

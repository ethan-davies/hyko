#pragma once

#include "hyko/EntityId.h"

#include <glm/vec2.hpp>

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
    };

    struct RayHit {
        bool hit = false;
        EntityId entity = kNullEntity;
        glm::vec2 point{0.0f, 0.0f};
        glm::vec2 normal{0.0f, 0.0f};
        float fraction = 1.0f;
    };

    PhysicsWorld();
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // Fixed 1/60 steps, at most five per call. Writes dynamic and kinematic poses back to the scene.
    // Contacts are the begin and end events from those steps. Also enqueues CollisionEvent when `events` is set.
    void Step(Scene& scene, float dt, EventBus* events);
    const std::vector<Touch>& Contacts() const;

    void SetVelocity(EntityId id, glm::vec2 velocity);
    glm::vec2 Velocity(EntityId id) const;
    void ApplyForce(EntityId id, glm::vec2 force);
    void ApplyImpulse(EntityId id, glm::vec2 impulse);
    void SetAngularVelocity(EntityId id, float radiansPerSecond);
    float AngularVelocity(EntityId id) const;
    void SetGravityScale(EntityId id, float scale);
    // Closest hit along `translation` (direction times distance), starting at `origin`.
    RayHit Raycast(glm::vec2 origin, glm::vec2 translation) const;
    // Moves a dynamic body to the entity's current world pose. Kinematic bodies follow the scene every step.
    void Teleport(const Scene& scene, EntityId id);
    void Forget(EntityId id);

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

}  // namespace hyko

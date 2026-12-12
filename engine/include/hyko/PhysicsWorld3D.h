#pragma once

#include "hyko/EntityId.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace hyko {

class EventBus;
class Scene;

// Jolt world for one play session. Not part of the scene, so a play snapshot stays a plain copy.
// One world unit is one meter. Gravity defaults to (0, -10, 0).
class PhysicsWorld3D {
public:
    struct Touch {
        EntityId a = kNullEntity;
        EntityId b = kNullEntity;
        bool enter = true;
        // Points from `a` toward `b` on enter.
        glm::vec3 normal{0.0f};
        glm::vec3 point{0.0f};
        bool isSensor = false;
    };

    struct RayHit {
        bool hit = false;
        EntityId entity = kNullEntity;
        glm::vec3 point{0.0f};
        glm::vec3 normal{0.0f};
        float fraction = 1.0f;
    };

    struct DebugRay {
        glm::vec3 origin{0.0f};
        glm::vec3 end{0.0f};
        bool hit = false;
        glm::vec3 hitPoint{0.0f};
    };

    PhysicsWorld3D();
    ~PhysicsWorld3D();

    PhysicsWorld3D(const PhysicsWorld3D&) = delete;
    PhysicsWorld3D& operator=(const PhysicsWorld3D&) = delete;

    static constexpr float kFixedDeltaTime = 1.0f / 60.0f;
    static constexpr int kMaxFixedSteps = 5;

    using FixedStepCallback = void (*)(void* user, float fixedDt);
    // Turns a scene mesh id into a file path. Empty paths fall back to the id itself.
    using AssetResolver = std::function<std::filesystem::path(std::string_view id)>;

    void SetAssetResolver(AssetResolver resolver);

    // Fixed steps, at most five per call. Writes dynamic poses and character controllers back to the scene.
    // `beforeStep` runs before each integration. The world is reconciled again afterward.
    void Step(
        Scene& scene,
        float dt,
        EventBus* events,
        FixedStepCallback beforeStep = nullptr,
        void* user = nullptr);
    const std::vector<Touch>& Contacts() const;
    const std::vector<DebugRay>& DebugRays() const;
    void ClearDebugRays();

    void SetGravity(glm::vec3 gravity);
    glm::vec3 Gravity() const;
    void SetFixedDeltaTime(float fixedDt);
    float FixedDeltaTime() const;
    // Remainder of the fixed step, 0 at a just-finished step and 1 just before the next one.
    float InterpolationAlpha() const;

    void SetVelocity(EntityId id, glm::vec3 velocity);
    glm::vec3 Velocity(EntityId id) const;
    void ApplyForce(EntityId id, glm::vec3 force);
    void ApplyImpulse(EntityId id, glm::vec3 impulse);
    void SetAngularVelocity(EntityId id, glm::vec3 radiansPerSecond);
    glm::vec3 AngularVelocity(EntityId id) const;
    void SetGravityScale(EntityId id, float scale);

    // Closest hit along `translation` (direction times distance), starting at `origin`.
    RayHit Raycast(glm::vec3 origin, glm::vec3 translation, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    std::vector<RayHit> RaycastAll(glm::vec3 origin, glm::vec3 translation, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    // Closest hit of a sphere swept along `translation`.
    RayHit SphereCast(
        glm::vec3 origin,
        float radius,
        glm::vec3 translation,
        std::uint32_t maskBits = 0xFFFFFFFFu) const;
    std::vector<EntityId> OverlapSphere(glm::vec3 center, float radius, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    std::vector<EntityId> OverlapBox(
        glm::vec3 center,
        glm::vec3 halfExtents,
        glm::quat rotation,
        std::uint32_t maskBits = 0xFFFFFFFFu) const;

    // Desired velocity for a character controller. Horizontal motion is taken from this vector.
    // A non-zero Y replaces the vertical speed for that step (a jump). Gravity is applied by the world.
    void SetCharacterVelocity(EntityId id, glm::vec3 velocity);
    bool CharacterGrounded(EntityId id) const;
    glm::vec3 CharacterGroundNormal(EntityId id) const;

    void Teleport(Scene& scene, EntityId id);
    void Forget(EntityId id);

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

}  // namespace hyko

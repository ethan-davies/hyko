#pragma once

#include "hyko/PhysicsWorld3D.h"

#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"
#include "hyko/Scene.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/GroupFilter.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <memory>
#include <mutex>

namespace hyko {

namespace Layers {
constexpr JPH::ObjectLayer kNonMoving = 0;
constexpr JPH::ObjectLayer kMoving = 1;
constexpr JPH::ObjectLayer kCount = 2;
}  // namespace Layers

namespace BroadPhaseLayers {
constexpr JPH::BroadPhaseLayer kNonMoving(0);
constexpr JPH::BroadPhaseLayer kMoving(1);
constexpr JPH::uint kCount = 2;
}  // namespace BroadPhaseLayers

class BroadPhaseLayerMap final : public JPH::BroadPhaseLayerInterface {
public:
    BroadPhaseLayerMap() {
        m_Map[Layers::kNonMoving] = BroadPhaseLayers::kNonMoving;
        m_Map[Layers::kMoving] = BroadPhaseLayers::kMoving;
    }

    JPH::uint GetNumBroadPhaseLayers() const override { return BroadPhaseLayers::kCount; }

    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return layer < Layers::kCount ? m_Map[layer] : BroadPhaseLayers::kNonMoving;
    }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer == BroadPhaseLayers::kMoving ? "Moving" : "NonMoving";
    }
#endif

private:
    JPH::BroadPhaseLayer m_Map[Layers::kCount]{};
};

class ObjectVsBroadPhaseFilter final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer layer1, JPH::BroadPhaseLayer layer2) const override {
        if (layer1 == Layers::kNonMoving) {
            return layer2 == BroadPhaseLayers::kMoving;
        }
        return true;
    }
};

class ObjectLayerPairFilter final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer layer1, JPH::ObjectLayer layer2) const override {
        if (layer1 == Layers::kNonMoving) {
            return layer2 == Layers::kMoving;
        }
        return true;
    }
};

class BitmaskGroupFilter final : public JPH::GroupFilter {
public:
    bool CanCollide(const JPH::CollisionGroup& first, const JPH::CollisionGroup& second) const override {
        const JPH::uint32 cat1 = first.GetGroupID();
        const JPH::uint32 mask1 = first.GetSubGroupID();
        const JPH::uint32 cat2 = second.GetGroupID();
        const JPH::uint32 mask2 = second.GetSubGroupID();
        return (cat1 & mask2) != 0 && (cat2 & mask1) != 0;
    }
};

class MaskBodyFilter final : public JPH::BodyFilter {
public:
    MaskBodyFilter(std::uint32_t mask, std::uint32_t category, JPH::BodyID ignore)
        : m_Mask(mask)
        , m_Category(category)
        , m_Ignore(ignore) {}

    bool ShouldCollide(const JPH::BodyID& id) const override { return id != m_Ignore; }

    bool ShouldCollideLocked(const JPH::Body& body) const override {
        const JPH::uint32 category = body.GetCollisionGroup().GetGroupID();
        const JPH::uint32 mask = body.GetCollisionGroup().GetSubGroupID();
        return (category & m_Mask) != 0 && (m_Category & mask) != 0;
    }

private:
    std::uint32_t m_Mask = PhysicsLayer3D::All;
    std::uint32_t m_Category = PhysicsLayer3D::All;
    JPH::BodyID m_Ignore;
};

struct JoltProcess {
    JoltProcess() {
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
    }

    ~JoltProcess() {
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
    }
};


inline JPH::Vec3 ToJolt(const glm::vec3& value) {
    return JPH::Vec3(value.x, value.y, value.z);
}

inline glm::vec3 FromJolt(JPH::Vec3Arg value) {
    return glm::vec3(value.GetX(), value.GetY(), value.GetZ());
}

inline JPH::RVec3 ToRVec(const glm::vec3& value) {
    return JPH::RVec3(value.x, value.y, value.z);
}

inline JPH::Quat ToJolt(const glm::quat& value) {
    glm::quat rotation = glm::normalize(value);
    if (!std::isfinite(rotation.w)) {
        rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
    return JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w);
}

inline glm::quat FromJolt(JPH::QuatArg value) {
    return glm::quat(value.GetW(), value.GetX(), value.GetY(), value.GetZ());
}

inline glm::vec3 AbsScale(glm::vec3 scale) {
    scale = glm::abs(scale);
    return glm::max(scale, glm::vec3(1.0e-4f));
}

inline bool NearlyEqual(const glm::vec3& a, const glm::vec3& b) {
    return glm::length(a - b) < 1.0e-4f;
}

inline JPH::uint32 BodyKey(JPH::BodyID id) {
    return id.GetIndexAndSequenceNumber();
}

struct BodyPairKey {
    JPH::uint32 a = 0;
    JPH::uint32 b = 0;

    friend bool operator==(const BodyPairKey&, const BodyPairKey&) = default;
};

struct BodyPairHash {
    std::size_t operator()(const BodyPairKey& key) const noexcept {
        return std::hash<JPH::uint32>{}(key.a) ^ (std::hash<JPH::uint32>{}(key.b) << 1);
    }
};

inline BodyPairKey MakePair(JPH::BodyID first, JPH::BodyID second) {
    BodyPairKey key{BodyKey(first), BodyKey(second)};
    if (key.b < key.a) {
        std::swap(key.a, key.b);
    }
    return key;
}

inline BodyType BodyKind(const Entity& entity, bool forceStatic) {
    if (forceStatic || !entity.rigidbody3D || entity.rigidbody3D->type == BodyType::Static) {
        return BodyType::Static;
    }
    return entity.rigidbody3D->type;
}

inline JPH::EMotionType MotionOf(BodyType type) {
    switch (type) {
    case BodyType::Kinematic:
        return JPH::EMotionType::Kinematic;
    case BodyType::Dynamic:
        return JPH::EMotionType::Dynamic;
    case BodyType::Static:
        break;
    }
    return JPH::EMotionType::Static;
}

inline JPH::ObjectLayer LayerOf(BodyType type) {
    return type == BodyType::Static ? Layers::kNonMoving : Layers::kMoving;
}

inline JPH::EAllowedDOFs AllowedDofs(const Rigidbody3DComponent* body) {
    JPH::EAllowedDOFs dofs = JPH::EAllowedDOFs::All;
    if (body == nullptr) {
        return dofs;
    }
    if (body->lockTranslationX) {
        dofs &= ~JPH::EAllowedDOFs::TranslationX;
    }
    if (body->lockTranslationY) {
        dofs &= ~JPH::EAllowedDOFs::TranslationY;
    }
    if (body->lockTranslationZ) {
        dofs &= ~JPH::EAllowedDOFs::TranslationZ;
    }
    if (body->lockRotationX) {
        dofs &= ~JPH::EAllowedDOFs::RotationX;
    }
    if (body->lockRotationY) {
        dofs &= ~JPH::EAllowedDOFs::RotationY;
    }
    if (body->lockRotationZ) {
        dofs &= ~JPH::EAllowedDOFs::RotationZ;
    }
    return dofs;
}

inline bool HasCollider3D(const Entity& entity) {
    return entity.boxCollider3D.has_value() || entity.sphereCollider3D.has_value() ||
        entity.capsuleCollider3D.has_value() || entity.convexHullCollider3D.has_value() ||
        entity.meshCollider3D.has_value();
}

struct ShapeBuild {
    JPH::RefConst<JPH::Shape> shape;
    float friction = 0.3f;
    float restitution = 0.0f;
    bool sensor = false;
    std::uint32_t category = PhysicsLayer3D::Default;
    std::uint32_t mask = PhysicsLayer3D::All;
    bool forceStatic = false;
    bool tookSurface = false;
};

inline void TakeSurface(
    ShapeBuild& build,
    float friction,
    float restitution,
    bool sensor,
    std::uint32_t category,
    std::uint32_t mask) {
    if (!build.tookSurface) {
        build.friction = friction;
        build.restitution = restitution;
        build.sensor = sensor;
        build.category = category;
        build.mask = mask;
        build.tookSurface = true;
        return;
    }
    build.sensor = build.sensor && sensor;
}

inline JPH::RefConst<JPH::Shape> WrapOffset(JPH::RefConst<JPH::Shape> shape, const glm::vec3& offset) {
    if (shape == nullptr || NearlyEqual(offset, glm::vec3(0.0f))) {
        return shape;
    }
    JPH::RotatedTranslatedShapeSettings settings(ToJolt(offset), JPH::Quat::sIdentity(), shape);
    const JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (result.HasError()) {
        Warn("Could not offset a 3D collider: {}", result.GetError().c_str());
        return shape;
    }
    return result.Get();
}

inline JPH::RefConst<JPH::Shape> FinishShape(JPH::StaticCompoundShapeSettings& compound, int parts, const glm::vec3& scale) {
    if (parts <= 0) {
        return nullptr;
    }
    const JPH::ShapeSettings::ShapeResult result = compound.Create();
    if (result.HasError()) {
        Warn("Could not build a 3D collider: {}", result.GetError().c_str());
        return nullptr;
    }
    JPH::RefConst<JPH::Shape> shape = result.Get();
    const glm::vec3 safe = AbsScale(scale);
    if (!NearlyEqual(safe, glm::vec3(1.0f))) {
        shape = new JPH::ScaledShape(shape, ToJolt(safe));
    }
    return shape;
}

std::shared_ptr<JoltProcess> AcquireJolt();

}  // namespace hyko

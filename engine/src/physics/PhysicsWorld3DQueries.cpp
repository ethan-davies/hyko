#include "hyko/PhysicsWorld3D.h"

#include "physics/PhysicsWorld3DImpl.h"

#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"
#include "hyko/Scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
void PhysicsWorld3D::SetVelocity(EntityId id, glm::vec3 velocity) {
    m_Impl->velocities[id] = velocity;
    if (Impl::Record* record = m_Impl->Find(id); record != nullptr && !record->body.IsInvalid()) {
        m_Impl->system.GetBodyInterface().SetLinearVelocity(record->body, ToJolt(velocity));
    }
}

glm::vec3 PhysicsWorld3D::Velocity(EntityId id) const {
    if (const auto pending = m_Impl->velocities.find(id); pending != m_Impl->velocities.end()) {
        return pending->second;
    }
    const Impl::Record* record = m_Impl->Find(id);
    if (record == nullptr || record->body.IsInvalid()) {
        return glm::vec3(0.0f);
    }
    return FromJolt(m_Impl->system.GetBodyInterface().GetLinearVelocity(record->body));
}

void PhysicsWorld3D::ApplyForce(EntityId id, glm::vec3 force) {
    if (Impl::Record* record = m_Impl->Find(id); record != nullptr && !record->body.IsInvalid()) {
        m_Impl->system.GetBodyInterface().AddForce(record->body, ToJolt(force));
        return;
    }
    m_Impl->forces[id] += force;
}

void PhysicsWorld3D::ApplyImpulse(EntityId id, glm::vec3 impulse) {
    if (Impl::Record* record = m_Impl->Find(id); record != nullptr && !record->body.IsInvalid()) {
        m_Impl->system.GetBodyInterface().AddImpulse(record->body, ToJolt(impulse));
        return;
    }
    m_Impl->impulses[id] += impulse;
}

void PhysicsWorld3D::SetAngularVelocity(EntityId id, glm::vec3 radiansPerSecond) {
    m_Impl->angularVelocities[id] = radiansPerSecond;
    if (Impl::Record* record = m_Impl->Find(id); record != nullptr && !record->body.IsInvalid()) {
        m_Impl->system.GetBodyInterface().SetAngularVelocity(record->body, ToJolt(radiansPerSecond));
    }
}

glm::vec3 PhysicsWorld3D::AngularVelocity(EntityId id) const {
    if (const auto pending = m_Impl->angularVelocities.find(id); pending != m_Impl->angularVelocities.end()) {
        return pending->second;
    }
    const Impl::Record* record = m_Impl->Find(id);
    if (record == nullptr || record->body.IsInvalid()) {
        return glm::vec3(0.0f);
    }
    return FromJolt(m_Impl->system.GetBodyInterface().GetAngularVelocity(record->body));
}

void PhysicsWorld3D::SetGravityScale(EntityId id, float scale) {
    if (Impl::Record* record = m_Impl->Find(id)) {
        if (record->rigid) {
            record->rigid->gravityScale = scale;
        }
        if (!record->body.IsInvalid()) {
            m_Impl->system.GetBodyInterface().SetGravityFactor(record->body, scale);
        }
    }
}

PhysicsWorld3D::RayHit PhysicsWorld3D::Raycast(glm::vec3 origin, glm::vec3 translation, std::uint32_t maskBits) const {
    JPH::RRayCast ray{ToRVec(origin), ToJolt(translation)};
    JPH::RayCastResult hit;
    hit.mFraction = 1.0f;
    MaskBodyFilter filter(maskBits, PhysicsLayer3D::All, JPH::BodyID());
    const bool found = m_Impl->system.GetNarrowPhaseQuery().CastRay(ray, hit, {}, {}, filter);
    if (!found) {
        if (m_Impl->debugRays.size() < 256) {
            m_Impl->debugRays.push_back(DebugRay{origin, origin + translation, false, origin + translation});
        }
        return {};
    }
    const RayHit out = m_Impl->MakeRayHit(hit, ray);
    if (m_Impl->debugRays.size() < 256) {
        m_Impl->debugRays.push_back(DebugRay{origin, origin + translation, out.hit, out.point});
    }
    return out;
}

const std::vector<PhysicsWorld3D::DebugRay>& PhysicsWorld3D::DebugRays() const {
    return m_Impl->debugRays;
}

void PhysicsWorld3D::ClearDebugRays() {
    m_Impl->debugRays.clear();
}

std::vector<PhysicsWorld3D::RayHit> PhysicsWorld3D::RaycastAll(
    glm::vec3 origin,
    glm::vec3 translation,
    std::uint32_t maskBits) const {
    JPH::RRayCast ray{ToRVec(origin), ToJolt(translation)};
    JPH::AllHitCollisionCollector<JPH::CastRayCollector> collector;
    JPH::RayCastSettings settings;
    MaskBodyFilter filter(maskBits, PhysicsLayer3D::All, JPH::BodyID());
    m_Impl->system.GetNarrowPhaseQuery().CastRay(ray, settings, collector, {}, {}, filter);
    collector.Sort();
    std::vector<RayHit> hits;
    hits.reserve(collector.mHits.size());
    for (const JPH::RayCastResult& hit : collector.mHits) {
        RayHit converted = m_Impl->MakeRayHit(hit, ray);
        if (converted.hit) {
            hits.push_back(converted);
        }
    }
    return hits;
}

PhysicsWorld3D::RayHit PhysicsWorld3D::SphereCast(
    glm::vec3 origin,
    float radius,
    glm::vec3 translation,
    std::uint32_t maskBits) const {
    JPH::SphereShape shape(std::max(radius, 1.0e-4f));
    const JPH::RShapeCast cast(
        &shape,
        JPH::Vec3::sReplicate(1.0f),
        JPH::RMat44::sTranslation(ToRVec(origin)),
        ToJolt(translation));
    JPH::ShapeCastSettings settings;
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
    MaskBodyFilter filter(maskBits, PhysicsLayer3D::All, JPH::BodyID());
    m_Impl->system.GetNarrowPhaseQuery().CastShape(cast, settings, ToRVec(origin), collector, {}, {}, filter);
    if (!collector.HadHit()) {
        return {};
    }
    return m_Impl->MakeShapeHit(collector.mHit, origin, translation);
}

std::vector<EntityId> PhysicsWorld3D::OverlapSphere(glm::vec3 center, float radius, std::uint32_t maskBits) const {
    JPH::SphereShape shape(std::max(radius, 1.0e-4f));
    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    MaskBodyFilter filter(maskBits, PhysicsLayer3D::All, JPH::BodyID());
    m_Impl->system.GetNarrowPhaseQuery().CollideShape(
        &shape,
        JPH::Vec3::sReplicate(1.0f),
        JPH::RMat44::sTranslation(ToRVec(center)),
        settings,
        ToRVec(center),
        collector,
        {},
        {},
        filter);
    std::vector<EntityId> ids;
    std::unordered_set<EntityId> seen;
    for (const JPH::CollideShapeResult& hit : collector.mHits) {
        JPH::BodyLockRead lock(m_Impl->system.GetBodyLockInterface(), hit.mBodyID2);
        if (!lock.Succeeded()) {
            continue;
        }
        const EntityId id = static_cast<EntityId>(lock.GetBody().GetUserData());
        if (id != kNullEntity && seen.insert(id).second) {
            ids.push_back(id);
        }
    }
    return ids;
}

std::vector<EntityId> PhysicsWorld3D::OverlapBox(
    glm::vec3 center,
    glm::vec3 halfExtents,
    glm::quat rotation,
    std::uint32_t maskBits) const {
    JPH::BoxShape shape(ToJolt(glm::max(halfExtents, glm::vec3(1.0e-4f))), 0.0f);
    const JPH::RMat44 transform = JPH::RMat44::sRotationTranslation(ToJolt(rotation), ToRVec(center));
    JPH::CollideShapeSettings settings;
    JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
    MaskBodyFilter filter(maskBits, PhysicsLayer3D::All, JPH::BodyID());
    m_Impl->system.GetNarrowPhaseQuery().CollideShape(
        &shape,
        JPH::Vec3::sReplicate(1.0f),
        transform,
        settings,
        ToRVec(center),
        collector,
        {},
        {},
        filter);
    std::vector<EntityId> ids;
    std::unordered_set<EntityId> seen;
    for (const JPH::CollideShapeResult& hit : collector.mHits) {
        JPH::BodyLockRead lock(m_Impl->system.GetBodyLockInterface(), hit.mBodyID2);
        if (!lock.Succeeded()) {
            continue;
        }
        const EntityId id = static_cast<EntityId>(lock.GetBody().GetUserData());
        if (id != kNullEntity && seen.insert(id).second) {
            ids.push_back(id);
        }
    }
    return ids;
}

void PhysicsWorld3D::SetCharacterVelocity(EntityId id, glm::vec3 velocity) {
    m_Impl->characterVelocities[id] = velocity;
}

bool PhysicsWorld3D::CharacterGrounded(EntityId id) const {
    const Impl::CharacterRecord* record = m_Impl->FindCharacter(id);
    return record != nullptr && record->grounded;
}

glm::vec3 PhysicsWorld3D::CharacterGroundNormal(EntityId id) const {
    const Impl::CharacterRecord* record = m_Impl->FindCharacter(id);
    if (record == nullptr) {
        return glm::vec3(0.0f, 1.0f, 0.0f);
    }
    return record->groundNormal;
}

void PhysicsWorld3D::Teleport(Scene& scene, EntityId id) {
    m_Impl->teleports.insert(id);
    if (Entity* entity = scene.Find(id); entity != nullptr && entity->transform) {
        ClearPoseSmoothing(*entity->transform);
    }
    if (Impl::Record* record = m_Impl->Find(id); record != nullptr && !record->body.IsInvalid()) {
        const Scene::WorldTransform pose = scene.GetWorldTransform(id);
        m_Impl->system.GetBodyInterface().SetPositionAndRotation(
            record->body,
            ToRVec(pose.position),
            ToJolt(pose.rotation),
            JPH::EActivation::Activate);
    }
    if (Impl::CharacterRecord* character = m_Impl->FindCharacter(id); character != nullptr && character->character != nullptr) {
        const Scene::WorldTransform pose = scene.GetWorldTransform(id);
        character->character->SetPosition(ToRVec(pose.position));
        character->character->SetRotation(ToJolt(pose.rotation));
    }
}

void PhysicsWorld3D::Forget(EntityId id) {
    if (Impl::Record* record = m_Impl->Find(id)) {
        m_Impl->DestroyBody(m_Impl->system.GetBodyInterface(), *record);
        m_Impl->records.erase(
            std::remove_if(m_Impl->records.begin(), m_Impl->records.end(), [&](const Impl::Record& item) {
                return item.id == id;
            }),
            m_Impl->records.end());
    }
    m_Impl->characters.erase(
        std::remove_if(m_Impl->characters.begin(), m_Impl->characters.end(), [&](const Impl::CharacterRecord& item) {
            return item.id == id;
        }),
        m_Impl->characters.end());
    for (Impl::JointRecord& joint : m_Impl->joints) {
        if (joint.id == id) {
            m_Impl->DestroyJoint(joint);
        }
    }
    std::erase_if(m_Impl->joints, [&](const Impl::JointRecord& joint) { return joint.constraint == nullptr || joint.id == id; });
    m_Impl->velocities.erase(id);
    m_Impl->forces.erase(id);
    m_Impl->impulses.erase(id);
    m_Impl->angularVelocities.erase(id);
    m_Impl->characterVelocities.erase(id);
    m_Impl->teleports.erase(id);
    m_Impl->meshWarnings.erase(id);
}
}  // namespace hyko

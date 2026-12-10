#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/Log.h"
#include "hyko/SceneSerializer.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Progress.h"
#include "hyko/ResourceManager.h"
#include "hyko/Sound.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace hyko {
void ScriptRuntime::Impl::Notify(EntityId self, EntityId other, bool enter) {
    struct Hit {
        void* object = nullptr;
        void (*fn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Hit> hits;
    for (const LiveInstance& instance : instances) {
        if (instance.entity != self || !instance.started || instance.object == nullptr || instance.record == nullptr ||
            !IsEntityActive(instance.entity)) {
            continue;
        }
        Hit hit;
        hit.object = instance.object;
        hit.fn = enter ? instance.record->onCollisionEnter : instance.record->onCollisionExit;
        hit.entity = instance.entity;
        hits.push_back(hit);
    }
    ++depth;
    for (const Hit& hit : hits) {
        if (hit.fn == nullptr || Pending(hit.entity)) {
            continue;
        }
        hit.fn(hit.object, &host, hit.entity, other);
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchCollisions() {
    if (services.scene == nullptr) {
        return;
    }
    const std::vector<Contact> contacts = services.scene->OverlapContacts();
    std::unordered_set<Pair, PairHash> current;
    current.reserve(contacts.size());
    for (const Contact& contact : contacts) {
        const Pair pair = MakePair(contact.a, contact.b);
        current.insert(pair);
        if (!overlaps.contains(pair)) {
            Notify(pair.a, pair.b, true);
            Notify(pair.b, pair.a, true);
        }
    }
    for (const Pair& pair : overlaps) {
        if (!current.contains(pair)) {
            Notify(pair.a, pair.b, false);
            Notify(pair.b, pair.a, false);
        }
    }
    overlaps = std::move(current);
}

void ScriptRuntime::Impl::NotifyPhysics2D(
    EntityId self,
    EntityId other,
    bool enter,
    const glm::vec2& normal,
    const glm::vec2& point,
    bool isSensor) {
    struct Hit {
        void* object = nullptr;
        void (*legacyFn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        void (*contactFn)(void*, HykoHost*, EntityId, const HykoContact2D*) = nullptr;
        void (*triggerFn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Hit> hits;
    for (const LiveInstance& instance : instances) {
        if (instance.entity != self || !instance.started || instance.object == nullptr || instance.record == nullptr ||
            !IsEntityActive(instance.entity)) {
            continue;
        }
        Hit hit;
        hit.object = instance.object;
        hit.legacyFn = enter ? instance.record->onCollisionEnter : instance.record->onCollisionExit;
        hit.contactFn = enter ? instance.record->onCollisionEnter2D : instance.record->onCollisionExit2D;
        if (isSensor) {
            hit.triggerFn = enter ? instance.record->onTriggerEnter2D : instance.record->onTriggerExit2D;
        }
        hit.entity = instance.entity;
        hits.push_back(hit);
    }
    HykoContact2D contact;
    contact.other = other;
    contact.nx = normal.x;
    contact.ny = normal.y;
    contact.px = point.x;
    contact.py = point.y;
    contact.isSensor = isSensor ? 1 : 0;

    ++depth;
    for (const Hit& hit : hits) {
        if (Pending(hit.entity)) {
            continue;
        }
        if (hit.legacyFn != nullptr) {
            hit.legacyFn(hit.object, &host, hit.entity, other);
        }
        if (hit.contactFn != nullptr && !Pending(hit.entity)) {
            hit.contactFn(hit.object, &host, hit.entity, &contact);
        }
        if (hit.triggerFn != nullptr && !Pending(hit.entity)) {
            hit.triggerFn(hit.object, &host, hit.entity, other);
        }
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchPhysicsContacts() {
    if (services.physics == nullptr) {
        return;
    }
    for (const PhysicsWorld::Touch& touch : services.physics->Contacts()) {
        NotifyPhysics2D(touch.a, touch.b, touch.enter, touch.normal, touch.point, touch.isSensor);
        NotifyPhysics2D(touch.b, touch.a, touch.enter, -touch.normal, touch.point, touch.isSensor);
    }
}

void ScriptRuntime::Impl::NotifyPhysics3D(
    EntityId self,
    EntityId other,
    bool enter,
    const glm::vec3& normal,
    const glm::vec3& point,
    bool isSensor) {
    struct Hit {
        void* object = nullptr;
        void (*contactFn)(void*, HykoHost*, EntityId, const HykoContact3D*) = nullptr;
        void (*triggerFn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Hit> hits;
    for (const LiveInstance& instance : instances) {
        if (instance.entity != self || !instance.started || instance.object == nullptr || instance.record == nullptr ||
            !IsEntityActive(instance.entity)) {
            continue;
        }
        Hit hit;
        hit.object = instance.object;
        if (isSensor) {
            hit.triggerFn = enter ? instance.record->onTriggerEnter3D : instance.record->onTriggerExit3D;
        } else {
            hit.contactFn = enter ? instance.record->onCollisionEnter3D : instance.record->onCollisionExit3D;
        }
        hit.entity = instance.entity;
        hits.push_back(hit);
    }
    HykoContact3D contact;
    contact.other = other;
    contact.nx = normal.x;
    contact.ny = normal.y;
    contact.nz = normal.z;
    contact.px = point.x;
    contact.py = point.y;
    contact.pz = point.z;
    contact.isSensor = isSensor ? 1 : 0;
    ++depth;
    for (const Hit& hit : hits) {
        if (Pending(hit.entity)) {
            continue;
        }
        if (hit.contactFn != nullptr) {
            hit.contactFn(hit.object, &host, hit.entity, &contact);
        }
        if (hit.triggerFn != nullptr && !Pending(hit.entity)) {
            hit.triggerFn(hit.object, &host, hit.entity, other);
        }
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchPhysics3DContacts() {
    if (services.physics3D == nullptr) {
        return;
    }
    for (const PhysicsWorld3D::Touch& touch : services.physics3D->Contacts()) {
        NotifyPhysics3D(touch.a, touch.b, touch.enter, touch.normal, touch.point, touch.isSensor);
        NotifyPhysics3D(touch.b, touch.a, touch.enter, -touch.normal, touch.point, touch.isSensor);
    }
}

void ScriptRuntime::Impl::TouchBodies(EntityId id) {
    if (services.scene == nullptr) {
        return;
    }
    if (services.physics != nullptr) {
        services.physics->Teleport(*services.scene, id);
    }
    if (services.physics3D != nullptr) {
        services.physics3D->Teleport(*services.scene, id);
    }
}

void WriteRayHit3D(const PhysicsWorld3D::RayHit& hit, HykoRayHit3D* out) {
    out->hit = hit.hit ? 1 : 0;
    out->entity = hit.entity;
    out->x = hit.point.x;
    out->y = hit.point.y;
    out->z = hit.point.z;
    out->nx = hit.normal.x;
    out->ny = hit.normal.y;
    out->nz = hit.normal.z;
    out->fraction = hit.fraction;
}

void ScriptRuntime::Impl::SetVelocity3D(EntityId id, const HykoVec3* value) {
    if (value == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->SetVelocity(id, glm::vec3(value->x, value->y, value->z));
}

int ScriptRuntime::Impl::GetVelocity3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const glm::vec3 velocity = services.physics3D->Velocity(id);
    out->x = velocity.x;
    out->y = velocity.y;
    out->z = velocity.z;
    return 1;
}

void ScriptRuntime::Impl::ApplyForce3D(EntityId id, const HykoVec3* force) {
    if (force == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->ApplyForce(id, glm::vec3(force->x, force->y, force->z));
}

void ScriptRuntime::Impl::ApplyImpulse3D(EntityId id, const HykoVec3* impulse) {
    if (impulse == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->ApplyImpulse(id, glm::vec3(impulse->x, impulse->y, impulse->z));
}

float ScriptRuntime::Impl::GetGravityScale3D(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->rigidbody3D ? entity->rigidbody3D->gravityScale : 0.0f;
}

void ScriptRuntime::Impl::SetGravityScale3D(EntityId id, float scale) {
    if (services.scene != nullptr) {
        Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->rigidbody3D) {
            entity->rigidbody3D->gravityScale = scale;
        }
    }
    if (services.physics3D != nullptr) {
        services.physics3D->SetGravityScale(id, scale);
    }
}

int ScriptRuntime::Impl::GetAngularVelocity3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const glm::vec3 omega = services.physics3D->AngularVelocity(id);
    out->x = omega.x;
    out->y = omega.y;
    out->z = omega.z;
    return 1;
}

void ScriptRuntime::Impl::SetAngularVelocity3D(EntityId id, const HykoVec3* omega) {
    if (omega == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->SetAngularVelocity(id, glm::vec3(omega->x, omega->y, omega->z));
}

void ScriptRuntime::Impl::Raycast3D(
    const HykoVec3* origin,
    const HykoVec3* translation,
    std::uint32_t maskBits,
    HykoRayHit3D* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics3D == nullptr) {
        return;
    }
    const PhysicsWorld3D::RayHit hit = services.physics3D->Raycast(
        glm::vec3(origin->x, origin->y, origin->z),
        glm::vec3(translation->x, translation->y, translation->z),
        maskBits);
    WriteRayHit3D(hit, out);
}

int ScriptRuntime::Impl::RaycastAll3D(
    const HykoVec3* origin,
    const HykoVec3* translation,
    std::uint32_t maskBits,
    HykoRayHit3D* out,
    int capacity) const {
    if (origin == nullptr || translation == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const std::vector<PhysicsWorld3D::RayHit> hits = services.physics3D->RaycastAll(
        glm::vec3(origin->x, origin->y, origin->z),
        glm::vec3(translation->x, translation->y, translation->z),
        maskBits);
    const int total = static_cast<int>(hits.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int index = 0; index < count; ++index) {
        WriteRayHit3D(hits[static_cast<std::size_t>(index)], &out[index]);
    }
    return count;
}

void ScriptRuntime::Impl::SphereCast3D(
    const HykoVec3* origin,
    float radius,
    const HykoVec3* translation,
    std::uint32_t maskBits,
    HykoRayHit3D* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics3D == nullptr) {
        return;
    }
    const PhysicsWorld3D::RayHit hit = services.physics3D->SphereCast(
        glm::vec3(origin->x, origin->y, origin->z),
        radius,
        glm::vec3(translation->x, translation->y, translation->z),
        maskBits);
    WriteRayHit3D(hit, out);
}

int ScriptRuntime::Impl::OverlapSphere3D(
    const HykoVec3* center,
    float radius,
    std::uint32_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const std::vector<EntityId> entities = services.physics3D->OverlapSphere(
        glm::vec3(center->x, center->y, center->z),
        radius,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int index = 0; index < count; ++index) {
        out[index] = entities[static_cast<std::size_t>(index)];
    }
    return count;
}

int ScriptRuntime::Impl::OverlapBox3D(
    const HykoVec3* center,
    const HykoVec3* halfExtents,
    const HykoQuat* rotation,
    std::uint32_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || halfExtents == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    glm::quat quat(1.0f, 0.0f, 0.0f, 0.0f);
    if (rotation != nullptr) {
        quat = glm::quat(rotation->w, rotation->x, rotation->y, rotation->z);
    }
    const std::vector<EntityId> entities = services.physics3D->OverlapBox(
        glm::vec3(center->x, center->y, center->z),
        glm::vec3(halfExtents->x, halfExtents->y, halfExtents->z),
        quat,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int index = 0; index < count; ++index) {
        out[index] = entities[static_cast<std::size_t>(index)];
    }
    return count;
}

void ScriptRuntime::Impl::SetGravity3D(const HykoVec3* gravity) {
    if (gravity == nullptr) {
        return;
    }
    const glm::vec3 value(gravity->x, gravity->y, gravity->z);
    if (services.scene != nullptr) {
        Physics3DSettings settings = services.scene->Physics3D();
        settings.gravity = value;
        services.scene->SetPhysics3D(settings);
    }
    if (services.physics3D != nullptr) {
        services.physics3D->SetGravity(value);
    }
}

int ScriptRuntime::Impl::GetGravity3D(HykoVec3* out) const {
    if (out == nullptr) {
        return 0;
    }
    glm::vec3 gravity(0.0f, -10.0f, 0.0f);
    if (services.physics3D != nullptr) {
        gravity = services.physics3D->Gravity();
    } else if (services.scene != nullptr) {
        gravity = services.scene->Physics3D().gravity;
    }
    out->x = gravity.x;
    out->y = gravity.y;
    out->z = gravity.z;
    return 1;
}

void ScriptRuntime::Impl::SetCharacterVelocity3D(EntityId id, const HykoVec3* velocity) {
    if (velocity == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->SetCharacterVelocity(id, glm::vec3(velocity->x, velocity->y, velocity->z));
}

int ScriptRuntime::Impl::CharacterGrounded3D(EntityId id) const {
    if (services.physics3D == nullptr) {
        return 0;
    }
    return services.physics3D->CharacterGrounded(id) ? 1 : 0;
}

int ScriptRuntime::Impl::CharacterGroundNormal3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const glm::vec3 normal = services.physics3D->CharacterGroundNormal(id);
    out->x = normal.x;
    out->y = normal.y;
    out->z = normal.z;
    return 1;
}


void ScriptRuntime::Impl::SetVelocity(EntityId id, const HykoVec2* value) {
    if (value == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->SetVelocity(id, glm::vec2(value->x, value->y));
}

int ScriptRuntime::Impl::GetVelocity(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.physics == nullptr) {
        return 0;
    }
    const glm::vec2 velocity = services.physics->Velocity(id);
    out->x = velocity.x;
    out->y = velocity.y;
    return 1;
}

void ScriptRuntime::Impl::Raycast(const HykoVec2* origin, const HykoVec2* translation, HykoRayHit* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics == nullptr) {
        return;
    }
    const PhysicsWorld::RayHit hit = services.physics->Raycast(
        glm::vec2(origin->x, origin->y),
        glm::vec2(translation->x, translation->y));
    out->hit = hit.hit ? 1 : 0;
    out->entity = hit.entity;
    out->x = hit.point.x;
    out->y = hit.point.y;
    out->nx = hit.normal.x;
    out->ny = hit.normal.y;
    out->fraction = hit.fraction;
}

void ScriptRuntime::Impl::SetGravity2D(const HykoVec2* gravity) {
    if (gravity == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->SetGravity(glm::vec2(gravity->x, gravity->y));
}


int ScriptRuntime::Impl::GetGravity2D(HykoVec2* out) const {
    if (out == nullptr || services.physics == nullptr) {
        return 0;
    }
    const glm::vec2 g = services.physics->Gravity();
    out->x = g.x;
    out->y = g.y;
    return 1;
}

void ScriptRuntime::Impl::RaycastMasked2D(
    const HykoVec2* origin,
    const HykoVec2* translation,
    std::uint64_t maskBits,
    HykoRayHit* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics == nullptr) {
        return;
    }
    const PhysicsWorld::RayHit hit = services.physics->Raycast(
        glm::vec2(origin->x, origin->y),
        glm::vec2(translation->x, translation->y),
        maskBits);
    out->hit = hit.hit ? 1 : 0;
    out->entity = hit.entity;
    out->x = hit.point.x;
    out->y = hit.point.y;
    out->nx = hit.normal.x;
    out->ny = hit.normal.y;
    out->fraction = hit.fraction;
}

int ScriptRuntime::Impl::RaycastAll2D(
    const HykoVec2* origin,
    const HykoVec2* translation,
    std::uint64_t maskBits,
    HykoRayHit* out,
    int capacity) const {
    if (origin == nullptr || translation == nullptr || services.physics == nullptr) {
        return 0;
    }
    const std::vector<PhysicsWorld::RayHit> hits = services.physics->RaycastAll(
        glm::vec2(origin->x, origin->y),
        glm::vec2(translation->x, translation->y),
        maskBits);
    const int total = static_cast<int>(hits.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int i = 0; i < count; ++i) {
        const PhysicsWorld::RayHit& hit = hits[static_cast<std::size_t>(i)];
        out[i].hit = hit.hit ? 1 : 0;
        out[i].entity = hit.entity;
        out[i].x = hit.point.x;
        out[i].y = hit.point.y;
        out[i].nx = hit.normal.x;
        out[i].ny = hit.normal.y;
        out[i].fraction = hit.fraction;
    }
    return count;
}

int ScriptRuntime::Impl::OverlapCircle2D(
    const HykoVec2* center,
    float radius,
    std::uint64_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || services.physics == nullptr) {
        return 0;
    }
    const std::vector<EntityId> entities = services.physics->OverlapCircle(
        glm::vec2(center->x, center->y),
        radius,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int i = 0; i < count; ++i) {
        out[i] = entities[static_cast<std::size_t>(i)];
    }
    return count;
}

int ScriptRuntime::Impl::OverlapBox2D(
    const HykoVec2* center,
    const HykoVec2* halfExtents,
    float angleRadians,
    std::uint64_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || halfExtents == nullptr || services.physics == nullptr) {
        return 0;
    }
    const std::vector<EntityId> entities = services.physics->OverlapBox(
        glm::vec2(center->x, center->y),
        glm::vec2(halfExtents->x, halfExtents->y),
        angleRadians,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int i = 0; i < count; ++i) {
        out[i] = entities[static_cast<std::size_t>(i)];
    }
    return count;
}


void ScriptRuntime::Impl::ApplyForce(EntityId id, const HykoVec2* force) {
    if (force == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->ApplyForce(id, glm::vec2(force->x, force->y));
}

void ScriptRuntime::Impl::ApplyImpulse(EntityId id, const HykoVec2* impulse) {
    if (impulse == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->ApplyImpulse(id, glm::vec2(impulse->x, impulse->y));
}

float ScriptRuntime::Impl::GetGravityScale(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->rigidbody ? entity->rigidbody->gravityScale : 0.0f;
}

void ScriptRuntime::Impl::SetGravityScale(EntityId id, float scale) {
    if (services.scene != nullptr) {
        Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->rigidbody) {
            entity->rigidbody->gravityScale = scale;
        }
    }
    if (services.physics != nullptr) {
        services.physics->SetGravityScale(id, scale);
    }
}

float ScriptRuntime::Impl::GetAngularVelocity(EntityId id) const {
    if (services.physics == nullptr) {
        return 0.0f;
    }
    return services.physics->AngularVelocity(id);
}

void ScriptRuntime::Impl::SetAngularVelocity(EntityId id, float omega) {
    if (services.physics == nullptr) {
        return;
    }
    services.physics->SetAngularVelocity(id, omega);
}
}  // namespace hyko

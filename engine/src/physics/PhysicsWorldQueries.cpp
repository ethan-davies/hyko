#include "hyko/PhysicsWorld.h"

#include "physics/PhysicsWorldImpl.h"

#include "hyko/Events.h"
#include "hyko/EventBus.h"
#include "hyko/Scene.h"

#include <box2d/box2d.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
void PhysicsWorld::SetGravity(glm::vec2 gravity) {
    m_Impl->gravity = gravity;
    if (b2World_IsValid(m_Impl->world)) {
        b2World_SetGravity(m_Impl->world, b2Vec2{gravity.x, gravity.y});
        for (const Impl::Record& record : m_Impl->records) {
            if (record.type == BodyType::Dynamic && b2Body_IsValid(record.body)) {
                b2Body_SetAwake(record.body, true);
            }
        }
    }
}

glm::vec2 PhysicsWorld::Gravity() const {
    return m_Impl->gravity;
}

void PhysicsWorld::SetFixedDeltaTime(float fixedDt) {
    m_Impl->fixedDeltaTime = std::clamp(fixedDt, 1.0f / 240.0f, 0.1f);
}

float PhysicsWorld::FixedDeltaTime() const {
    return m_Impl->fixedDeltaTime;
}

const std::vector<PhysicsWorld::Touch>& PhysicsWorld::Contacts() const {
    return m_Impl->contacts;
}

void PhysicsWorld::SetVelocity(EntityId id, glm::vec2 velocity) {
    m_Impl->velocities[id] = velocity;
    Impl::Record* record = m_Impl->Find(id);
    if (record != nullptr && b2Body_IsValid(record->body)) {
        b2Body_SetLinearVelocity(record->body, b2Vec2{velocity.x, velocity.y});
    }
}

glm::vec2 PhysicsWorld::Velocity(EntityId id) const {
    const auto pending = m_Impl->velocities.find(id);
    if (pending != m_Impl->velocities.end()) {
        return pending->second;
    }
    const Impl::Record* record = m_Impl->Find(id);
    if (record == nullptr || !b2Body_IsValid(record->body)) {
        return glm::vec2(0.0f);
    }
    const b2Vec2 velocity = b2Body_GetLinearVelocity(record->body);
    return glm::vec2(velocity.x, velocity.y);
}

void PhysicsWorld::ApplyForce(EntityId id, glm::vec2 force) {
    Impl::Record* record = m_Impl->Find(id);
    if (record != nullptr && b2Body_IsValid(record->body)) {
        b2Body_ApplyForceToCenter(record->body, b2Vec2{force.x, force.y}, true);
        return;
    }
    m_Impl->forces[id] += force;
}

void PhysicsWorld::ApplyImpulse(EntityId id, glm::vec2 impulse) {
    Impl::Record* record = m_Impl->Find(id);
    if (record != nullptr && b2Body_IsValid(record->body)) {
        b2Body_ApplyLinearImpulseToCenter(record->body, b2Vec2{impulse.x, impulse.y}, true);
        return;
    }
    m_Impl->impulses[id] += impulse;
}

void PhysicsWorld::SetAngularVelocity(EntityId id, float radiansPerSecond) {
    m_Impl->angularVelocities[id] = radiansPerSecond;
    Impl::Record* record = m_Impl->Find(id);
    if (record != nullptr && b2Body_IsValid(record->body)) {
        b2Body_SetAngularVelocity(record->body, radiansPerSecond);
    }
}

float PhysicsWorld::AngularVelocity(EntityId id) const {
    const auto pending = m_Impl->angularVelocities.find(id);
    if (pending != m_Impl->angularVelocities.end()) {
        return pending->second;
    }
    const Impl::Record* record = m_Impl->Find(id);
    if (record == nullptr || !b2Body_IsValid(record->body)) {
        return 0.0f;
    }
    return b2Body_GetAngularVelocity(record->body);
}

void PhysicsWorld::SetGravityScale(EntityId id, float scale) {
    Impl::Record* record = m_Impl->Find(id);
    if (record != nullptr && b2Body_IsValid(record->body)) {
        record->gravityScale = scale;
        b2Body_SetGravityScale(record->body, scale);
    }
}

PhysicsWorld::RayHit PhysicsWorld::Raycast(
    glm::vec2 origin,
    glm::vec2 translation,
    std::uint64_t maskBits) const {
    RayHit hit;
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = 0xFFFFFFFFFFFFFFFFULL;
    filter.maskBits = maskBits;
    const b2RayResult result = b2World_CastRayClosest(
        m_Impl->world,
        b2Vec2{origin.x, origin.y},
        b2Vec2{translation.x, translation.y},
        filter);
    if (!result.hit) {
        if (m_Impl->debugRays.size() < 256) {
            m_Impl->debugRays.push_back(DebugRay{origin, origin + translation, false, origin + translation});
        }
        return hit;
    }
    hit.hit = true;
    hit.entity = m_Impl->ShapeEntity(result.shapeId);
    hit.point = glm::vec2(result.point.x, result.point.y);
    hit.normal = glm::vec2(result.normal.x, result.normal.y);
    hit.fraction = result.fraction;
    if (m_Impl->debugRays.size() < 256) {
        m_Impl->debugRays.push_back(DebugRay{origin, origin + translation, true, hit.point});
    }
    return hit;
}

const std::vector<PhysicsWorld::DebugRay>& PhysicsWorld::DebugRays() const {
    return m_Impl->debugRays;
}

void PhysicsWorld::ClearDebugRays() {
    m_Impl->debugRays.clear();
}

std::vector<PhysicsWorld::RayHit> PhysicsWorld::RaycastAll(
    glm::vec2 origin,
    glm::vec2 translation,
    std::uint64_t maskBits) const {
    struct CastContext {
        const Impl* impl = nullptr;
        std::vector<RayHit> hits;
    };
    CastContext ctx{m_Impl.get(), {}};
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = 0xFFFFFFFFFFFFFFFFULL;
    filter.maskBits = maskBits;
    b2World_CastRay(
        m_Impl->world,
        b2Vec2{origin.x, origin.y},
        b2Vec2{translation.x, translation.y},
        filter,
        [](b2ShapeId shapeId, b2Vec2 point, b2Vec2 normal, float fraction, void* context) -> float {
            auto* c = static_cast<CastContext*>(context);
            RayHit hit;
            hit.hit = true;
            hit.entity = c->impl->ShapeEntity(shapeId);
            hit.point = glm::vec2(point.x, point.y);
            hit.normal = glm::vec2(normal.x, normal.y);
            hit.fraction = fraction;
            c->hits.push_back(hit);
            return 1.0f;
        },
        &ctx);
    std::sort(ctx.hits.begin(), ctx.hits.end(), [](const RayHit& a, const RayHit& b) {
        return a.fraction < b.fraction;
    });
    return ctx.hits;
}

std::vector<EntityId> PhysicsWorld::OverlapCircle(
    glm::vec2 center,
    float radius,
    std::uint64_t maskBits) const {
    struct OverlapContext {
        const Impl* impl = nullptr;
        std::vector<EntityId> entities;
    };
    OverlapContext ctx{m_Impl.get(), {}};
    const b2Vec2 pt{center.x, center.y};
    const b2ShapeProxy proxy = b2MakeProxy(&pt, 1, std::max(radius, 0.001f));
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = 0xFFFFFFFFFFFFFFFFULL;
    filter.maskBits = maskBits;
    b2World_OverlapShape(
        m_Impl->world,
        &proxy,
        filter,
        [](b2ShapeId shapeId, void* context) -> bool {
            auto* c = static_cast<OverlapContext*>(context);
            const EntityId id = c->impl->ShapeEntity(shapeId);
            if (id != kNullEntity &&
                std::find(c->entities.begin(), c->entities.end(), id) == c->entities.end()) {
                c->entities.push_back(id);
            }
            return true;
        },
        &ctx);
    return ctx.entities;
}

std::vector<EntityId> PhysicsWorld::OverlapBox(
    glm::vec2 center,
    glm::vec2 halfExtents,
    float angleRadians,
    std::uint64_t maskBits) const {
    struct OverlapContext {
        const Impl* impl = nullptr;
        std::vector<EntityId> entities;
    };
    OverlapContext ctx{m_Impl.get(), {}};
    const float hx = std::max(std::abs(halfExtents.x), 0.001f);
    const float hy = std::max(std::abs(halfExtents.y), 0.001f);
    const glm::vec2 local[4] = {
        {-hx, -hy},
        {hx, -hy},
        {hx, hy},
        {-hx, hy},
    };
    b2Vec2 worldPts[4];
    for (int i = 0; i < 4; ++i) {
        const glm::vec2 r = Rotate(local[i], angleRadians) + center;
        worldPts[i] = b2Vec2{r.x, r.y};
    }
    const b2ShapeProxy proxy = b2MakeProxy(worldPts, 4, 0.0f);
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = 0xFFFFFFFFFFFFFFFFULL;
    filter.maskBits = maskBits;
    b2World_OverlapShape(
        m_Impl->world,
        &proxy,
        filter,
        [](b2ShapeId shapeId, void* context) -> bool {
            auto* c = static_cast<OverlapContext*>(context);
            const EntityId id = c->impl->ShapeEntity(shapeId);
            if (id != kNullEntity &&
                std::find(c->entities.begin(), c->entities.end(), id) == c->entities.end()) {
                c->entities.push_back(id);
            }
            return true;
        },
        &ctx);
    return ctx.entities;
}

void PhysicsWorld::Teleport(Scene& scene, EntityId id) {
    m_Impl->teleports.insert(id);
    if (Entity* entity = scene.Find(id); entity != nullptr && entity->transform) {
        ClearPoseSmoothing(*entity->transform);
    }
    Impl::Record* record = m_Impl->Find(id);
    if (record == nullptr || !b2Body_IsValid(record->body) || scene.Find(id) == nullptr) {
        return;
    }
    const Scene::WorldTransform pose = scene.GetWorldTransform(id);
    b2Body_SetTransform(record->body, b2Vec2{pose.position.x, pose.position.y}, b2MakeRot(pose.ZRadians()));
    b2Body_SetAwake(record->body, true);
}

void PhysicsWorld::Forget(EntityId id) {
    m_Impl->velocities.erase(id);
    m_Impl->forces.erase(id);
    m_Impl->impulses.erase(id);
    m_Impl->angularVelocities.erase(id);
    m_Impl->teleports.erase(id);
    Impl::Record* record = m_Impl->Find(id);
    if (record == nullptr) {
        return;
    }
    m_Impl->DestroyRecord(*record);
    std::erase_if(m_Impl->records, [&](const Impl::Record& item) { return item.id == id; });
    std::erase_if(m_Impl->joints, [&](const Impl::JointRecord& item) {
        return item.id == id || !b2Joint_IsValid(item.joint);
    });
}
}  // namespace hyko

#include "hyko/PhysicsWorld.h"

#include "hyko/Events.h"
#include "hyko/EventBus.h"
#include "hyko/Scene.h"

#include <box2d/box2d.h>

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
namespace {

constexpr int kSubSteps = 4;

glm::vec2 Rotate(const glm::vec2& value, float radians) {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    return glm::vec2(c * value.x - s * value.y, s * value.x + c * value.y);
}

void* Pack(EntityId id) {
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(id));
}

EntityId Unpack(void* value) {
    return static_cast<EntityId>(reinterpret_cast<std::uintptr_t>(value));
}

b2BodyType ToBox(BodyType type) {
    switch (type) {
    case BodyType::Kinematic:
        return b2_kinematicBody;
    case BodyType::Dynamic:
        return b2_dynamicBody;
    case BodyType::Static:
        break;
    }
    return b2_staticBody;
}

BodyType BodyKind(const Entity& entity) {
    if (!entity.rigidbody || entity.rigidbody->type == BodyType::Static) {
        return BodyType::Static;
    }
    return entity.rigidbody->type;
}

float AngleOf(b2Rot rotation) {
    return b2Rot_GetAngle(rotation);
}

}  // namespace

struct PhysicsWorld::Impl {
    struct Record {
        EntityId id = kNullEntity;
        b2BodyId body = b2_nullBodyId;
        b2ShapeId shape = b2_nullShapeId;
        BodyType type = BodyType::Static;
        bool oneWay = false;
        bool sensor = false;
        glm::vec2 offset{0.0f, 0.0f};
        glm::vec2 half{0.5f, 0.5f};
        glm::vec2 scale{1.0f, 1.0f};
        float friction = 0.3f;
        float restitution = 0.0f;
        float density = 1.0f;
        float gravityScale = 1.0f;
        float linearDamping = 0.0f;
        bool fixedRotation = false;
    };

    b2WorldId world = b2_nullWorldId;
    std::vector<Record> records;
    std::vector<Touch> contacts;
    std::unordered_map<EntityId, glm::vec2> velocities;
    std::unordered_map<EntityId, glm::vec2> forces;
    std::unordered_map<EntityId, glm::vec2> impulses;
    std::unordered_map<EntityId, float> angularVelocities;
    std::unordered_set<EntityId> teleports;
    float accumulator = 0.0f;

    Impl() {
        b2WorldDef def = b2DefaultWorldDef();
        def.gravity = b2Vec2{0.0f, -10.0f};
        world = b2CreateWorld(&def);
        b2World_SetPreSolveCallback(world, &Impl::PreSolve, this);
    }

    ~Impl() {
        if (b2World_IsValid(world)) {
            b2DestroyWorld(world);
            world = b2_nullWorldId;
        }
    }

    Record* Find(EntityId id) {
        for (Record& record : records) {
            if (record.id == id) {
                return &record;
            }
        }
        return nullptr;
    }

    const Record* Find(EntityId id) const {
        for (const Record& record : records) {
            if (record.id == id) {
                return &record;
            }
        }
        return nullptr;
    }

    void DestroyRecord(Record& record) {
        if (b2Body_IsValid(record.body)) {
            b2DestroyBody(record.body);
        }
        record.body = b2_nullBodyId;
        record.shape = b2_nullShapeId;
    }

    bool SameShape(const Record& record, const Entity& entity, const Scene::WorldTransform& pose) const {
        const BoxColliderComponent& box = *entity.collider;
        const BodyType type = BodyKind(entity);
        const float gravity = entity.rigidbody ? entity.rigidbody->gravityScale : 1.0f;
        const float damping = entity.rigidbody ? entity.rigidbody->linearDamping : 0.0f;
        const bool fixed = entity.rigidbody.has_value() && entity.rigidbody->fixedRotation;
        return record.type == type && record.oneWay == box.oneWay && record.sensor == box.sensor &&
            record.offset == box.offset && record.half == box.halfExtents &&
            record.scale == glm::vec2(pose.scale.x, pose.scale.y) &&
            record.friction == box.friction && record.restitution == box.restitution && record.density == box.density &&
            record.gravityScale == gravity && record.linearDamping == damping && record.fixedRotation == fixed;
    }

    void CreateRecord(Scene& scene, const Entity& entity) {
        const Scene::WorldTransform pose = scene.GetWorldTransform(entity.id);
        const BoxColliderComponent& box = *entity.collider;
        const BodyType type = BodyKind(entity);

        b2BodyDef bodyDef = b2DefaultBodyDef();
        bodyDef.type = ToBox(type);
        bodyDef.position = b2Vec2{pose.position.x, pose.position.y};
        bodyDef.rotation = b2MakeRot(pose.ZRadians());
        bodyDef.gravityScale = entity.rigidbody ? entity.rigidbody->gravityScale : 1.0f;
        bodyDef.linearDamping = entity.rigidbody ? entity.rigidbody->linearDamping : 0.0f;
        bodyDef.fixedRotation = entity.rigidbody.has_value() && entity.rigidbody->fixedRotation;
        bodyDef.isBullet = type == BodyType::Dynamic;
        bodyDef.userData = Pack(entity.id);
        const auto pending = velocities.find(entity.id);
        if (pending != velocities.end()) {
            bodyDef.linearVelocity = b2Vec2{pending->second.x, pending->second.y};
        }

        Record record;
        record.id = entity.id;
        record.body = b2CreateBody(world, &bodyDef);
        record.type = type;
        record.oneWay = box.oneWay;
        record.sensor = box.sensor;
        record.offset = box.offset;
        record.half = box.halfExtents;
        record.scale = glm::vec2(pose.scale.x, pose.scale.y);
        record.friction = box.friction;
        record.restitution = box.restitution;
        record.density = std::max(box.density, 0.0f);
        record.gravityScale = bodyDef.gravityScale;
        record.linearDamping = bodyDef.linearDamping;
        record.fixedRotation = bodyDef.fixedRotation;

        b2ShapeDef shapeDef = b2DefaultShapeDef();
        shapeDef.userData = Pack(entity.id);
        shapeDef.density = type == BodyType::Dynamic ? std::max(record.density, 0.001f) : record.density;
        shapeDef.material.friction = record.friction;
        shapeDef.material.restitution = record.restitution;
        shapeDef.isSensor = record.sensor;
        shapeDef.enableSensorEvents = record.sensor;
        shapeDef.enableContactEvents = !record.sensor && type != BodyType::Static;
        shapeDef.enablePreSolveEvents = !record.sensor && type == BodyType::Dynamic;

        const glm::vec2 center(pose.scale.x * box.offset.x, pose.scale.y * box.offset.y);
        const float halfX = std::max(std::abs(pose.scale.x * box.halfExtents.x), 0.01f);
        const float halfY = std::max(std::abs(pose.scale.y * box.halfExtents.y), 0.01f);
        const b2Polygon polygon = b2MakeOffsetBox(halfX, halfY, b2Vec2{center.x, center.y}, b2MakeRot(0.0f));
        record.shape = b2CreatePolygonShape(record.body, &shapeDef, &polygon);
        records.push_back(record);
    }

    void SyncRecord(Scene& scene, Record& record) {
        const Entity* entity = scene.Find(record.id);
        if (entity == nullptr || !entity->collider || !entity->transform) {
            return;
        }
        const Scene::WorldTransform pose = scene.GetWorldTransform(record.id);
        const bool kinematic = record.type == BodyType::Kinematic;
        const bool teleported = teleports.contains(record.id);
        if (kinematic || teleported) {
            b2Body_SetTransform(record.body, b2Vec2{pose.position.x, pose.position.y}, b2MakeRot(pose.ZRadians()));
        }
        const auto pending = velocities.find(record.id);
        if (pending != velocities.end()) {
            b2Body_SetLinearVelocity(record.body, b2Vec2{pending->second.x, pending->second.y});
        }
        const auto pendingAngular = angularVelocities.find(record.id);
        if (pendingAngular != angularVelocities.end()) {
            b2Body_SetAngularVelocity(record.body, pendingAngular->second);
        }
        const auto pendingImpulse = impulses.find(record.id);
        if (pendingImpulse != impulses.end()) {
            b2Body_ApplyLinearImpulseToCenter(record.body, b2Vec2{pendingImpulse->second.x, pendingImpulse->second.y}, true);
        }
        const auto pendingForce = forces.find(record.id);
        if (pendingForce != forces.end()) {
            b2Body_ApplyForceToCenter(record.body, b2Vec2{pendingForce->second.x, pendingForce->second.y}, true);
        }
    }

    void Reconcile(Scene& scene) {
        std::unordered_set<EntityId> live;
        for (const Entity& entity : scene.Entities()) {
            if (!entity.collider || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            live.insert(entity.id);
            Record* record = Find(entity.id);
            if (record != nullptr && !SameShape(*record, entity, scene.GetWorldTransform(entity.id))) {
                const auto pending = velocities.find(entity.id);
                glm::vec2 kept{0.0f, 0.0f};
                bool hadVelocity = false;
                if (b2Body_IsValid(record->body)) {
                    const b2Vec2 velocity = b2Body_GetLinearVelocity(record->body);
                    kept = glm::vec2(velocity.x, velocity.y);
                    hadVelocity = true;
                }
                DestroyRecord(*record);
                records.erase(std::remove_if(records.begin(), records.end(), [&](const Record& item) {
                    return item.id == entity.id;
                }), records.end());
                if (hadVelocity && !velocities.contains(entity.id)) {
                    velocities.emplace(entity.id, kept);
                }
                (void)pending;
                record = nullptr;
            }
            if (record == nullptr) {
                CreateRecord(scene, entity);
            }
        }

        for (Record& record : records) {
            if (!live.contains(record.id)) {
                DestroyRecord(record);
            }
        }
        std::erase_if(records, [&](const Record& record) { return !live.contains(record.id); });

        for (Record& record : records) {
            SyncRecord(scene, record);
        }
        velocities.clear();
        forces.clear();
        impulses.clear();
        angularVelocities.clear();
        teleports.clear();
    }

    void WritePoses(Scene& scene) {
        std::vector<Record*> ordered;
        ordered.reserve(records.size());
        for (Record& record : records) {
            if (record.type == BodyType::Static || !b2Body_IsValid(record.body)) {
                continue;
            }
            ordered.push_back(&record);
        }
        std::sort(ordered.begin(), ordered.end(), [&](const Record* a, const Record* b) {
            return Depth(scene, a->id) < Depth(scene, b->id);
        });
        for (Record* record : ordered) {
            Entity* entity = scene.Find(record->id);
            if (entity == nullptr || !entity->transform) {
                continue;
            }
            const b2Transform transform = b2Body_GetTransform(record->body);
            const glm::vec2 worldPos(transform.p.x, transform.p.y);
            const float worldRot = AngleOf(transform.q);
            const glm::quat worldQuat = glm::angleAxis(worldRot, glm::vec3(0.0f, 0.0f, 1.0f));
            if (entity->parent == kNullEntity) {
                entity->transform->position.x = worldPos.x;
                entity->transform->position.y = worldPos.y;
                entity->transform->rotation = worldQuat;
                continue;
            }
            const Scene::WorldTransform parent = scene.GetWorldTransform(entity->parent);
            const glm::vec2 local = scene.WorldToLocal(entity->parent, worldPos);
            entity->transform->position.x = local.x;
            entity->transform->position.y = local.y;
            entity->transform->rotation = glm::inverse(parent.rotation) * worldQuat;
        }
    }

    static int Depth(const Scene& scene, EntityId id) {
        int depth = 0;
        const Entity* entity = scene.Find(id);
        while (entity != nullptr && entity->parent != kNullEntity && depth < 64) {
            ++depth;
            entity = scene.Find(entity->parent);
        }
        return depth;
    }

    EntityId ShapeEntity(b2ShapeId shape) const {
        if (!b2Shape_IsValid(shape)) {
            return kNullEntity;
        }
        return Unpack(b2Shape_GetUserData(shape));
    }

    void CollectEvents(EventBus* events) {
        const b2ContactEvents contactEvents = b2World_GetContactEvents(world);
        for (int index = 0; index < contactEvents.beginCount; ++index) {
            const b2ContactBeginTouchEvent& event = contactEvents.beginEvents[index];
            Push(events, ShapeEntity(event.shapeIdA), ShapeEntity(event.shapeIdB), true,
                glm::vec2(event.manifold.normal.x, event.manifold.normal.y));
        }
        for (int index = 0; index < contactEvents.endCount; ++index) {
            const b2ContactEndTouchEvent& event = contactEvents.endEvents[index];
            Push(events, ShapeEntity(event.shapeIdA), ShapeEntity(event.shapeIdB), false, glm::vec2(0.0f));
        }

        const b2SensorEvents sensorEvents = b2World_GetSensorEvents(world);
        for (int index = 0; index < sensorEvents.beginCount; ++index) {
            const b2SensorBeginTouchEvent& event = sensorEvents.beginEvents[index];
            Push(events, ShapeEntity(event.sensorShapeId), ShapeEntity(event.visitorShapeId), true, glm::vec2(0.0f));
        }
        for (int index = 0; index < sensorEvents.endCount; ++index) {
            const b2SensorEndTouchEvent& event = sensorEvents.endEvents[index];
            Push(events, ShapeEntity(event.sensorShapeId), ShapeEntity(event.visitorShapeId), false, glm::vec2(0.0f));
        }
    }

    void Push(EventBus* events, EntityId first, EntityId second, bool enter, const glm::vec2& normal) {
        if (first == kNullEntity || second == kNullEntity || first == second) {
            return;
        }
        Touch touch;
        touch.a = first;
        touch.b = second;
        touch.enter = enter;
        touch.normal = normal;
        contacts.push_back(touch);
        if (events == nullptr) {
            return;
        }
        events->Enqueue(CollisionEvent{first, second, enter, normal});
        events->Enqueue(CollisionEvent{second, first, enter, -normal});
    }

    float ExtremeY(const Record& record, bool top) const {
        if (!b2Body_IsValid(record.body)) {
            return 0.0f;
        }
        const b2Transform transform = b2Body_GetTransform(record.body);
        const float angle = AngleOf(transform.q);
        const glm::vec2 origin(record.offset.x * record.scale.x, record.offset.y * record.scale.y);
        const glm::vec2 half(std::abs(record.scale.x * record.half.x), std::abs(record.scale.y * record.half.y));
        const glm::vec2 corners[4] = {
            origin + glm::vec2(-half.x, -half.y),
            origin + glm::vec2(half.x, -half.y),
            origin + glm::vec2(half.x, half.y),
            origin + glm::vec2(-half.x, half.y),
        };
        float value = Rotate(corners[0], angle).y;
        for (int index = 1; index < 4; ++index) {
            const float y = Rotate(corners[index], angle).y;
            value = top ? std::max(value, y) : std::min(value, y);
        }
        return transform.p.y + value;
    }

    bool Allow(b2ShapeId first, b2ShapeId second) const {
        const Record* a = Find(ShapeEntity(first));
        const Record* b = Find(ShapeEntity(second));
        if (a == nullptr || b == nullptr) {
            return true;
        }
        if (Blocked(*a, *b) || Blocked(*b, *a)) {
            return false;
        }
        return true;
    }

    bool Blocked(const Record& platform, const Record& mover) const {
        if (!platform.oneWay || platform.sensor || !b2Body_IsValid(mover.body)) {
            return false;
        }
        const float bottom = ExtremeY(mover, false);
        const float top = ExtremeY(platform, true);
        const float center = (ExtremeY(mover, true) + bottom) * 0.5f;
        const b2Vec2 velocity = b2Body_GetLinearVelocity(mover.body);
        // Moving up: ignore the platform until the feet have cleared it.
        // Moving down: ignore it only while the body center is still underneath,
        // so a landing overlap is solved instead of falling through.
        if (velocity.y > 0.1f) {
            return bottom < top - 0.01f;
        }
        return center < top - 0.02f;
    }

    static bool PreSolve(b2ShapeId first, b2ShapeId second, b2Manifold* manifold, void* context) {
        (void)manifold;
        return static_cast<const Impl*>(context)->Allow(first, second);
    }
};

PhysicsWorld::PhysicsWorld()
    : m_Impl(std::make_unique<Impl>()) {}

PhysicsWorld::~PhysicsWorld() = default;

void PhysicsWorld::Step(Scene& scene, float dt, EventBus* events, FixedStepCallback beforeStep, void* user) {
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    m_Impl->contacts.clear();
    m_Impl->Reconcile(scene);
    m_Impl->accumulator += dt;
    int steps = 0;
    while (m_Impl->accumulator >= kFixedDeltaTime && steps < kMaxFixedSteps) {
        if (beforeStep != nullptr) {
            beforeStep(user, kFixedDeltaTime);
            m_Impl->Reconcile(scene);
        }
        b2World_Step(m_Impl->world, kFixedDeltaTime, kSubSteps);
        m_Impl->CollectEvents(events);
        m_Impl->accumulator -= kFixedDeltaTime;
        ++steps;
    }
    if (steps == kMaxFixedSteps && m_Impl->accumulator > kFixedDeltaTime) {
        m_Impl->accumulator = kFixedDeltaTime;
    }
    m_Impl->WritePoses(scene);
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

PhysicsWorld::RayHit PhysicsWorld::Raycast(glm::vec2 origin, glm::vec2 translation) const {
    RayHit hit;
    const b2RayResult result = b2World_CastRayClosest(
        m_Impl->world,
        b2Vec2{origin.x, origin.y},
        b2Vec2{translation.x, translation.y},
        b2DefaultQueryFilter());
    if (!result.hit) {
        return hit;
    }
    hit.hit = true;
    hit.entity = m_Impl->ShapeEntity(result.shapeId);
    hit.point = glm::vec2(result.point.x, result.point.y);
    hit.normal = glm::vec2(result.normal.x, result.normal.y);
    hit.fraction = result.fraction;
    return hit;
}

void PhysicsWorld::Teleport(const Scene& scene, EntityId id) {
    m_Impl->teleports.insert(id);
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
}

}  // namespace hyko

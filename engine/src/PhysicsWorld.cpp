#include "hyko/PhysicsWorld.h"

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

bool HasPhysicsShape(const Entity& entity) {
    return entity.collider.has_value() || entity.circleCollider.has_value() ||
        entity.capsuleCollider.has_value() || entity.polygonCollider.has_value() ||
        (entity.tilemap.has_value() && entity.tilemap->generateColliders);
}

std::uint64_t HashTilemapCells(const TilemapComponent& tilemap) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto mix = [&](std::uint64_t value) {
        hash ^= value;
        hash *= 1099511628211ULL;
    };
    mix(static_cast<std::uint64_t>(tilemap.columns));
    mix(static_cast<std::uint64_t>(tilemap.rows));
    for (int cell : tilemap.cells) {
        mix(cell >= 0 ? 1ULL : 0ULL);
    }
    return hash;
}

b2ShapeDef MakeShapeDef(
    EntityId entityId,
    BodyType type,
    float density,
    float friction,
    float restitution,
    bool sensor,
    std::uint64_t categoryBits,
    std::uint64_t maskBits) {
    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.userData = Pack(entityId);
    const float clampedDensity = std::max(density, 0.0f);
    shapeDef.density = type == BodyType::Dynamic ? std::max(clampedDensity, 0.001f) : clampedDensity;
    shapeDef.material.friction = friction;
    shapeDef.material.restitution = restitution;
    shapeDef.isSensor = sensor;
    shapeDef.enableSensorEvents = sensor;
    shapeDef.enableContactEvents = !sensor && type != BodyType::Static;
    shapeDef.enablePreSolveEvents = !sensor && type == BodyType::Dynamic;
    shapeDef.filter.categoryBits = categoryBits;
    shapeDef.filter.maskBits = maskBits;
    return shapeDef;
}

}  // namespace

struct PhysicsWorld::Impl {
    struct Record {
        EntityId id = kNullEntity;
        b2BodyId body = b2_nullBodyId;
        std::vector<b2ShapeId> shapes;
        BodyType type = BodyType::Static;
        bool oneWay = false;
        bool sensor = false;
        glm::vec2 offset{0.0f, 0.0f};
        glm::vec2 half{0.5f, 0.5f};
        glm::vec2 scale{1.0f, 1.0f};
        float gravityScale = 1.0f;
        float linearDamping = 0.0f;
        bool fixedRotation = false;

        std::optional<BoxColliderComponent> box;
        std::optional<CircleCollider2DComponent> circle;
        std::optional<CapsuleCollider2DComponent> capsule;
        std::optional<PolygonCollider2DComponent> polygon;
        bool hasTilemapCollider = false;
        std::uint64_t tilemapHash = 0;
        float tilemapTileSize = 1.0f;
        float tilemapFriction = 0.3f;
        float tilemapRestitution = 0.0f;
        std::uint64_t tilemapCategory = PhysicsLayer2D::World;
        std::uint64_t tilemapMask = PhysicsLayer2D::All;
    };

    struct JointRecord {
        EntityId id = kNullEntity;
        b2JointId joint = b2_nullJointId;
        Joint2DComponent spec;
        b2BodyId bodyA = b2_nullBodyId;
        b2BodyId bodyB = b2_nullBodyId;
    };

    b2WorldId world = b2_nullWorldId;
    glm::vec2 gravity{0.0f, -10.0f};
    float fixedDeltaTime = PhysicsWorld::kFixedDeltaTime;
    std::optional<Physics2DSettings> lastSceneSettings;

    std::vector<Record> records;
    std::vector<JointRecord> joints;
    std::vector<Touch> contacts;
    std::unordered_map<EntityId, glm::vec2> velocities;
    std::unordered_map<EntityId, glm::vec2> forces;
    std::unordered_map<EntityId, glm::vec2> impulses;
    std::unordered_map<EntityId, float> angularVelocities;
    std::unordered_set<EntityId> teleports;
    float accumulator = 0.0f;

    Impl() {
        b2WorldDef def = b2DefaultWorldDef();
        def.gravity = b2Vec2{gravity.x, gravity.y};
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

    JointRecord* FindJoint(EntityId id) {
        for (JointRecord& jr : joints) {
            if (jr.id == id) {
                return &jr;
            }
        }
        return nullptr;
    }

    void DestroyJointRecord(JointRecord& jr) {
        if (b2Joint_IsValid(jr.joint)) {
            b2DestroyJoint(jr.joint);
        }
        jr.joint = b2_nullJointId;
    }

    void DestroyRecord(Record& record) {
        if (b2Body_IsValid(record.body)) {
            b2DestroyBody(record.body);
        }
        record.body = b2_nullBodyId;
        record.shapes.clear();
    }

    bool SameShape(const Record& record, const Entity& entity, const Scene::WorldTransform& pose) const {
        const BodyType type = BodyKind(entity);
        const float grav = entity.rigidbody ? entity.rigidbody->gravityScale : 1.0f;
        const float damping = entity.rigidbody ? entity.rigidbody->linearDamping : 0.0f;
        const bool fixed = entity.rigidbody.has_value() && entity.rigidbody->fixedRotation;
        if (record.type != type || record.scale != glm::vec2(pose.scale.x, pose.scale.y) ||
            record.gravityScale != grav || record.linearDamping != damping || record.fixedRotation != fixed) {
            return false;
        }
        if (record.box != entity.collider || record.circle != entity.circleCollider ||
            record.capsule != entity.capsuleCollider || record.polygon != entity.polygonCollider) {
            return false;
        }
        const bool wantsTilemap = entity.tilemap.has_value() && entity.tilemap->generateColliders;
        if (record.hasTilemapCollider != wantsTilemap) {
            return false;
        }
        if (wantsTilemap) {
            const TilemapComponent& tm = *entity.tilemap;
            if (record.tilemapTileSize != tm.tileSize || record.tilemapFriction != tm.colliderFriction ||
                record.tilemapRestitution != tm.colliderRestitution || record.tilemapCategory != tm.categoryBits ||
                record.tilemapMask != tm.maskBits || record.tilemapHash != HashTilemapCells(tm)) {
                return false;
            }
        }
        return true;
    }

    void AddTilemapShapes(Record& record, const TilemapComponent& tilemap, const glm::vec2& scale) {
        if (tilemap.columns <= 0 || tilemap.rows <= 0 || tilemap.tileSize <= 0.0f) {
            return;
        }
        const int cols = tilemap.columns;
        const int rows = tilemap.rows;
        std::vector<std::uint8_t> visited(static_cast<std::size_t>(cols * rows), 0);

        const b2ShapeDef shapeDef = MakeShapeDef(
            record.id,
            record.type,
            0.0f,
            tilemap.colliderFriction,
            tilemap.colliderRestitution,
            false,
            tilemap.categoryBits,
            tilemap.maskBits);

        for (int y = 0; y < rows; ++y) {
            for (int x = 0; x < cols; ++x) {
                if (visited[static_cast<std::size_t>(y * cols + x)] || tilemap.Get(x, y) < 0) {
                    continue;
                }
                int width = 1;
                while (x + width < cols &&
                       !visited[static_cast<std::size_t>(y * cols + x + width)] &&
                       tilemap.Get(x + width, y) >= 0) {
                    ++width;
                }
                int height = 1;
                while (y + height < rows) {
                    bool rowSolid = true;
                    for (int dx = 0; dx < width; ++dx) {
                        if (visited[static_cast<std::size_t>((y + height) * cols + x + dx)] ||
                            tilemap.Get(x + dx, y + height) < 0) {
                            rowSolid = false;
                            break;
                        }
                    }
                    if (!rowSolid) {
                        break;
                    }
                    ++height;
                }
                for (int dy = 0; dy < height; ++dy) {
                    for (int dx = 0; dx < width; ++dx) {
                        visited[static_cast<std::size_t>((y + dy) * cols + x + dx)] = 1;
                    }
                }

                const float minX = static_cast<float>(x) * tilemap.tileSize * scale.x;
                const float minY = static_cast<float>(y) * tilemap.tileSize * scale.y;
                const float maxX = static_cast<float>(x + width) * tilemap.tileSize * scale.x;
                const float maxY = static_cast<float>(y + height) * tilemap.tileSize * scale.y;
                const b2Vec2 center{(minX + maxX) * 0.5f, (minY + maxY) * 0.5f};
                const float halfX = std::max(std::abs(maxX - minX) * 0.5f, 0.01f);
                const float halfY = std::max(std::abs(maxY - minY) * 0.5f, 0.01f);
                const b2Polygon box = b2MakeOffsetBox(halfX, halfY, center, b2MakeRot(0.0f));
                record.shapes.push_back(b2CreatePolygonShape(record.body, &shapeDef, &box));
            }
        }
    }

    void CreateRecord(Scene& scene, const Entity& entity) {
        const Scene::WorldTransform pose = scene.GetWorldTransform(entity.id);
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
        record.scale = glm::vec2(pose.scale.x, pose.scale.y);
        record.gravityScale = bodyDef.gravityScale;
        record.linearDamping = bodyDef.linearDamping;
        record.fixedRotation = bodyDef.fixedRotation;

        record.box = entity.collider;
        record.circle = entity.circleCollider;
        record.capsule = entity.capsuleCollider;
        record.polygon = entity.polygonCollider;

        if (entity.collider) {
            const BoxColliderComponent& box = *entity.collider;
            record.oneWay = box.oneWay;
            record.sensor = box.sensor;
            record.offset = box.offset;
            record.half = box.halfExtents;

            const b2ShapeDef shapeDef = MakeShapeDef(
                entity.id, type, box.density, box.friction, box.restitution, box.sensor,
                box.categoryBits, box.maskBits);
            const glm::vec2 center(pose.scale.x * box.offset.x, pose.scale.y * box.offset.y);
            const float halfX = std::max(std::abs(pose.scale.x * box.halfExtents.x), 0.01f);
            const float halfY = std::max(std::abs(pose.scale.y * box.halfExtents.y), 0.01f);
            const b2Polygon polygon = b2MakeOffsetBox(halfX, halfY, b2Vec2{center.x, center.y}, b2MakeRot(0.0f));
            record.shapes.push_back(b2CreatePolygonShape(record.body, &shapeDef, &polygon));
        }

        if (entity.circleCollider) {
            const CircleCollider2DComponent& c = *entity.circleCollider;
            if (!entity.collider) {
                record.offset = c.offset;
                record.half = glm::vec2(c.radius, c.radius);
                record.sensor = c.sensor;
            }
            const b2ShapeDef shapeDef = MakeShapeDef(
                entity.id, type, c.density, c.friction, c.restitution, c.sensor,
                c.categoryBits, c.maskBits);
            const float scale = std::max(std::abs(pose.scale.x), std::abs(pose.scale.y));
            b2Circle circle;
            circle.center = b2Vec2{pose.scale.x * c.offset.x, pose.scale.y * c.offset.y};
            circle.radius = std::max(c.radius * scale, 0.01f);
            record.shapes.push_back(b2CreateCircleShape(record.body, &shapeDef, &circle));
        }

        if (entity.capsuleCollider) {
            const CapsuleCollider2DComponent& c = *entity.capsuleCollider;
            if (!entity.collider && !entity.circleCollider) {
                record.offset = c.offset;
                record.half = glm::vec2(c.radius, c.height * 0.5f);
                record.sensor = c.sensor;
            }
            const b2ShapeDef shapeDef = MakeShapeDef(
                entity.id, type, c.density, c.friction, c.restitution, c.sensor,
                c.categoryBits, c.maskBits);
            const float radius = std::max(c.radius * std::abs(pose.scale.x), 0.01f);
            const float totalHeight = std::max(c.height * std::abs(pose.scale.y), radius * 2.0f + 0.002f);
            const float halfSegment = (totalHeight * 0.5f) - radius;
            const glm::vec2 center(pose.scale.x * c.offset.x, pose.scale.y * c.offset.y);
            b2Capsule capsule;
            capsule.center1 = b2Vec2{center.x, center.y - halfSegment};
            capsule.center2 = b2Vec2{center.x, center.y + halfSegment};
            capsule.radius = radius;
            record.shapes.push_back(b2CreateCapsuleShape(record.body, &shapeDef, &capsule));
        }

        if (entity.polygonCollider) {
            const PolygonCollider2DComponent& p = *entity.polygonCollider;
            const b2ShapeDef shapeDef = MakeShapeDef(
                entity.id, type, p.density, p.friction, p.restitution, p.sensor,
                p.categoryBits, p.maskBits);
            b2Vec2 pts[B2_MAX_POLYGON_VERTICES];
            const int count = std::min(static_cast<int>(p.points.size()), B2_MAX_POLYGON_VERTICES);
            for (int i = 0; i < count; ++i) {
                pts[i] = b2Vec2{
                    pose.scale.x * (p.points[static_cast<std::size_t>(i)].x + p.offset.x),
                    pose.scale.y * (p.points[static_cast<std::size_t>(i)].y + p.offset.y),
                };
            }
            if (count >= 3) {
                const b2Hull hull = b2ComputeHull(pts, count);
                if (hull.count >= 3) {
                    const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
                    record.shapes.push_back(b2CreatePolygonShape(record.body, &shapeDef, &poly));
                }
            }
        }

        if (entity.tilemap && entity.tilemap->generateColliders) {
            const TilemapComponent& tm = *entity.tilemap;
            record.hasTilemapCollider = true;
            record.tilemapHash = HashTilemapCells(tm);
            record.tilemapTileSize = tm.tileSize;
            record.tilemapFriction = tm.colliderFriction;
            record.tilemapRestitution = tm.colliderRestitution;
            record.tilemapCategory = tm.categoryBits;
            record.tilemapMask = tm.maskBits;
            AddTilemapShapes(record, tm, glm::vec2(pose.scale.x, pose.scale.y));
        }

        records.push_back(std::move(record));
    }

    b2JointId CreateJoint(const Joint2DComponent& spec, b2BodyId bodyA, b2BodyId bodyB) {
        switch (spec.type) {
        case Joint2DType::Distance: {
            b2DistanceJointDef def = b2DefaultDistanceJointDef();
            def.bodyIdA = bodyA;
            def.bodyIdB = bodyB;
            def.localAnchorA = b2Vec2{spec.localAnchorA.x, spec.localAnchorA.y};
            def.localAnchorB = b2Vec2{spec.localAnchorB.x, spec.localAnchorB.y};
            def.length = std::max(spec.length, 0.005f);
            def.enableSpring = spec.enableSpring;
            def.hertz = spec.hertz;
            def.dampingRatio = spec.dampingRatio;
            def.enableLimit = spec.enableLimit;
            def.minLength = std::max(spec.minLength, 0.005f);
            def.maxLength = std::max(spec.maxLength, def.minLength);
            def.collideConnected = spec.collideConnected;
            return b2CreateDistanceJoint(world, &def);
        }
        case Joint2DType::Revolute: {
            b2RevoluteJointDef def = b2DefaultRevoluteJointDef();
            def.bodyIdA = bodyA;
            def.bodyIdB = bodyB;
            def.localAnchorA = b2Vec2{spec.localAnchorA.x, spec.localAnchorA.y};
            def.localAnchorB = b2Vec2{spec.localAnchorB.x, spec.localAnchorB.y};
            def.enableLimit = spec.enableLimit;
            def.lowerAngle = spec.lowerAngle;
            def.upperAngle = spec.upperAngle;
            def.enableMotor = spec.enableMotor;
            def.motorSpeed = spec.motorSpeed;
            def.maxMotorTorque = spec.maxMotorTorque;
            def.collideConnected = spec.collideConnected;
            return b2CreateRevoluteJoint(world, &def);
        }
        case Joint2DType::Weld: {
            b2WeldJointDef def = b2DefaultWeldJointDef();
            def.bodyIdA = bodyA;
            def.bodyIdB = bodyB;
            def.localAnchorA = b2Vec2{spec.localAnchorA.x, spec.localAnchorA.y};
            def.localAnchorB = b2Vec2{spec.localAnchorB.x, spec.localAnchorB.y};
            def.linearHertz = spec.linearHertz;
            def.angularHertz = spec.angularHertz;
            def.collideConnected = spec.collideConnected;
            return b2CreateWeldJoint(world, &def);
        }
        case Joint2DType::Prismatic: {
            b2PrismaticJointDef def = b2DefaultPrismaticJointDef();
            def.bodyIdA = bodyA;
            def.bodyIdB = bodyB;
            def.localAnchorA = b2Vec2{spec.localAnchorA.x, spec.localAnchorA.y};
            def.localAnchorB = b2Vec2{spec.localAnchorB.x, spec.localAnchorB.y};
            const float axisLen = std::sqrt(spec.localAxisA.x * spec.localAxisA.x + spec.localAxisA.y * spec.localAxisA.y);
            def.localAxisA = axisLen > 1e-5f
                ? b2Vec2{spec.localAxisA.x / axisLen, spec.localAxisA.y / axisLen}
                : b2Vec2{1.0f, 0.0f};
            def.enableLimit = spec.enableLimit;
            def.lowerTranslation = spec.lowerTranslation;
            def.upperTranslation = spec.upperTranslation;
            def.enableMotor = spec.enableMotor;
            def.motorSpeed = spec.motorSpeed;
            def.maxMotorForce = spec.maxMotorForce;
            def.collideConnected = spec.collideConnected;
            return b2CreatePrismaticJoint(world, &def);
        }
        }
        return b2_nullJointId;
    }

    void ReconcileJoints(Scene& scene) {
        std::unordered_set<EntityId> liveJoints;
        for (const Entity& entity : scene.Entities()) {
            if (!entity.joint2D || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            const Joint2DComponent& spec = *entity.joint2D;
            if (spec.connectedEntity == kNullEntity || spec.connectedEntity == entity.id) {
                continue;
            }
            const Record* recA = Find(entity.id);
            const Record* recB = Find(spec.connectedEntity);
            if (recA == nullptr || recB == nullptr ||
                !b2Body_IsValid(recA->body) || !b2Body_IsValid(recB->body)) {
                continue;
            }
            liveJoints.insert(entity.id);
            JointRecord* existing = FindJoint(entity.id);
            const bool same = existing != nullptr &&
                b2Joint_IsValid(existing->joint) &&
                existing->spec == spec &&
                B2_ID_EQUALS(existing->bodyA, recA->body) &&
                B2_ID_EQUALS(existing->bodyB, recB->body);
            if (same) {
                continue;
            }
            if (existing != nullptr) {
                DestroyJointRecord(*existing);
                std::erase_if(joints, [&](const JointRecord& item) { return item.id == entity.id; });
            }
            JointRecord created;
            created.id = entity.id;
            created.spec = spec;
            created.bodyA = recA->body;
            created.bodyB = recB->body;
            created.joint = CreateJoint(spec, recA->body, recB->body);
            if (b2Joint_IsValid(created.joint)) {
                joints.push_back(created);
            }
        }

        for (JointRecord& jr : joints) {
            if (!liveJoints.contains(jr.id)) {
                DestroyJointRecord(jr);
            }
        }
        std::erase_if(joints, [&](const JointRecord& jr) {
            return !liveJoints.contains(jr.id) || !b2Joint_IsValid(jr.joint);
        });
    }

    void SyncRecord(Scene& scene, Record& record) {
        const Entity* entity = scene.Find(record.id);
        if (entity == nullptr || !HasPhysicsShape(*entity) || !entity->transform) {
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
            if (!HasPhysicsShape(entity) || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            live.insert(entity.id);
            Record* record = Find(entity.id);
            if (record != nullptr && !SameShape(*record, entity, scene.GetWorldTransform(entity.id))) {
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

        ReconcileJoints(scene);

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
            glm::vec2 point{0.0f, 0.0f};
            if (event.manifold.pointCount > 0) {
                point = glm::vec2(event.manifold.points[0].point.x, event.manifold.points[0].point.y);
            }
            Push(
                events,
                ShapeEntity(event.shapeIdA),
                ShapeEntity(event.shapeIdB),
                true,
                glm::vec2(event.manifold.normal.x, event.manifold.normal.y),
                point,
                false);
        }
        for (int index = 0; index < contactEvents.endCount; ++index) {
            const b2ContactEndTouchEvent& event = contactEvents.endEvents[index];
            Push(
                events,
                ShapeEntity(event.shapeIdA),
                ShapeEntity(event.shapeIdB),
                false,
                glm::vec2(0.0f),
                glm::vec2(0.0f),
                false);
        }

        const b2SensorEvents sensorEvents = b2World_GetSensorEvents(world);
        for (int index = 0; index < sensorEvents.beginCount; ++index) {
            const b2SensorBeginTouchEvent& event = sensorEvents.beginEvents[index];
            Push(
                events,
                ShapeEntity(event.sensorShapeId),
                ShapeEntity(event.visitorShapeId),
                true,
                glm::vec2(0.0f),
                glm::vec2(0.0f),
                true);
        }
        for (int index = 0; index < sensorEvents.endCount; ++index) {
            const b2SensorEndTouchEvent& event = sensorEvents.endEvents[index];
            Push(
                events,
                ShapeEntity(event.sensorShapeId),
                ShapeEntity(event.visitorShapeId),
                false,
                glm::vec2(0.0f),
                glm::vec2(0.0f),
                true);
        }
    }

    void Push(
        EventBus* events,
        EntityId first,
        EntityId second,
        bool enter,
        const glm::vec2& normal,
        const glm::vec2& point,
        bool isSensor) {
        if (first == kNullEntity || second == kNullEntity || first == second) {
            return;
        }
        Touch touch;
        touch.a = first;
        touch.b = second;
        touch.enter = enter;
        touch.normal = normal;
        touch.point = point;
        touch.isSensor = isSensor;
        contacts.push_back(touch);
        if (events == nullptr) {
            return;
        }
        events->Enqueue(CollisionEvent{first, second, enter, normal, point, isSensor});
        events->Enqueue(CollisionEvent{second, first, enter, -normal, point, isSensor});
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

void PhysicsWorld::Step(Scene& scene, float dt, EventBus* events, FixedStepCallback beforeStep, void* user) {
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    if (!m_Impl->lastSceneSettings || *m_Impl->lastSceneSettings != scene.Physics2D()) {
        m_Impl->lastSceneSettings = scene.Physics2D();
        SetGravity(scene.Physics2D().gravity);
        SetFixedDeltaTime(scene.Physics2D().fixedDeltaTime);
    }
    const float stepDt = m_Impl->fixedDeltaTime;
    m_Impl->contacts.clear();
    m_Impl->Reconcile(scene);
    m_Impl->accumulator += dt;
    int steps = 0;
    while (m_Impl->accumulator >= stepDt && steps < kMaxFixedSteps) {
        if (beforeStep != nullptr) {
            beforeStep(user, stepDt);
            m_Impl->Reconcile(scene);
        }
        b2World_Step(m_Impl->world, stepDt, kSubSteps);
        m_Impl->CollectEvents(events);
        m_Impl->accumulator -= stepDt;
        ++steps;
    }
    if (steps == kMaxFixedSteps && m_Impl->accumulator > stepDt) {
        m_Impl->accumulator = stepDt;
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
        return hit;
    }
    hit.hit = true;
    hit.entity = m_Impl->ShapeEntity(result.shapeId);
    hit.point = glm::vec2(result.point.x, result.point.y);
    hit.normal = glm::vec2(result.normal.x, result.normal.y);
    hit.fraction = result.fraction;
    return hit;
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
    std::erase_if(m_Impl->joints, [&](const Impl::JointRecord& item) {
        return item.id == id || !b2Joint_IsValid(item.joint);
    });
}

}  // namespace hyko

#pragma once

#include "physics/JoltUtil.h"

#include "scene/SceneDetail.h"

#include <algorithm>

namespace hyko {

struct PhysicsWorld3D::Impl {
    struct Record {
        EntityId id = kNullEntity;
        JPH::BodyID body;
        BodyType type = BodyType::Static;
        glm::vec3 scale{1.0f};
        bool forceStatic = false;
        bool sensor = false;
        std::optional<BoxCollider3DComponent> box;
        std::optional<SphereCollider3DComponent> sphere;
        std::optional<CapsuleCollider3DComponent> capsule;
        std::optional<ConvexHullCollider3DComponent> hull;
        std::optional<MeshCollider3DComponent> mesh;
        std::optional<Rigidbody3DComponent> rigid;

        bool stepSampled = false;
        glm::vec3 stepPrevPos{0.0f};
        glm::quat stepPrevRot{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 stepCurrPos{0.0f};
        glm::quat stepCurrRot{1.0f, 0.0f, 0.0f, 0.0f};
    };

    struct JointRecord {
        EntityId id = kNullEntity;
        JPH::Constraint* constraint = nullptr;
        Joint3DComponent spec;
        JPH::BodyID bodyA;
        JPH::BodyID bodyB;
    };

    struct CharacterRecord {
        EntityId id = kNullEntity;
        JPH::Ref<JPH::CharacterVirtual> character;
        CharacterController3DComponent spec;
        glm::vec3 scale{1.0f};
        bool grounded = false;
        glm::vec3 groundNormal{0.0f, 1.0f, 0.0f};
    };

    struct Listener final : JPH::ContactListener {
        Impl* owner = nullptr;

        JPH::ValidateResult OnContactValidate(
            const JPH::Body& first,
            const JPH::Body& second,
            JPH::RVec3Arg,
            const JPH::CollideShapeResult&) override {
            if (owner->ignored.contains(MakePair(first.GetID(), second.GetID()))) {
                return JPH::ValidateResult::RejectAllContactsForThisBodyPair;
            }
            return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
        }

        void OnContactAdded(
            const JPH::Body& first,
            const JPH::Body& second,
            const JPH::ContactManifold& manifold,
            JPH::ContactSettings&) override {
            owner->PushContact(first, second, manifold, true);
        }

        void OnContactPersisted(
            const JPH::Body&,
            const JPH::Body&,
            const JPH::ContactManifold&,
            JPH::ContactSettings&) override {}

        void OnContactRemoved(const JPH::SubShapeIDPair& pair) override { owner->PushRemoved(pair); }
    };

    std::shared_ptr<JoltProcess> lifetime = AcquireJolt();
    BroadPhaseLayerMap broadPhase;
    ObjectVsBroadPhaseFilter objectVsBroadPhase;
    ObjectLayerPairFilter objectPairs;
    JPH::Ref<BitmaskGroupFilter> groups = new BitmaskGroupFilter();
    Listener listener;
    JPH::PhysicsSystem system;
    JPH::TempAllocatorImpl tempAllocator{16 * 1024 * 1024};
    JPH::JobSystemSingleThreaded jobs{JPH::cMaxPhysicsJobs};

    glm::vec3 gravity{0.0f, -10.0f, 0.0f};
    float fixedDeltaTime = PhysicsWorld3D::kFixedDeltaTime;
    std::optional<Physics3DSettings> lastSceneSettings;
    AssetResolver resolver;
    float accumulator = 0.0f;

    std::vector<Record> records;
    std::vector<JointRecord> joints;
    std::vector<CharacterRecord> characters;
    std::vector<Touch> contacts;
    std::unordered_map<JPH::uint32, EntityId> bodyEntities;
    std::unordered_set<BodyPairKey, BodyPairHash> ignored;
    std::unordered_map<EntityId, glm::vec3> velocities;
    std::unordered_map<EntityId, glm::vec3> forces;
    std::unordered_map<EntityId, glm::vec3> impulses;
    std::unordered_map<EntityId, glm::vec3> angularVelocities;
    std::unordered_map<EntityId, glm::vec3> characterVelocities;
    std::unordered_set<EntityId> teleports;
    std::unordered_set<EntityId> meshWarnings;
    std::unordered_map<std::string, std::optional<MeshData>> meshCache;

    Impl() {
        listener.owner = this;
        constexpr JPH::uint cMaxBodies = 10240;
        constexpr JPH::uint cMaxPairs = 65536;
        constexpr JPH::uint cMaxContacts = 10240;
        system.Init(
            cMaxBodies,
            0,
            cMaxPairs,
            cMaxContacts,
            broadPhase,
            objectVsBroadPhase,
            objectPairs);
        system.SetContactListener(&listener);
        system.SetGravity(ToJolt(gravity));
    }

    ~Impl() {
        for (JointRecord& joint : joints) {
            DestroyJoint(joint);
        }
        joints.clear();
        characters.clear();
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        for (Record& record : records) {
            DestroyBody(bodies, record);
        }
        records.clear();
        system.SetContactListener(nullptr);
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

    CharacterRecord* FindCharacter(EntityId id) {
        for (CharacterRecord& record : characters) {
            if (record.id == id) {
                return &record;
            }
        }
        return nullptr;
    }

    const CharacterRecord* FindCharacter(EntityId id) const {
        for (const CharacterRecord& record : characters) {
            if (record.id == id) {
                return &record;
            }
        }
        return nullptr;
    }

    void DestroyBody(JPH::BodyInterface& bodies, Record& record) {
        if (record.body.IsInvalid()) {
            return;
        }
        const JPH::BodyID id = record.body;
        bodies.RemoveBody(id);
        bodies.DestroyBody(id);
        bodyEntities.erase(BodyKey(id));
        record.body = JPH::BodyID();
    }

    void DestroyJoint(JointRecord& joint) {
        if (joint.constraint == nullptr) {
            return;
        }
        system.RemoveConstraint(joint.constraint);
        joint.constraint = nullptr;
    }

    std::optional<MeshData> LoadGeometry(const std::string& path, MeshPrimitive primitive) {
        if (path.empty()) {
            return MeshData::Primitive(primitive);
        }
        const auto cached = meshCache.find(path);
        if (cached != meshCache.end()) {
            if (cached->second) {
                return cached->second;
            }
            return MeshData::Primitive(primitive);
        }
        std::filesystem::path file = path;
        if (resolver) {
            const std::filesystem::path resolved = resolver(path);
            if (!resolved.empty()) {
                file = resolved;
            }
        }
        std::optional<MeshData> loaded = MeshData::TryLoad(file);
        if (!loaded && file != std::filesystem::path(path)) {
            loaded = MeshData::TryLoad(path);
        }
        if (!loaded) {
            Warn("Could not load mesh collider '{}'", path);
            meshCache.emplace(path, std::nullopt);
            return MeshData::Primitive(primitive);
        }
        meshCache.emplace(path, loaded);
        return loaded;
    }

    std::optional<MeshData> MeshFor(const Entity& entity, MeshPrimitive fallback) {
        if (entity.meshCollider3D && !entity.meshCollider3D->meshPath.empty()) {
            return LoadGeometry(entity.meshCollider3D->meshPath, entity.meshCollider3D->primitive);
        }
        if (entity.mesh && !entity.mesh->meshPath.empty()) {
            return LoadGeometry(entity.mesh->meshPath, entity.mesh->primitive);
        }
        if (entity.mesh) {
            return MeshData::Primitive(entity.mesh->primitive);
        }
        if (entity.meshCollider3D) {
            return MeshData::Primitive(entity.meshCollider3D->primitive);
        }
        return MeshData::Primitive(fallback);
    }

    void AddPart(JPH::StaticCompoundShapeSettings& compound, int& parts, JPH::RefConst<JPH::Shape> shape, const glm::vec3& offset) {
        shape = WrapOffset(std::move(shape), offset);
        if (shape == nullptr) {
            return;
        }
        compound.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), shape);
        ++parts;
    }

    ShapeBuild BuildShape(const Entity& entity, const glm::vec3& scale) {
        ShapeBuild build;
        JPH::StaticCompoundShapeSettings compound;
        int parts = 0;
        if (entity.boxCollider3D) {
            const BoxCollider3DComponent& box = *entity.boxCollider3D;
            const glm::vec3 half = glm::max(box.halfExtents, glm::vec3(1.0e-3f));
            JPH::BoxShapeSettings settings(ToJolt(half), 0.0f);
            settings.mDensity = std::max(box.density, 0.001f);
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            if (result.HasError()) {
                Warn("Could not build a box collider: {}", result.GetError().c_str());
            } else {
                AddPart(compound, parts, result.Get(), box.offset);
                TakeSurface(build, box.friction, box.restitution, box.sensor, box.categoryBits, box.maskBits);
            }
        }
        if (entity.sphereCollider3D) {
            const SphereCollider3DComponent& sphere = *entity.sphereCollider3D;
            JPH::SphereShapeSettings settings(std::max(sphere.radius, 1.0e-3f));
            settings.mDensity = std::max(sphere.density, 0.001f);
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            if (result.HasError()) {
                Warn("Could not build a sphere collider: {}", result.GetError().c_str());
            } else {
                AddPart(compound, parts, result.Get(), sphere.offset);
                TakeSurface(build, sphere.friction, sphere.restitution, sphere.sensor, sphere.categoryBits, sphere.maskBits);
            }
        }
        if (entity.capsuleCollider3D) {
            const CapsuleCollider3DComponent& capsule = *entity.capsuleCollider3D;
            const float radius = std::max(capsule.radius, 1.0e-3f);
            const float halfHeight = std::max(capsule.height * 0.5f - radius, 1.0e-4f);
            JPH::CapsuleShapeSettings settings(halfHeight, radius);
            settings.mDensity = std::max(capsule.density, 0.001f);
            const JPH::ShapeSettings::ShapeResult result = settings.Create();
            if (result.HasError()) {
                Warn("Could not build a capsule collider: {}", result.GetError().c_str());
            } else {
                AddPart(compound, parts, result.Get(), capsule.offset);
                TakeSurface(build, capsule.friction, capsule.restitution, capsule.sensor, capsule.categoryBits, capsule.maskBits);
            }
        }
        if (entity.convexHullCollider3D) {
            const ConvexHullCollider3DComponent& hull = *entity.convexHullCollider3D;
            JPH::Array<JPH::Vec3> points;
            if (hull.fromMesh) {
                if (const std::optional<MeshData> mesh = MeshFor(entity, MeshPrimitive::Cube)) {
                    points.reserve(mesh->vertices.size());
                    for (const MeshVertex& vertex : mesh->vertices) {
                        points.push_back(ToJolt(vertex.position));
                    }
                }
            } else {
                points.reserve(hull.points.size());
                for (const glm::vec3& point : hull.points) {
                    points.push_back(ToJolt(point));
                }
            }
            if (points.size() >= 4) {
                JPH::ConvexHullShapeSettings settings(points);
                settings.mDensity = std::max(hull.density, 0.001f);
                const JPH::ShapeSettings::ShapeResult result = settings.Create();
                if (result.HasError()) {
                    Warn("Could not build a convex hull collider: {}", result.GetError().c_str());
                } else {
                    AddPart(compound, parts, result.Get(), hull.offset);
                    TakeSurface(build, hull.friction, hull.restitution, hull.sensor, hull.categoryBits, hull.maskBits);
                }
            }
        }
        if (entity.meshCollider3D) {
            const MeshCollider3DComponent& meshCollider = *entity.meshCollider3D;
            build.forceStatic = true;
            if (const std::optional<MeshData> mesh = LoadGeometry(meshCollider.meshPath, meshCollider.primitive)) {
                JPH::TriangleList triangles;
                const std::size_t count = mesh->indices.size();
                triangles.reserve(count / 3);
                for (std::size_t index = 0; index + 2 < count; index += 3) {
                    const std::uint32_t i0 = mesh->indices[index];
                    const std::uint32_t i1 = mesh->indices[index + 1];
                    const std::uint32_t i2 = mesh->indices[index + 2];
                    if (i0 >= mesh->vertices.size() || i1 >= mesh->vertices.size() || i2 >= mesh->vertices.size()) {
                        continue;
                    }
                    const JPH::Vec3 a = ToJolt(mesh->vertices[i0].position);
                    const JPH::Vec3 b = ToJolt(mesh->vertices[i1].position);
                    const JPH::Vec3 c = ToJolt(mesh->vertices[i2].position);
                    if ((b - a).Cross(c - a).LengthSq() < 1.0e-12f) {
                        continue;
                    }
                    triangles.emplace_back(a, b, c);
                }
                if (!triangles.empty()) {
                    JPH::MeshShapeSettings settings(triangles);
                    const JPH::ShapeSettings::ShapeResult result = settings.Create();
                    if (result.HasError()) {
                        Warn("Could not build a mesh collider: {}", result.GetError().c_str());
                    } else {
                        AddPart(compound, parts, result.Get(), meshCollider.offset);
                        TakeSurface(
                            build,
                            meshCollider.friction,
                            meshCollider.restitution,
                            meshCollider.sensor,
                            meshCollider.categoryBits,
                            meshCollider.maskBits);
                    }
                }
            }
        }
        build.shape = FinishShape(compound, parts, scale);
        return build;
    }

    bool SameSpec(const Record& record, const Entity& entity, const glm::vec3& scale) const {
        return record.scale == scale && record.forceStatic == entity.meshCollider3D.has_value() &&
            record.box == entity.boxCollider3D && record.sphere == entity.sphereCollider3D &&
            record.capsule == entity.capsuleCollider3D && record.hull == entity.convexHullCollider3D &&
            record.mesh == entity.meshCollider3D && record.rigid == entity.rigidbody3D &&
            record.type == BodyKind(entity, record.forceStatic);
    }

    void CreateRecord(const Scene& scene, const Entity& entity) {
        if (!entity.transform) {
            return;
        }
        const Scene::WorldTransform world = scene.GetWorldTransform(entity.id);
        const glm::vec3 scale = AbsScale(world.scale);
        const bool forceStatic = entity.meshCollider3D.has_value();
        if (forceStatic && entity.rigidbody3D && entity.rigidbody3D->type != BodyType::Static &&
            meshWarnings.insert(entity.id).second) {
            Warn("Mesh collider on '{}' is static, so its rigid body will not move", entity.name);
        }
        ShapeBuild built = BuildShape(entity, scale);
        if (built.shape == nullptr) {
            return;
        }
        const BodyType type = BodyKind(entity, forceStatic);
        JPH::BodyCreationSettings settings(
            built.shape,
            ToRVec(world.position),
            ToJolt(world.rotation),
            MotionOf(type),
            LayerOf(type));
        settings.mIsSensor = built.sensor;
        settings.mFriction = std::max(built.friction, 0.0f);
        settings.mRestitution = std::clamp(built.restitution, 0.0f, 1.0f);
        settings.mUserData = entity.id;
        settings.mAllowSleeping = true;
        settings.mCollisionGroup.SetGroupFilter(groups);
        settings.mCollisionGroup.SetGroupID(built.category);
        settings.mCollisionGroup.SetSubGroupID(built.mask);
        if (entity.rigidbody3D) {
            settings.mGravityFactor = entity.rigidbody3D->gravityScale;
            settings.mLinearDamping = std::max(entity.rigidbody3D->linearDamping, 0.0f);
            settings.mAngularDamping = std::max(entity.rigidbody3D->angularDamping, 0.0f);
            settings.mAllowedDOFs = AllowedDofs(&*entity.rigidbody3D);
        }
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        JPH::Body* body = bodies.CreateBody(settings);
        if (body == nullptr) {
            Warn("Could not create a 3D body for '{}'", entity.name);
            return;
        }
        const JPH::EActivation activation =
            type == BodyType::Static ? JPH::EActivation::DontActivate : JPH::EActivation::Activate;
        bodies.AddBody(body->GetID(), activation);

        Record record;
        record.id = entity.id;
        record.body = body->GetID();
        record.type = type;
        record.scale = scale;
        record.forceStatic = forceStatic;
        record.sensor = built.sensor;
        record.box = entity.boxCollider3D;
        record.sphere = entity.sphereCollider3D;
        record.capsule = entity.capsuleCollider3D;
        record.hull = entity.convexHullCollider3D;
        record.mesh = entity.meshCollider3D;
        record.rigid = entity.rigidbody3D;
        bodyEntities.emplace(BodyKey(record.body), entity.id);
        records.push_back(std::move(record));
    }

    JPH::RefConst<JPH::Shape> CharacterShape(const CharacterController3DComponent& spec, const glm::vec3& scale) {
        const float radius = std::max(spec.radius * std::max(scale.x, scale.z), 1.0e-3f);
        const float height = std::max(spec.height * scale.y, radius * 2.0f + 1.0e-3f);
        const float halfHeight = std::max(height * 0.5f - radius, 1.0e-4f);
        JPH::CapsuleShapeSettings capsule(halfHeight, radius);
        const JPH::ShapeSettings::ShapeResult capsuleResult = capsule.Create();
        if (capsuleResult.HasError()) {
            Warn("Could not build a character capsule: {}", capsuleResult.GetError().c_str());
            return nullptr;
        }
        // Jolt treats the character position as the feet, so the capsule bottom sits on local y = 0.
        JPH::RotatedTranslatedShapeSettings lifted(JPH::Vec3(0.0f, height * 0.5f, 0.0f), JPH::Quat::sIdentity(), capsuleResult.Get());
        const JPH::ShapeSettings::ShapeResult result = lifted.Create();
        if (result.HasError()) {
            Warn("Could not build a character capsule: {}", result.GetError().c_str());
            return nullptr;
        }
        return result.Get();
    }

    void CreateCharacter(const Scene& scene, const Entity& entity) {
        if (!entity.character3D || !entity.transform) {
            return;
        }
        const Scene::WorldTransform world = scene.GetWorldTransform(entity.id);
        const glm::vec3 scale = AbsScale(world.scale);
        JPH::RefConst<JPH::Shape> shape = CharacterShape(*entity.character3D, scale);
        if (shape == nullptr) {
            return;
        }
        const float radius = std::max(entity.character3D->radius * std::max(scale.x, scale.z), 1.0e-3f);
        JPH::CharacterVirtualSettings settings;
        settings.mMaxSlopeAngle = JPH::DegreesToRadians(std::clamp(entity.character3D->maxSlopeDegrees, 0.0f, 89.0f));
        settings.mShape = shape;
        settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -radius);
        settings.mMass = std::max(entity.character3D->mass, 0.001f);
        settings.mMaxStrength = 100.0f;
        settings.mCharacterPadding = 0.02f;
        settings.mPenetrationRecoverySpeed = 1.0f;
        settings.mPredictiveContactDistance = 0.1f;
        CharacterRecord record;
        record.id = entity.id;
        record.spec = *entity.character3D;
        record.scale = scale;
        record.character = new JPH::CharacterVirtual(&settings, ToRVec(world.position), ToJolt(world.rotation), entity.id, &system);
        characters.push_back(std::move(record));
    }

    bool SameCharacter(const CharacterRecord& record, const Entity& entity, const glm::vec3& scale) const {
        return record.scale == scale && entity.character3D && record.spec == *entity.character3D;
    }

    void SyncCharacters(Scene& scene) {
        std::unordered_set<EntityId> live;
        for (const Entity& entity : scene.Entities()) {
            if (!entity.character3D || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            live.insert(entity.id);
            const glm::vec3 scale = AbsScale(scene.GetWorldTransform(entity.id).scale);
            CharacterRecord* record = FindCharacter(entity.id);
            if (record != nullptr && !SameCharacter(*record, entity, scale)) {
                characters.erase(
                    std::remove_if(characters.begin(), characters.end(), [&](const CharacterRecord& item) {
                        return item.id == entity.id;
                    }),
                    characters.end());
                record = nullptr;
            }
            if (record == nullptr) {
                CreateCharacter(scene, entity);
            }
        }
        std::erase_if(characters, [&](const CharacterRecord& record) { return !live.contains(record.id); });
    }

    void ReconcileBodies(Scene& scene) {
        std::unordered_set<EntityId> live;
        for (const Entity& entity : scene.Entities()) {
            if (!HasCollider3D(entity) || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            live.insert(entity.id);
            const glm::vec3 scale = AbsScale(scene.GetWorldTransform(entity.id).scale);
            Record* record = Find(entity.id);
            if (record != nullptr && !SameSpec(*record, entity, scale)) {
                glm::vec3 kept{0.0f};
                bool hadVelocity = false;
                if (!record->body.IsInvalid() && record->type == BodyType::Dynamic) {
                    kept = FromJolt(system.GetBodyInterface().GetLinearVelocity(record->body));
                    hadVelocity = true;
                }
                DestroyBody(system.GetBodyInterface(), *record);
                records.erase(
                    std::remove_if(records.begin(), records.end(), [&](const Record& item) { return item.id == entity.id; }),
                    records.end());
                if (hadVelocity && !velocities.contains(entity.id)) {
                    velocities.emplace(entity.id, kept);
                }
                record = nullptr;
            }
            if (record == nullptr) {
                CreateRecord(scene, entity);
            }
        }
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        for (Record& record : records) {
            if (!live.contains(record.id)) {
                DestroyBody(bodies, record);
            }
        }
        std::erase_if(records, [&](const Record& record) { return !live.contains(record.id); });
    }

    glm::vec3 WorldPoint(const Scene::WorldTransform& world, const glm::vec3& local) const {
        return world.position + world.rotation * (local * world.scale);
    }

    glm::vec3 WorldDirection(const Scene::WorldTransform& world, glm::vec3 local) const {
        glm::vec3 direction = world.rotation * local;
        if (glm::length(direction) < 1.0e-5f) {
            direction = glm::vec3(0.0f, 1.0f, 0.0f);
        }
        return glm::normalize(direction);
    }

    JPH::Constraint* CreateConstraint(const Joint3DComponent& spec, const Scene& scene, JPH::Body& bodyA, JPH::Body& bodyB) {
        const Scene::WorldTransform worldA = scene.GetWorldTransform(bodyA.GetUserData());
        const Scene::WorldTransform worldB = scene.GetWorldTransform(bodyB.GetUserData());
        const JPH::RVec3 pointA = ToRVec(WorldPoint(worldA, spec.localAnchorA));
        const JPH::RVec3 pointB = ToRVec(WorldPoint(worldB, spec.localAnchorB));
        const JPH::Vec3 axis = ToJolt(WorldDirection(worldA, spec.localAxis));
        const glm::vec3 side = [&] {
            const glm::vec3 direction = FromJolt(axis);
            const glm::vec3 helper = std::abs(direction.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            return glm::normalize(glm::cross(direction, helper));
        }();
        const JPH::Vec3 normal = ToJolt(side);
        switch (spec.type) {
        case Joint3DType::Hinge: {
            JPH::HingeConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::WorldSpace;
            settings.mPoint1 = pointA;
            settings.mPoint2 = pointB;
            settings.mHingeAxis1 = axis;
            settings.mHingeAxis2 = axis;
            settings.mNormalAxis1 = normal;
            settings.mNormalAxis2 = normal;
            if (spec.enableLimit && spec.lowerLimit < spec.upperLimit) {
                settings.mLimitsMin = std::clamp(std::min(spec.lowerLimit, 0.0f), -JPH::JPH_PI, 0.0f);
                settings.mLimitsMax = std::clamp(std::max(spec.upperLimit, 0.0f), 0.0f, JPH::JPH_PI);
            }
            if (spec.enableMotor) {
                settings.mMotorSettings.SetTorqueLimit(std::abs(spec.maxMotorTorque));
            }
            JPH::Constraint* constraint = settings.Create(bodyA, bodyB);
            if (spec.enableMotor && constraint != nullptr) {
                auto* hinge = static_cast<JPH::HingeConstraint*>(constraint);
                hinge->SetMotorState(JPH::EMotorState::Velocity);
                hinge->SetTargetAngularVelocity(spec.motorSpeed);
            }
            return constraint;
        }
        case Joint3DType::Slider: {
            JPH::SliderConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::WorldSpace;
            settings.mPoint1 = pointA;
            settings.mPoint2 = pointB;
            settings.mSliderAxis1 = axis;
            settings.mSliderAxis2 = axis;
            settings.mNormalAxis1 = normal;
            settings.mNormalAxis2 = normal;
            if (spec.enableLimit && spec.lowerLimit < spec.upperLimit) {
                settings.mLimitsMin = std::min(spec.lowerLimit, 0.0f);
                settings.mLimitsMax = std::max(spec.upperLimit, 0.0f);
            }
            if (spec.enableMotor) {
                settings.mMotorSettings.SetForceLimit(std::abs(spec.maxMotorTorque));
            }
            JPH::Constraint* constraint = settings.Create(bodyA, bodyB);
            if (spec.enableMotor && constraint != nullptr) {
                auto* slider = static_cast<JPH::SliderConstraint*>(constraint);
                slider->SetMotorState(JPH::EMotorState::Velocity);
                slider->SetTargetVelocity(spec.motorSpeed);
            }
            return constraint;
        }
        case Joint3DType::Point: {
            JPH::PointConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::WorldSpace;
            settings.mPoint1 = pointA;
            settings.mPoint2 = pointB;
            return settings.Create(bodyA, bodyB);
        }
        case Joint3DType::Fixed: {
            JPH::FixedConstraintSettings settings;
            settings.mSpace = JPH::EConstraintSpace::WorldSpace;
            settings.mAutoDetectPoint = false;
            settings.mPoint1 = pointA;
            settings.mPoint2 = pointB;
            settings.mAxisX1 = normal;
            settings.mAxisY1 = axis;
            settings.mAxisX2 = normal;
            settings.mAxisY2 = axis;
            return settings.Create(bodyA, bodyB);
        }
        }
        return nullptr;
    }

    void ReconcileJoints(Scene& scene) {
        std::unordered_set<EntityId> live;
        ignored.clear();
        const JPH::BodyLockInterface& locks = system.GetBodyLockInterface();
        for (const Entity& entity : scene.Entities()) {
            if (!entity.joint3D || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            const Joint3DComponent& spec = *entity.joint3D;
            if (spec.connectedEntity == kNullEntity || spec.connectedEntity == entity.id) {
                continue;
            }
            const Record* first = Find(entity.id);
            const Record* second = Find(spec.connectedEntity);
            if (first == nullptr || second == nullptr || first->body.IsInvalid() || second->body.IsInvalid()) {
                continue;
            }
            live.insert(entity.id);
            if (!spec.collideConnected) {
                ignored.insert(MakePair(first->body, second->body));
            }
            JointRecord* existing = nullptr;
            for (JointRecord& joint : joints) {
                if (joint.id == entity.id) {
                    existing = &joint;
                    break;
                }
            }
            const bool same = existing != nullptr && existing->constraint != nullptr && existing->spec == spec &&
                existing->bodyA == first->body && existing->bodyB == second->body;
            if (same) {
                continue;
            }
            if (existing != nullptr) {
                DestroyJoint(*existing);
                joints.erase(
                    std::remove_if(joints.begin(), joints.end(), [&](const JointRecord& item) { return item.id == entity.id; }),
                    joints.end());
            }
            const JPH::BodyID idA = first->body;
            const JPH::BodyID idB = second->body;
            const bool swap = idB.GetIndex() < idA.GetIndex();
            JPH::BodyLockWrite lock1(locks, swap ? idB : idA);
            JPH::BodyLockWrite lock2(locks, swap ? idA : idB);
            if (!lock1.Succeeded() || !lock2.Succeeded()) {
                continue;
            }
            JPH::Body& bodyA = idA == lock1.GetBody().GetID() ? lock1.GetBody() : lock2.GetBody();
            JPH::Body& bodyB = idB == lock1.GetBody().GetID() ? lock1.GetBody() : lock2.GetBody();
            JPH::Constraint* constraint = CreateConstraint(spec, scene, bodyA, bodyB);
            if (constraint == nullptr) {
                continue;
            }
            system.AddConstraint(constraint);
            JointRecord created;
            created.id = entity.id;
            created.constraint = constraint;
            created.spec = spec;
            created.bodyA = idA;
            created.bodyB = idB;
            joints.push_back(created);
        }
        for (JointRecord& joint : joints) {
            if (!live.contains(joint.id)) {
                DestroyJoint(joint);
            }
        }
        std::erase_if(joints, [&](const JointRecord& joint) { return joint.constraint == nullptr || !live.contains(joint.id); });
    }

    void SyncRecord(Scene& scene, Record& record) {
        const Entity* entity = scene.Find(record.id);
        if (entity == nullptr || !entity->transform || record.body.IsInvalid()) {
            return;
        }
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        const Scene::WorldTransform pose = scene.GetWorldTransform(record.id);
        const bool teleported = teleports.contains(record.id);
        if (record.type == BodyType::Kinematic) {
            bodies.MoveKinematic(record.body, ToRVec(pose.position), ToJolt(pose.rotation), fixedDeltaTime);
        } else if (record.type == BodyType::Static || teleported) {
            bodies.SetPositionAndRotation(
                record.body,
                ToRVec(pose.position),
                ToJolt(pose.rotation),
                JPH::EActivation::Activate);
        }
        if (const auto pending = velocities.find(record.id); pending != velocities.end()) {
            bodies.SetLinearVelocity(record.body, ToJolt(pending->second));
        }
        if (const auto pending = angularVelocities.find(record.id); pending != angularVelocities.end()) {
            bodies.SetAngularVelocity(record.body, ToJolt(pending->second));
        }
        if (const auto pending = impulses.find(record.id); pending != impulses.end()) {
            bodies.AddImpulse(record.body, ToJolt(pending->second));
        }
        if (const auto pending = forces.find(record.id); pending != forces.end()) {
            bodies.AddForce(record.body, ToJolt(pending->second));
        }
    }

    void Reconcile(Scene& scene) {
        ReconcileBodies(scene);
        SyncCharacters(scene);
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

    void PushContact(const JPH::Body& first, const JPH::Body& second, const JPH::ContactManifold& manifold, bool enter) {
        const EntityId a = static_cast<EntityId>(first.GetUserData());
        const EntityId b = static_cast<EntityId>(second.GetUserData());
        if (a == kNullEntity || b == kNullEntity || a == b) {
            return;
        }
        Touch touch;
        touch.a = a;
        touch.b = b;
        touch.enter = enter;
        touch.isSensor = first.IsSensor() || second.IsSensor();
        const JPH::Vec3 normal = -manifold.mWorldSpaceNormal;
        touch.normal = FromJolt(normal);
        if (manifold.mRelativeContactPointsOn1.size() > 0) {
            touch.point = FromJolt(JPH::Vec3(manifold.GetWorldSpaceContactPointOn1(0)));
        }
        contacts.push_back(touch);
    }

    void PushRemoved(const JPH::SubShapeIDPair& pair) {
        const auto first = bodyEntities.find(BodyKey(pair.GetBody1ID()));
        const auto second = bodyEntities.find(BodyKey(pair.GetBody2ID()));
        if (first == bodyEntities.end() || second == bodyEntities.end()) {
            return;
        }
        Touch touch;
        touch.a = first->second;
        touch.b = second->second;
        touch.enter = false;
        if (touch.a == kNullEntity || touch.b == kNullEntity || touch.a == touch.b) {
            return;
        }
        const Record* recordA = Find(touch.a);
        const Record* recordB = Find(touch.b);
        touch.isSensor = (recordA != nullptr && recordA->sensor) || (recordB != nullptr && recordB->sensor);
        contacts.push_back(touch);
    }

    void NoteDynamicPoses(bool advance) {
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        for (Record& record : records) {
            if (record.type != BodyType::Dynamic || record.body.IsInvalid()) {
                continue;
            }
            const JPH::RMat44 world = bodies.GetWorldTransform(record.body);
            const glm::vec3 position = FromJolt(JPH::Vec3(world.GetTranslation()));
            const glm::quat rotation = FromJolt(world.GetQuaternion());
            if (!advance || !record.stepSampled) {
                record.stepPrevPos = position;
                record.stepPrevRot = rotation;
                record.stepCurrPos = position;
                record.stepCurrRot = rotation;
                record.stepSampled = true;
                continue;
            }
            record.stepPrevPos = record.stepCurrPos;
            record.stepPrevRot = record.stepCurrRot;
            record.stepCurrPos = position;
            record.stepCurrRot = rotation;
        }
    }

    glm::mat4 PreviousWorld(const Scene& scene, EntityId id, int depth = 0) const {
        if (id == kNullEntity || depth > 64) {
            return glm::mat4(1.0f);
        }
        const Entity* entity = scene.Find(id);
        if (entity == nullptr || !entity->transform) {
            return glm::mat4(1.0f);
        }
        const glm::mat4 parent = PreviousWorld(scene, entity->parent, depth + 1);
        const TransformComponent& transform = *entity->transform;
        if (transform.smoothing == PoseSmoothing::Off) {
            return parent * LocalMatrix(transform);
        }
        TransformComponent previous = transform;
        previous.position = transform.previousPosition;
        previous.rotation = transform.previousRotation;
        return parent * LocalMatrix(previous);
    }

    void RememberWorld(const Scene& scene, Entity& entity, const glm::vec3& worldPos, const glm::quat& worldRot) const {
        glm::vec3 localPos = worldPos;
        glm::quat localRot = worldRot;
        if (entity.parent != kNullEntity) {
            const glm::mat4 parentWorld = PreviousWorld(scene, entity.parent);
            if (std::abs(glm::determinant(parentWorld)) < 1.0e-8f) {
                return;
            }
            const glm::mat4 world = glm::translate(glm::mat4(1.0f), worldPos) * glm::mat4_cast(worldRot) *
                glm::scale(glm::mat4(1.0f), entity.transform->scale);
            glm::vec3 scale{1.0f};
            DecomposeTransform(glm::inverse(parentWorld) * world, localPos, localRot, scale);
        }
        entity.transform->previousPosition = localPos;
        entity.transform->previousRotation = localRot;
        entity.transform->smoothing = PoseSmoothing::Physics3D;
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

    void WriteBodyPoses(Scene& scene, int steps) {
        JPH::BodyInterface& bodies = system.GetBodyInterface();
        std::vector<Record*> ordered;
        ordered.reserve(records.size());
        for (Record& record : records) {
            if (record.type != BodyType::Dynamic || record.body.IsInvalid()) {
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
            if (steps > 0 && record->stepSampled) {
                RememberWorld(scene, *entity, record->stepPrevPos, record->stepPrevRot);
            }
            const JPH::RMat44 world = bodies.GetWorldTransform(record->body);
            const glm::vec3 position = FromJolt(JPH::Vec3(world.GetTranslation()));
            const glm::quat rotation = FromJolt(world.GetQuaternion());
            if (entity->parent == kNullEntity) {
                entity->transform->position = position;
                entity->transform->rotation = rotation;
                continue;
            }
            const Scene::WorldTransform current = scene.GetWorldTransform(record->id);
            const glm::mat4 matrix = glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) *
                glm::scale(glm::mat4(1.0f), current.scale);
            scene.SetWorldTransform(record->id, matrix);
        }
    }

    void StepCharacters(Scene& scene, float stepDt) {
        for (CharacterRecord& record : characters) {
            if (record.character == nullptr) {
                continue;
            }
            const Entity* entity = scene.Find(record.id);
            if (entity == nullptr || !entity->transform) {
                continue;
            }
            const Scene::WorldTransform pose = scene.GetWorldTransform(record.id);
            const glm::vec3 current = FromJolt(JPH::Vec3(record.character->GetPosition()));
            if (glm::length(current - pose.position) > 0.05f) {
                record.character->SetPosition(ToRVec(pose.position));
                record.character->SetRotation(ToJolt(pose.rotation));
            }
            const glm::vec3 desired = characterVelocities.contains(record.id) ? characterVelocities[record.id] : glm::vec3(0.0f);
            JPH::Vec3 velocity = record.character->GetLinearVelocity();
            velocity.SetX(desired.x);
            velocity.SetZ(desired.z);
            if (desired.y != 0.0f) {
                velocity.SetY(desired.y);
            }
            const bool grounded = record.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
            if (grounded && velocity.GetY() <= 0.0f) {
                velocity.SetY(0.0f);
            } else {
                velocity += ToJolt(gravity) * stepDt;
            }
            record.character->SetLinearVelocity(velocity);
            const Record* body = Find(record.id);
            const JPH::BodyID ignore = body != nullptr ? body->body : JPH::BodyID();
            MaskBodyFilter filter(record.spec.maskBits, record.spec.categoryBits, ignore);
            JPH::CharacterVirtual::ExtendedUpdateSettings update;
            const float step = std::max(record.spec.stepHeight, 0.0f);
            update.mStickToFloorStepDown = JPH::Vec3(0.0f, -step, 0.0f);
            update.mWalkStairsStepUp = JPH::Vec3(0.0f, step, 0.0f);
            record.character->ExtendedUpdate(
                stepDt,
                ToJolt(gravity),
                update,
                system.GetDefaultBroadPhaseLayerFilter(Layers::kMoving),
                system.GetDefaultLayerFilter(Layers::kMoving),
                filter,
                {},
                tempAllocator);
            record.grounded = record.character->GetGroundState() == JPH::CharacterBase::EGroundState::OnGround;
            record.groundNormal = FromJolt(record.character->GetGroundNormal());
            const glm::vec3 position = FromJolt(JPH::Vec3(record.character->GetPosition()));
            const glm::quat rotation = FromJolt(record.character->GetRotation());
            Entity* mutableEntity = scene.Find(record.id);
            if (mutableEntity == nullptr || !mutableEntity->transform) {
                continue;
            }
            mutableEntity->transform->previousPosition = mutableEntity->transform->position;
            mutableEntity->transform->previousRotation = mutableEntity->transform->rotation;
            mutableEntity->transform->smoothing = PoseSmoothing::Physics3D;
            if (entity->parent == kNullEntity) {
                mutableEntity->transform->position = position;
                mutableEntity->transform->rotation = rotation;
            } else {
                const glm::mat4 matrix = glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) *
                    glm::scale(glm::mat4(1.0f), pose.scale);
                scene.SetWorldTransform(record.id, matrix);
            }
        }
    }

    void Publish(EventBus* events) {
        if (events == nullptr) {
            return;
        }
        for (const Touch& touch : contacts) {
            events->Enqueue(CollisionEvent3D{touch.a, touch.b, touch.enter, touch.normal, touch.point, touch.isSensor});
            events->Enqueue(CollisionEvent3D{touch.b, touch.a, touch.enter, -touch.normal, touch.point, touch.isSensor});
        }
    }

    RayHit MakeRayHit(const JPH::RayCastResult& hit, const JPH::RRayCast& ray) const {
        RayHit result;
        JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID);
        if (!lock.Succeeded()) {
            return result;
        }
        const JPH::Body& body = lock.GetBody();
        result.hit = true;
        result.entity = static_cast<EntityId>(body.GetUserData());
        result.fraction = hit.mFraction;
        const JPH::RVec3 point = ray.GetPointOnRay(hit.mFraction);
        result.point = FromJolt(JPH::Vec3(point));
        result.normal = FromJolt(body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, point));
        return result;
    }

    RayHit MakeShapeHit(const JPH::ShapeCastResult& hit, const glm::vec3& origin, const glm::vec3& translation) const {
        RayHit result;
        JPH::BodyLockRead lock(system.GetBodyLockInterface(), hit.mBodyID2);
        if (!lock.Succeeded()) {
            return result;
        }
        result.hit = true;
        result.entity = static_cast<EntityId>(lock.GetBody().GetUserData());
        result.fraction = hit.mFraction;
        result.point = origin + translation * hit.mFraction;
        const JPH::Vec3 normal = hit.mPenetrationAxis;
        result.normal = normal.LengthSq() > 1.0e-8f ? FromJolt(normal.Normalized()) : glm::vec3(0.0f, 1.0f, 0.0f);
        return result;
    }
};

}  // namespace hyko

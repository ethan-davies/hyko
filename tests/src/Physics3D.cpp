#include "hyko/Behavior.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"

#include <cmath>
#include <filesystem>
#include <iostream>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

struct Probe : hyko::Behavior {
    int solidHits = 0;
    int triggerHits = 0;

    void OnCollisionEnter3D(hyko::Context&, const hyko::ContactInfo3D&) override { solidHits += 1; }
    void OnTriggerEnter3D(hyko::Context&, hyko::EntityId) override { triggerHits += 1; }
};

HYKO_BEHAVIOR(Probe, HYKO_FIELD(solidHits), HYKO_FIELD(triggerHits));
HYKO_EXPORT_BEHAVIORS();

void AddProbe(hyko::Scene& scene, hyko::ScriptRuntime& runtime, hyko::EntityId id) {
    hyko::ScriptComponent component;
    component.behavior = "Probe";
    CHECK(runtime.FillDefaults(component));
    CHECK(scene.AddScript(id, std::move(component)));
}

int FieldInt(const hyko::Entity& entity, const char* name) {
    for (const hyko::ScriptComponent& script : entity.scripts) {
        if (script.behavior != "Probe") {
            continue;
        }
        for (const hyko::ScriptField& field : script.fields) {
            if (field.name == name) {
                return field.integer;
            }
        }
    }
    return -1;
}

void CheckRest() {
    hyko::Scene scene;
    hyko::PhysicsWorld3D world;

    const hyko::EntityId platform = scene.CreateEntity("Platform");
    scene.Find(platform)->transform->position = glm::vec3(0.0f);
    CHECK(scene.AddComponent(platform, hyko::ComponentType::BoxCollider3D));
    scene.Find(platform)->boxCollider3D->halfExtents = {4.0f, 0.5f, 4.0f};

    const hyko::EntityId body = scene.CreateEntity("Body");
    scene.Find(body)->transform->position = glm::vec3(0.0f, 3.0f, 0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::BoxCollider3D));
    scene.Find(body)->boxCollider3D->halfExtents = {0.5f, 0.5f, 0.5f};
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody3D));

    for (int step = 0; step < 180; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }

    const float y = scene.Find(body)->transform->position.y;
    CHECK(y > 0.85f);
    CHECK(y < 1.4f);
    CHECK(std::abs(world.Velocity(body).y) < 0.5f);
}

void CheckQueries() {
    hyko::Scene scene;
    hyko::Physics3DSettings settings;
    settings.gravity = glm::vec3(0.0f);
    scene.SetPhysics3D(settings);
    hyko::PhysicsWorld3D world;

    const hyko::EntityId body = scene.CreateEntity("Target");
    CHECK(scene.AddComponent(body, hyko::ComponentType::SphereCollider3D));
    scene.Find(body)->sphereCollider3D->radius = 0.5f;
    scene.Find(body)->sphereCollider3D->categoryBits = hyko::PhysicsLayer3D::Projectile;
    scene.Find(body)->sphereCollider3D->maskBits = hyko::PhysicsLayer3D::All;

    world.Step(scene, 1.0f / 60.0f, nullptr);

    const hyko::PhysicsWorld3D::RayHit hit = world.Raycast({0.0f, 3.0f, 0.0f}, {0.0f, -6.0f, 0.0f});
    CHECK(hit.hit);
    CHECK(hit.entity == body);
    CHECK(hit.fraction > 0.0f);
    CHECK(hit.fraction < 1.0f);

    const hyko::PhysicsWorld3D::RayHit missed =
        world.Raycast({0.0f, 3.0f, 0.0f}, {0.0f, -6.0f, 0.0f}, hyko::PhysicsLayer3D::Player);
    CHECK(!missed.hit);

    const auto overlapped = world.OverlapSphere({0.0f, 0.0f, 0.0f}, 0.4f);
    CHECK(overlapped.size() == 1 && overlapped[0] == body);

    const hyko::PhysicsWorld3D::RayHit swept =
        world.SphereCast({0.0f, 2.0f, 0.0f}, 0.2f, {0.0f, -4.0f, 0.0f}, hyko::PhysicsLayer3D::Projectile);
    CHECK(swept.hit);
    CHECK(swept.entity == body);
}

void BindProbe(hyko::ScriptRuntime& runtime) {
    hyko::HykoRegisterApi api;
    api.user = &runtime;
    api.add = [](void* user, const hyko::HykoBehaviorDesc* desc) {
        static_cast<hyko::ScriptRuntime*>(user)->Register(*desc);
    };
    HykoRegister(&api);
}

void CheckContacts() {
    hyko::Scene scene;
    hyko::Physics3DSettings settings;
    settings.gravity = glm::vec3(0.0f);
    scene.SetPhysics3D(settings);
    hyko::PhysicsWorld3D world;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    services.physics3D = &world;
    runtime.Bind(std::move(services));
    BindProbe(runtime);

    const hyko::EntityId sensor = scene.CreateEntity("Sensor");
    CHECK(scene.AddComponent(sensor, hyko::ComponentType::BoxCollider3D));
    scene.Find(sensor)->boxCollider3D->halfExtents = {1.0f, 1.0f, 1.0f};
    scene.Find(sensor)->boxCollider3D->sensor = true;

    const hyko::EntityId visitor = scene.CreateEntity("Visitor");
    scene.Find(visitor)->transform->position = glm::vec3(0.2f, 0.0f, 0.0f);
    CHECK(scene.AddComponent(visitor, hyko::ComponentType::BoxCollider3D));
    scene.Find(visitor)->boxCollider3D->halfExtents = {0.4f, 0.4f, 0.4f};
    CHECK(scene.AddComponent(visitor, hyko::ComponentType::Rigidbody3D));
    AddProbe(scene, runtime, visitor);

    hyko::EventBus bus;
    int sensorEnters = 0;
    hyko::Subscription sensorSub = bus.Subscribe<hyko::CollisionEvent3D>([&](const hyko::CollisionEvent3D& event) {
        if (event.enter && event.self == visitor && event.isSensor) {
            sensorEnters += 1;
        }
    });

    runtime.Start();
    runtime.StepFixed(1.0f / 60.0f, &bus);
    runtime.PullFields(visitor);
    bus.Dispatch();
    CHECK(FieldInt(*scene.Find(visitor), "triggerHits") >= 1);
    CHECK(FieldInt(*scene.Find(visitor), "solidHits") == 0);
    CHECK(sensorEnters >= 1);
    runtime.Stop();

    hyko::Scene solidScene;
    solidScene.SetPhysics3D(settings);
    hyko::PhysicsWorld3D solidWorld;
    hyko::ScriptRuntime solidRuntime;
    hyko::ScriptRuntime::Services solidServices;
    solidServices.scene = &solidScene;
    solidServices.physics3D = &solidWorld;
    solidRuntime.Bind(std::move(solidServices));
    BindProbe(solidRuntime);

    const hyko::EntityId floor = solidScene.CreateEntity("Floor");
    CHECK(solidScene.AddComponent(floor, hyko::ComponentType::BoxCollider3D));
    solidScene.Find(floor)->boxCollider3D->halfExtents = {1.0f, 1.0f, 1.0f};

    const hyko::EntityId box = solidScene.CreateEntity("Box");
    solidScene.Find(box)->transform->position = glm::vec3(0.2f, 0.0f, 0.0f);
    CHECK(solidScene.AddComponent(box, hyko::ComponentType::BoxCollider3D));
    solidScene.Find(box)->boxCollider3D->halfExtents = {0.4f, 0.4f, 0.4f};
    CHECK(solidScene.AddComponent(box, hyko::ComponentType::Rigidbody3D));
    AddProbe(solidScene, solidRuntime, box);

    hyko::EventBus solidBus;
    int solidEnters = 0;
    hyko::Subscription solidSub = solidBus.Subscribe<hyko::CollisionEvent3D>([&](const hyko::CollisionEvent3D& event) {
        if (event.enter && event.self == box && !event.isSensor) {
            solidEnters += 1;
        }
    });

    solidRuntime.Start();
    solidRuntime.StepFixed(1.0f / 60.0f, &solidBus);
    solidRuntime.PullFields(box);
    solidBus.Dispatch();
    CHECK(FieldInt(*solidScene.Find(box), "solidHits") >= 1);
    CHECK(FieldInt(*solidScene.Find(box), "triggerHits") == 0);
    CHECK(solidEnters >= 1);
    solidRuntime.Stop();
}

void CheckCharacter() {
    hyko::Scene scene;
    hyko::PhysicsWorld3D world;

    const hyko::EntityId floor = scene.CreateEntity("Floor");
    CHECK(scene.AddComponent(floor, hyko::ComponentType::BoxCollider3D));
    scene.Find(floor)->boxCollider3D->halfExtents = {4.0f, 0.5f, 4.0f};

    const hyko::EntityId player = scene.CreateEntity("Player");
    scene.Find(player)->transform->position = glm::vec3(0.0f, 2.0f, 0.0f);
    CHECK(scene.AddComponent(player, hyko::ComponentType::CharacterController3D));

    for (int step = 0; step < 180; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }

    const float y = scene.Find(player)->transform->position.y;
    CHECK(world.CharacterGrounded(player));
    CHECK(y > 0.35f);
    CHECK(y < 0.9f);
    CHECK(world.CharacterGroundNormal(player).y > 0.5f);
}

void CheckInterpolation() {
    hyko::Scene scene;
    hyko::Physics3DSettings settings;
    settings.gravity = glm::vec3(0.0f);
    scene.SetPhysics3D(settings);
    hyko::PhysicsWorld3D world;

    const hyko::EntityId body = scene.CreateEntity("Body");
    scene.Find(body)->transform->position = glm::vec3(0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::BoxCollider3D));
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody3D));
    world.Step(scene, 1.0f / 60.0f, nullptr);
    world.SetVelocity(body, {60.0f, 0.0f, 0.0f});
    const glm::vec3 before = scene.Find(body)->transform->position;
    world.Step(scene, 1.0f / 60.0f, nullptr);
    const glm::vec3 after = scene.Find(body)->transform->position;
    CHECK(std::abs(after.x - before.x) > 0.5f);
    CHECK(world.InterpolationAlpha() >= 0.0f && world.InterpolationAlpha() <= 1.0f);

    scene.SetPoseInterpolation(-1.0f, 0.0f);
    const hyko::Scene::WorldTransform atStart = scene.GetWorldTransform(body);
    scene.SetPoseInterpolation(-1.0f, 1.0f);
    const hyko::Scene::WorldTransform atEnd = scene.GetWorldTransform(body);
    scene.SetPoseInterpolation(-1.0f, 0.5f);
    const hyko::Scene::WorldTransform midway = scene.GetWorldTransform(body);
    CHECK(std::abs(atStart.position.x - before.x) < 0.05f);
    CHECK(std::abs(atEnd.position.x - after.x) < 0.001f);
    CHECK(std::abs(midway.position.x - (before.x + after.x) * 0.5f) < 0.05f);
    CHECK(std::abs(scene.Find(body)->transform->position.x - after.x) < 0.001f);

    scene.Find(body)->transform->position = glm::vec3(40.0f, 0.0f, 0.0f);
    world.Teleport(scene, body);
    scene.SetPoseInterpolation(-1.0f, 0.0f);
    const hyko::Scene::WorldTransform teleported = scene.GetWorldTransform(body);
    CHECK(std::abs(teleported.position.x - 40.0f) < 0.001f);
    CHECK(std::abs(scene.Find(body)->transform->position.x - 40.0f) < 0.001f);
}

void CheckRoundTrip() {
    hyko::Scene scene;
    hyko::Physics3DSettings settings;
    settings.gravity = glm::vec3(1.0f, -8.0f, 0.5f);
    settings.fixedDeltaTime = 1.0f / 50.0f;
    scene.SetPhysics3D(settings);

    const hyko::EntityId id = scene.CreateEntity("Crate");
    CHECK(scene.AddComponent(id, hyko::ComponentType::BoxCollider3D));
    scene.Find(id)->boxCollider3D->halfExtents = {1.25f, 0.4f, 0.75f};
    scene.Find(id)->boxCollider3D->friction = 0.6f;
    scene.Find(id)->boxCollider3D->categoryBits = hyko::PhysicsLayer3D::Enemy;

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-physics3d-roundtrip.hyko";
    const glm::vec4 color(0.1f, 0.2f, 0.3f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, {}, color));

    hyko::Scene loaded;
    glm::vec4 loadedColor(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, loadedColor));
    const hyko::Entity* entity = loaded.Find(id);
    CHECK(entity != nullptr && entity->boxCollider3D.has_value());
    if (entity != nullptr && entity->boxCollider3D) {
        CHECK(std::abs(entity->boxCollider3D->halfExtents.x - 1.25f) < 0.001f);
        CHECK(std::abs(entity->boxCollider3D->halfExtents.y - 0.4f) < 0.001f);
        CHECK(std::abs(entity->boxCollider3D->friction - 0.6f) < 0.001f);
        CHECK(entity->boxCollider3D->categoryBits == hyko::PhysicsLayer3D::Enemy);
    }
    CHECK(std::abs(loaded.Physics3D().gravity.y - (-8.0f)) < 0.001f);
    CHECK(std::abs(loaded.Physics3D().gravity.x - 1.0f) < 0.001f);
    CHECK(std::abs(loaded.Physics3D().fixedDeltaTime - (1.0f / 50.0f)) < 0.0001f);
    std::filesystem::remove(path);
}

void CheckJoints3D() {
    // Fixed joint holds an offset even under gravity.
    {
        hyko::Scene scene;
        hyko::PhysicsWorld3D world;

        const hyko::EntityId anchor = scene.CreateEntity("Anchor");
        scene.Find(anchor)->transform->position = glm::vec3(0.0f, 5.0f, 0.0f);
        CHECK(scene.AddComponent(anchor, hyko::ComponentType::BoxCollider3D));

        const hyko::EntityId attached = scene.CreateEntity("Attached");
        scene.Find(attached)->transform->position = glm::vec3(2.0f, 5.0f, 0.0f);
        CHECK(scene.AddComponent(attached, hyko::ComponentType::BoxCollider3D));
        CHECK(scene.AddComponent(attached, hyko::ComponentType::Rigidbody3D));
        CHECK(scene.AddComponent(attached, hyko::ComponentType::Joint3D));
        hyko::Joint3DComponent& joint = *scene.Find(attached)->joint3D;
        joint.type = hyko::Joint3DType::Fixed;
        joint.connectedEntity = anchor;
        joint.localAnchorA = glm::vec3(-2.0f, 0.0f, 0.0f);

        for (int step = 0; step < 60; ++step) {
            world.Step(scene, 1.0f / 60.0f, nullptr);
        }
        const glm::vec3 pos = scene.Find(attached)->transform->position;
        CHECK(std::abs(pos.x - 2.0f) < 0.1f);
        CHECK(std::abs(pos.y - 5.0f) < 0.1f);
        CHECK(std::abs(pos.z) < 0.1f);
    }

    // Point joint keeps the body at a constant distance from the anchor.
    {
        hyko::Scene scene;
        hyko::PhysicsWorld3D world;

        const hyko::EntityId anchor = scene.CreateEntity("Pivot");
        scene.Find(anchor)->transform->position = glm::vec3(0.0f, 5.0f, 0.0f);
        CHECK(scene.AddComponent(anchor, hyko::ComponentType::SphereCollider3D));

        const hyko::EntityId bob = scene.CreateEntity("Bob");
        scene.Find(bob)->transform->position = glm::vec3(2.0f, 5.0f, 0.0f);
        CHECK(scene.AddComponent(bob, hyko::ComponentType::SphereCollider3D));
        CHECK(scene.AddComponent(bob, hyko::ComponentType::Rigidbody3D));
        CHECK(scene.AddComponent(bob, hyko::ComponentType::Joint3D));
        hyko::Joint3DComponent& joint = *scene.Find(bob)->joint3D;
        joint.type = hyko::Joint3DType::Point;
        joint.connectedEntity = anchor;
        joint.localAnchorA = glm::vec3(-2.0f, 0.0f, 0.0f);
        joint.localAnchorB = glm::vec3(0.0f);

        for (int step = 0; step < 60; ++step) {
            world.Step(scene, 1.0f / 60.0f, nullptr);
        }
        const float dist = glm::length(scene.Find(bob)->transform->position - glm::vec3(0.0f, 5.0f, 0.0f));
        CHECK(dist > 1.7f && dist < 2.3f);
    }

    // Slider with limits stays on its X axis.
    {
        hyko::Scene scene;
        hyko::Physics3DSettings settings;
        settings.gravity = glm::vec3(0.0f);
        scene.SetPhysics3D(settings);
        hyko::PhysicsWorld3D world;

        const hyko::EntityId rail = scene.CreateEntity("Rail");
        CHECK(scene.AddComponent(rail, hyko::ComponentType::BoxCollider3D));

        const hyko::EntityId carriage = scene.CreateEntity("Carriage");
        CHECK(scene.AddComponent(carriage, hyko::ComponentType::BoxCollider3D));
        CHECK(scene.AddComponent(carriage, hyko::ComponentType::Rigidbody3D));
        CHECK(scene.AddComponent(carriage, hyko::ComponentType::Joint3D));
        hyko::Joint3DComponent& joint = *scene.Find(carriage)->joint3D;
        joint.type = hyko::Joint3DType::Slider;
        joint.connectedEntity = rail;
        joint.localAxis = glm::vec3(1.0f, 0.0f, 0.0f);
        joint.enableLimit = true;
        joint.lowerLimit = -1.0f;
        joint.upperLimit = 1.0f;

        world.Step(scene, 1.0f / 60.0f, nullptr);
        world.SetVelocity(carriage, glm::vec3(10.0f, 5.0f, 5.0f));
        for (int step = 0; step < 60; ++step) {
            world.Step(scene, 1.0f / 60.0f, nullptr);
        }
        const glm::vec3 pos = scene.Find(carriage)->transform->position;
        CHECK(pos.x >= -1.15f && pos.x <= 1.15f);
        CHECK(std::abs(pos.y) < 0.15f);
        CHECK(std::abs(pos.z) < 0.15f);
    }

    // Hinge rotates around its axis without translating off the anchor.
    {
        hyko::Scene scene;
        hyko::Physics3DSettings settings;
        settings.gravity = glm::vec3(0.0f);
        scene.SetPhysics3D(settings);
        hyko::PhysicsWorld3D world;

        const hyko::EntityId frame = scene.CreateEntity("Frame");
        CHECK(scene.AddComponent(frame, hyko::ComponentType::BoxCollider3D));

        const hyko::EntityId door = scene.CreateEntity("Door");
        CHECK(scene.AddComponent(door, hyko::ComponentType::BoxCollider3D));
        CHECK(scene.AddComponent(door, hyko::ComponentType::Rigidbody3D));
        CHECK(scene.AddComponent(door, hyko::ComponentType::Joint3D));
        hyko::Joint3DComponent& joint = *scene.Find(door)->joint3D;
        joint.type = hyko::Joint3DType::Hinge;
        joint.connectedEntity = frame;
        joint.localAxis = glm::vec3(0.0f, 1.0f, 0.0f);

        world.Step(scene, 1.0f / 60.0f, nullptr);
        const glm::quat initialRot = scene.Find(door)->transform->rotation;
        world.SetAngularVelocity(door, glm::vec3(0.0f, 4.0f, 0.0f));
        for (int step = 0; step < 30; ++step) {
            world.Step(scene, 1.0f / 60.0f, nullptr);
        }
        const glm::vec3 pos = scene.Find(door)->transform->position;
        const glm::quat finalRot = scene.Find(door)->transform->rotation;
        CHECK(glm::length(pos) < 0.15f);
        CHECK(std::abs(glm::dot(initialRot, finalRot)) < 0.99f);
    }
}

void CheckShapes3D() {
    auto dropSphereOn = [](auto addFloorCollider) {
        hyko::Scene scene;
        hyko::PhysicsWorld3D world;

        const hyko::EntityId floor = scene.CreateEntity("Floor");
        addFloorCollider(scene, floor);

        const hyko::EntityId ball = scene.CreateEntity("Ball");
        scene.Find(ball)->transform->position = glm::vec3(0.0f, 3.0f, 0.0f);
        CHECK(scene.AddComponent(ball, hyko::ComponentType::SphereCollider3D));
        scene.Find(ball)->sphereCollider3D->radius = 0.4f;
        CHECK(scene.AddComponent(ball, hyko::ComponentType::Rigidbody3D));

        for (int step = 0; step < 180; ++step) {
            world.Step(scene, 1.0f / 60.0f, nullptr);
        }
        const float y = scene.Find(ball)->transform->position.y;
        CHECK(y > 0.5f && y < 1.6f);
        CHECK(std::abs(world.Velocity(ball).y) < 0.5f);
    };

    dropSphereOn([](hyko::Scene& scene, hyko::EntityId floor) {
        CHECK(scene.AddComponent(floor, hyko::ComponentType::CapsuleCollider3D));
        scene.Find(floor)->capsuleCollider3D->radius = 0.5f;
        scene.Find(floor)->capsuleCollider3D->height = 1.2f;
    });

    dropSphereOn([](hyko::Scene& scene, hyko::EntityId floor) {
        CHECK(scene.AddComponent(floor, hyko::ComponentType::ConvexHullCollider3D));
        scene.Find(floor)->convexHullCollider3D->fromMesh = false;
    });

    dropSphereOn([](hyko::Scene& scene, hyko::EntityId floor) {
        CHECK(scene.AddComponent(floor, hyko::ComponentType::MeshCollider3D));
        scene.Find(floor)->meshCollider3D->primitive = hyko::MeshPrimitive::Cube;
    });
}

void CheckRaycastAllAndOverlapBox3D() {
    hyko::Scene scene;
    hyko::Physics3DSettings settings;
    settings.gravity = glm::vec3(0.0f);
    scene.SetPhysics3D(settings);
    hyko::PhysicsWorld3D world;

    const hyko::EntityId nearSphere = scene.CreateEntity("Near");
    scene.Find(nearSphere)->transform->position = glm::vec3(0.0f, 0.0f, 0.0f);
    CHECK(scene.AddComponent(nearSphere, hyko::ComponentType::SphereCollider3D));
    scene.Find(nearSphere)->sphereCollider3D->radius = 0.5f;

    const hyko::EntityId farSphere = scene.CreateEntity("Far");
    scene.Find(farSphere)->transform->position = glm::vec3(3.0f, 0.0f, 0.0f);
    CHECK(scene.AddComponent(farSphere, hyko::ComponentType::SphereCollider3D));
    scene.Find(farSphere)->sphereCollider3D->radius = 0.5f;

    world.Step(scene, 1.0f / 60.0f, nullptr);

    const auto hits = world.RaycastAll({-2.0f, 0.0f, 0.0f}, {8.0f, 0.0f, 0.0f});
    CHECK(hits.size() == 2);
    if (hits.size() == 2) {
        CHECK(hits[0].entity == nearSphere);
        CHECK(hits[1].entity == farSphere);
    }

    const auto both = world.OverlapBox({1.5f, 0.0f, 0.0f}, {2.5f, 1.0f, 1.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    CHECK(both.size() == 2);

    const auto onlyNear = world.OverlapBox({0.0f, 0.0f, 0.0f}, {0.8f, 1.0f, 1.0f}, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    CHECK(onlyNear.size() == 1 && onlyNear[0] == nearSphere);
}

}  // namespace

int main() {
    CheckRest();
    CheckQueries();
    CheckContacts();
    CheckCharacter();
    CheckRoundTrip();
    CheckInterpolation();
    CheckJoints3D();
    CheckShapes3D();
    CheckRaycastAllAndOverlapBox3D();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " physics3d checks failed\n";
        return 1;
    }
    std::cout << "physics3d ok\n";
    return 0;
}

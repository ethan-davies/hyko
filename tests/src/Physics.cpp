#include "hyko/Behavior.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/Scene.h"
#include "hyko/ScriptRuntime.h"

#include <cmath>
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

struct Bumper : hyko::Behavior {
    int hits = 0;
    int contact2DHits = 0;
    int triggerHits = 0;
    float lastNormalY = 0.0f;

    void OnCollisionEnter(hyko::Context&, hyko::EntityId) override { hits += 1; }
    void OnCollisionEnter2D(hyko::Context&, const hyko::ContactInfo2D& contact) override {
        contact2DHits += 1;
        lastNormalY = contact.normal.y;
    }
    void OnTriggerEnter2D(hyko::Context&, hyko::EntityId) override { triggerHits += 1; }
};

HYKO_BEHAVIOR(Bumper, HYKO_FIELD(hits), HYKO_FIELD(contact2DHits), HYKO_FIELD(triggerHits), HYKO_FIELD(lastNormalY));
HYKO_EXPORT_BEHAVIORS();

void AddBumper(hyko::Scene& scene, hyko::ScriptRuntime& runtime, hyko::EntityId id) {
    hyko::ScriptComponent component;
    component.behavior = "Bumper";
    CHECK(runtime.FillDefaults(component));
    CHECK(scene.AddScript(id, std::move(component)));
}

const hyko::ScriptField* FindHits(const hyko::Entity& entity) {
    for (const hyko::ScriptComponent& script : entity.scripts) {
        if (script.behavior != "Bumper") {
            continue;
        }
        for (const hyko::ScriptField& field : script.fields) {
            if (field.name == "hits") {
                return &field;
            }
        }
    }
    return nullptr;
}

void CheckRestAndRay() {
    hyko::Scene scene;
    hyko::PhysicsWorld world;

    const hyko::EntityId platform = scene.CreateEntity("Platform");
    scene.Find(platform)->transform->position = glm::vec3(0.0f);
    CHECK(scene.AddComponent(platform, hyko::ComponentType::BoxCollider));
    scene.Find(platform)->collider->halfExtents = {4.0f, 0.5f};

    const hyko::EntityId body = scene.CreateEntity("Body");
    scene.Find(body)->transform->position = glm::vec3(0.0f, 3.0f, 0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::BoxCollider));
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody));

    for (int step = 0; step < 180; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }

    const float y = scene.Find(body)->transform->position.y;
    CHECK(y > 0.75f);
    CHECK(y < 1.35f);
    CHECK(std::abs(world.Velocity(body).y) < 0.5f);

    const hyko::PhysicsWorld::RayHit hit = world.Raycast({0.0f, 5.0f}, {0.0f, -8.0f});
    CHECK(hit.hit);
    CHECK(hit.entity == body);
    CHECK(hit.point.y > 1.0f);
    CHECK(hit.fraction > 0.0f);
    CHECK(hit.fraction < 1.0f);
}

void CheckOneWay() {
    hyko::Scene scene;
    hyko::PhysicsWorld world;

    const hyko::EntityId platform = scene.CreateEntity("Platform");
    scene.Find(platform)->transform->position = glm::vec3(0.0f);
    CHECK(scene.AddComponent(platform, hyko::ComponentType::BoxCollider));
    scene.Find(platform)->collider->halfExtents = {3.0f, 0.25f};
    scene.Find(platform)->collider->oneWay = true;

    const hyko::EntityId body = scene.CreateEntity("Body");
    scene.Find(body)->transform->position = glm::vec3(0.0f, -1.5f, 0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::BoxCollider));
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody));
    world.SetVelocity(body, {0.0f, 15.0f});

    float maxY = -10.0f;
    for (int step = 0; step < 90; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
        maxY = std::max(maxY, scene.Find(body)->transform->position.y);
    }
    CHECK(maxY > 1.0f);

    for (int step = 0; step < 240; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }
    const float y = scene.Find(body)->transform->position.y;
    CHECK(y > 0.45f);
    CHECK(y < 1.15f);
}

void CheckCollisionEvent() {
    hyko::Scene scene;
    hyko::PhysicsWorld world;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    services.physics = &world;
    runtime.Bind(std::move(services));
    hyko::HykoRegisterApi api;
    api.user = &runtime;
    api.add = [](void* user, const hyko::HykoBehaviorDesc* desc) {
        static_cast<hyko::ScriptRuntime*>(user)->Register(*desc);
    };
    HykoRegister(&api);

    const hyko::EntityId platform = scene.CreateEntity("Platform");
    CHECK(scene.AddComponent(platform, hyko::ComponentType::BoxCollider));
    scene.Find(platform)->collider->halfExtents = {2.0f, 0.5f};

    const hyko::EntityId body = scene.CreateEntity("Body");
    scene.Find(body)->transform->position = glm::vec3(0.0f, 0.2f, 0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::BoxCollider));
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody));
    AddBumper(scene, runtime, body);

    hyko::EventBus bus;
    int enters = 0;
    hyko::Subscription subscription = bus.Subscribe<hyko::CollisionEvent>([&](const hyko::CollisionEvent& event) {
        if (event.enter && event.self == body) {
            enters += 1;
        }
    });

    runtime.Start();
    for (int step = 0; step < 3; ++step) {
        world.Step(scene, 1.0f / 60.0f, &bus);
        runtime.DispatchPhysics();
    }
    runtime.PullFields(body);
    bus.Dispatch();

    const hyko::ScriptField* hits = FindHits(*scene.Find(body));
    CHECK(hits != nullptr && hits->integer >= 1);
    CHECK(enters >= 1);
    runtime.Stop();
}

void CheckConfigurableGravity() {
    hyko::Scene scene;
    hyko::Physics2DSettings settings;
    settings.gravity = glm::vec2(0.0f, 0.0f);
    scene.SetPhysics2D(settings);

    hyko::PhysicsWorld world;
    const hyko::EntityId body = scene.CreateEntity("Floater");
    scene.Find(body)->transform->position = glm::vec3(0.0f, 5.0f, 0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::CircleCollider2D));
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody));

    for (int step = 0; step < 30; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }
    CHECK(std::abs(scene.Find(body)->transform->position.y - 5.0f) < 0.01f);

    world.SetGravity(glm::vec2(0.0f, -20.0f));
    for (int step = 0; step < 30; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }
    CHECK(scene.Find(body)->transform->position.y < 3.0f);
}

void CheckTilemapAutoColliders() {
    hyko::Scene scene;
    hyko::PhysicsWorld world;

    const hyko::EntityId mapId = scene.CreateEntity("Map");
    CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
    hyko::TilemapComponent& tm = *scene.Find(mapId)->tilemap;
    tm.Resize(4, 2);
    tm.tileSize = 1.0f;
    tm.generateColliders = true;
    for (int x = 0; x < 4; ++x) {
        tm.Set(x, 0, 0);
    }

    const hyko::EntityId ball = scene.CreateEntity("Ball");
    scene.Find(ball)->transform->position = glm::vec3(2.0f, 3.0f, 0.0f);
    CHECK(scene.AddComponent(ball, hyko::ComponentType::CircleCollider2D));
    scene.Find(ball)->circleCollider->radius = 0.4f;
    CHECK(scene.AddComponent(ball, hyko::ComponentType::Rigidbody));

    for (int step = 0; step < 180; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }
    const float y = scene.Find(ball)->transform->position.y;
    CHECK(y > 1.2f);
    CHECK(y < 1.6f);
}

void CheckTilemapColliderGeneration() {
    // 1. Solid 4x2 block merges into one shape (single hit for a ray crossing multiple cells).
    {
        hyko::Scene scene;
        hyko::PhysicsWorld world;
        const hyko::EntityId mapId = scene.CreateEntity("MergedMap");
        CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
        hyko::TilemapComponent& tm = *scene.Find(mapId)->tilemap;
        tm.Resize(4, 2);
        tm.tileSize = 1.0f;
        tm.generateColliders = true;
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 4; ++x) {
                tm.Set(x, y, 1);
            }
        }
        world.Step(scene, 1.0f / 60.0f, nullptr);
        const auto hits = world.RaycastAll({-1.0f, 1.0f}, {6.0f, 0.0f});
        CHECK(hits.size() == 1);
        if (hits.size() == 1) {
            CHECK(hits[0].entity == mapId);
        }
    }

    // 2. Two solid cells with a gap return two hits; a ray through the gap misses.
    {
        hyko::Scene scene;
        hyko::PhysicsWorld world;
        const hyko::EntityId mapId = scene.CreateEntity("GapMap");
        CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
        hyko::TilemapComponent& tm = *scene.Find(mapId)->tilemap;
        tm.Resize(3, 1);
        tm.tileSize = 1.0f;
        tm.generateColliders = true;
        tm.Set(0, 0, 1);
        tm.Set(2, 0, 1);
        world.Step(scene, 1.0f / 60.0f, nullptr);

        const auto hits = world.RaycastAll({-1.0f, 0.5f}, {5.0f, 0.0f});
        CHECK(hits.size() == 2);
        const auto gapRay = world.Raycast({1.5f, 3.0f}, {0.0f, -6.0f});
        CHECK(!gapRay.hit);
    }

    // 3. generateColliders = false produces no hit.
    {
        hyko::Scene scene;
        hyko::PhysicsWorld world;
        const hyko::EntityId mapId = scene.CreateEntity("DisabledMap");
        CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
        hyko::TilemapComponent& tm = *scene.Find(mapId)->tilemap;
        tm.Resize(2, 2);
        tm.tileSize = 1.0f;
        tm.generateColliders = false;
        tm.Set(0, 0, 1);
        world.Step(scene, 1.0f / 60.0f, nullptr);
        CHECK(!world.Raycast({-1.0f, 0.5f}, {4.0f, 0.0f}).hit);
    }

    // 4. categoryBits excludes a ray whose mask does not include that category.
    {
        hyko::Scene scene;
        hyko::PhysicsWorld world;
        const hyko::EntityId mapId = scene.CreateEntity("MaskedMap");
        CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
        hyko::TilemapComponent& tm = *scene.Find(mapId)->tilemap;
        tm.Resize(2, 1);
        tm.tileSize = 1.0f;
        tm.generateColliders = true;
        tm.categoryBits = hyko::PhysicsLayer2D::Enemy;
        tm.Set(0, 0, 1);
        world.Step(scene, 1.0f / 60.0f, nullptr);

        CHECK(!world.Raycast({-1.0f, 0.5f}, {4.0f, 0.0f}, hyko::PhysicsLayer2D::Player).hit);
        CHECK(world.Raycast({-1.0f, 0.5f}, {4.0f, 0.0f}, hyko::PhysicsLayer2D::Enemy).hit);
    }

    // 5. Non-uniform entity scale stretches the merged box.
    {
        hyko::Scene scene;
        hyko::PhysicsWorld world;
        const hyko::EntityId mapId = scene.CreateEntity("ScaledMap");
        scene.Find(mapId)->transform->scale = glm::vec3(3.0f, 2.0f, 1.0f);
        CHECK(scene.AddComponent(mapId, hyko::ComponentType::Tilemap));
        hyko::TilemapComponent& tm = *scene.Find(mapId)->tilemap;
        tm.Resize(1, 1);
        tm.tileSize = 1.0f;
        tm.generateColliders = true;
        tm.Set(0, 0, 1);
        world.Step(scene, 1.0f / 60.0f, nullptr);

        // Unscaled box would cover [0..1] x [0..1]; scaled box covers [0..3] x [0..2].
        CHECK(world.Raycast({2.5f, 3.0f}, {0.0f, -4.0f}).hit);
        CHECK(!world.Raycast({3.5f, 3.0f}, {0.0f, -4.0f}).hit);
    }
}

void CheckShapesLayersAndQueries() {
    hyko::Scene scene;
    hyko::Physics2DSettings settings;
    settings.gravity = glm::vec2(0.0f, 0.0f);
    scene.SetPhysics2D(settings);
    hyko::PhysicsWorld world;

    const hyko::EntityId a = scene.CreateEntity("CapsuleA");
    scene.Find(a)->transform->position = glm::vec3(0.0f, 0.0f, 0.0f);
    CHECK(scene.AddComponent(a, hyko::ComponentType::CapsuleCollider2D));
    scene.Find(a)->capsuleCollider->categoryBits = hyko::PhysicsLayer2D::Player;
    scene.Find(a)->capsuleCollider->maskBits = hyko::PhysicsLayer2D::World;
    CHECK(scene.AddComponent(a, hyko::ComponentType::Rigidbody));

    const hyko::EntityId b = scene.CreateEntity("PolyB");
    scene.Find(b)->transform->position = glm::vec3(2.0f, 0.0f, 0.0f);
    CHECK(scene.AddComponent(b, hyko::ComponentType::PolygonCollider2D));
    scene.Find(b)->polygonCollider->categoryBits = hyko::PhysicsLayer2D::Enemy;
    scene.Find(b)->polygonCollider->maskBits = hyko::PhysicsLayer2D::World;

    world.Step(scene, 1.0f / 60.0f, nullptr);

    // RaycastAll across both entities.
    const auto allHits = world.RaycastAll({-2.0f, 0.0f}, {6.0f, 0.0f});
    CHECK(allHits.size() == 2);
    if (allHits.size() == 2) {
        CHECK(allHits[0].entity == a);
        CHECK(allHits[1].entity == b);
    }

    // Masked raycast only hits Enemy.
    const auto enemyHit = world.Raycast({-2.0f, 0.0f}, {6.0f, 0.0f}, hyko::PhysicsLayer2D::Enemy);
    CHECK(enemyHit.hit);
    CHECK(enemyHit.entity == b);

    // OverlapCircle & OverlapBox.
    const auto circleHits = world.OverlapCircle({0.0f, 0.0f}, 0.5f);
    CHECK(circleHits.size() == 1 && circleHits[0] == a);

    const auto boxHits = world.OverlapBox({1.0f, 0.0f}, {2.0f, 1.0f}, 0.0f);
    CHECK(boxHits.size() == 2);
}

void CheckInterpolation() {
    hyko::Scene scene;
    hyko::Physics2DSettings settings;
    settings.gravity = {0.0f, 0.0f};
    scene.SetPhysics2D(settings);
    hyko::PhysicsWorld world;

    const hyko::EntityId body = scene.CreateEntity("Body");
    scene.Find(body)->transform->position = glm::vec3(0.0f);
    CHECK(scene.AddComponent(body, hyko::ComponentType::BoxCollider));
    CHECK(scene.AddComponent(body, hyko::ComponentType::Rigidbody));
    world.Step(scene, 1.0f / 60.0f, nullptr);
    world.SetVelocity(body, {60.0f, 0.0f});
    const glm::vec3 before = scene.Find(body)->transform->position;
    world.Step(scene, 1.0f / 60.0f, nullptr);
    const glm::vec3 after = scene.Find(body)->transform->position;
    CHECK(std::abs(after.x - before.x) > 0.5f);
    CHECK(world.InterpolationAlpha() >= 0.0f && world.InterpolationAlpha() <= 1.0f);

    scene.SetPoseInterpolation(0.0f, -1.0f);
    const hyko::Scene::WorldTransform atStart = scene.GetWorldTransform(body);
    scene.SetPoseInterpolation(1.0f, -1.0f);
    const hyko::Scene::WorldTransform atEnd = scene.GetWorldTransform(body);
    scene.SetPoseInterpolation(0.5f, -1.0f);
    const hyko::Scene::WorldTransform midway = scene.GetWorldTransform(body);
    CHECK(std::abs(atStart.position.x - before.x) < 0.05f);
    CHECK(std::abs(atEnd.position.x - after.x) < 0.001f);
    CHECK(std::abs(midway.position.x - (before.x + after.x) * 0.5f) < 0.05f);
    CHECK(std::abs(scene.Find(body)->transform->position.x - after.x) < 0.001f);

    scene.Find(body)->transform->position = glm::vec3(40.0f, 0.0f, 0.0f);
    world.Teleport(scene, body);
    scene.SetPoseInterpolation(0.0f, -1.0f);
    const hyko::Scene::WorldTransform teleported = scene.GetWorldTransform(body);
    CHECK(std::abs(teleported.position.x - 40.0f) < 0.001f);
    CHECK(std::abs(scene.Find(body)->transform->position.x - 40.0f) < 0.001f);
}

void CheckJoints() {
    hyko::Scene scene;
    hyko::PhysicsWorld world;

    const hyko::EntityId anchor = scene.CreateEntity("Anchor");
    scene.Find(anchor)->transform->position = glm::vec3(0.0f, 5.0f, 0.0f);
    CHECK(scene.AddComponent(anchor, hyko::ComponentType::BoxCollider));

    const hyko::EntityId bob = scene.CreateEntity("Bob");
    scene.Find(bob)->transform->position = glm::vec3(2.0f, 5.0f, 0.0f);
    CHECK(scene.AddComponent(bob, hyko::ComponentType::CircleCollider2D));
    CHECK(scene.AddComponent(bob, hyko::ComponentType::Rigidbody));
    CHECK(scene.AddComponent(bob, hyko::ComponentType::Joint2D));
    hyko::Joint2DComponent& joint = *scene.Find(bob)->joint2D;
    joint.type = hyko::Joint2DType::Distance;
    joint.connectedEntity = anchor;
    joint.length = 2.0f;

    for (int step = 0; step < 60; ++step) {
        world.Step(scene, 1.0f / 60.0f, nullptr);
    }
    const glm::vec2 pos = glm::vec2(scene.Find(bob)->transform->position);
    const float dist = glm::length(pos - glm::vec2(0.0f, 5.0f));
    CHECK(dist > 1.7f && dist < 2.3f);
}

}  // namespace

int main() {
    CheckRestAndRay();
    CheckOneWay();
    CheckCollisionEvent();
    CheckConfigurableGravity();
    CheckTilemapAutoColliders();
    CheckTilemapColliderGeneration();
    CheckShapesLayersAndQueries();
    CheckJoints();
    CheckInterpolation();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " physics checks failed\n";
        return 1;
    }
    std::cout << "physics ok\n";
    return 0;
}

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

    void OnCollisionEnter(hyko::Context&, hyko::EntityId) override { hits += 1; }
};

HYKO_BEHAVIOR(Bumper, HYKO_FIELD(hits));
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

}  // namespace

int main() {
    CheckRestAndRay();
    CheckOneWay();
    CheckCollisionEvent();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " physics checks failed\n";
        return 1;
    }
    std::cout << "physics ok\n";
    return 0;
}

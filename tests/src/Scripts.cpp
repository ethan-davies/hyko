#include "hyko/ActionMap.h"
#include "hyko/AssetPath.h"
#include "hyko/Behavior.h"
#include "hyko/EventBus.h"
#include "hyko/Input.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/Prefab.h"
#include "hyko/ResourceManager.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

int g_Failures = 0;
int g_Destroyed = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

struct Counter : hyko::Behavior {
    int starts = 0;
    int updates = 0;

    void OnStart(hyko::Context&) override { starts += 1; }
    void OnUpdate(hyko::Context&, float) override { updates += 1; }
    void OnDestroy(hyko::Context&) override { g_Destroyed += 1; }
};

HYKO_BEHAVIOR(Counter, HYKO_FIELD(starts), HYKO_FIELD(updates));

struct Bumper : hyko::Behavior {
    int hits = 0;
    int exits = 0;

    void OnCollisionEnter(hyko::Context&, hyko::EntityId) override { hits += 1; }
    void OnCollisionExit(hyko::Context&, hyko::EntityId) override { exits += 1; }
};

HYKO_BEHAVIOR(Bumper, HYKO_FIELD(hits), HYKO_FIELD(exits));

struct Destroyer : hyko::Behavior {
    void OnUpdate(hyko::Context& ctx, float) override { ctx.Destroy(ctx.Entity()); }
    void OnDestroy(hyko::Context&) override { g_Destroyed += 1; }
};

HYKO_BEHAVIOR(Destroyer);

struct Jumper : hyko::Behavior {
    int jumped = 0;

    void OnUpdate(hyko::Context& ctx, float) override {
        if (ctx.IsActionHeld("jump")) {
            jumped += 1;
        }
    }
};

HYKO_BEHAVIOR(Jumper, HYKO_FIELD(jumped));

struct Spawner : hyko::Behavior {
    void OnStart(hyko::Context& ctx) override { ctx.Instantiate("prefabs/box.prefab", {4.0f, 5.0f}); }
};

HYKO_BEHAVIOR(Spawner);

struct EventListener : hyko::Behavior {
    int received = 0;
    std::string lastName;
    std::string lastPayload;

    void OnEvent(hyko::Context&, std::string_view name, std::string_view payload) override {
        ++received;
        lastName = std::string(name);
        lastPayload = std::string(payload);
    }
};

HYKO_BEHAVIOR(EventListener, HYKO_FIELD(received), HYKO_FIELD(lastName), HYKO_FIELD(lastPayload));

struct ApiTester : hyko::Behavior {
    bool passed = false;
    float elapsed = 0.0f;
    float lastDt = 0.0f;

    void OnUpdate(hyko::Context& ctx, float dt) override {
        elapsed = ctx.Time();
        lastDt = ctx.DeltaTime();

        const hyko::EntityId self = ctx.Entity();
        bool ok = ctx.Exists(self) && !ctx.Exists(hyko::kNullEntity);

        // Hierarchy & transforms
        const hyko::EntityId child = ctx.Create("Child", self);
        ctx.SetPosition(self, {1.0f, 2.0f});
        ctx.Translate(self, {3.0f, 4.0f});
        ctx.SetRotation(self, 0.5f);
        ctx.SetScale(self, {2.0f, 3.0f});
        ok = ok && ctx.Parent(child) == self && ctx.ChildCount(self) == 1 && ctx.ChildAt(self, 0) == child;
        ok = ok && ctx.Children(self).size() == 1;
        ok = ok && std::abs(ctx.WorldRotation(child) - 0.5f) < 1e-4f;
        ok = ok && std::abs(ctx.WorldScale(child).x - 2.0f) < 1e-4f && std::abs(ctx.WorldScale(child).y - 3.0f) < 1e-4f;

        const hyko::EntityId dup = ctx.Create("Child");
        ok = ok && ctx.FindAll("Child").size() == 2;
        ok = ok && ctx.SetParent(dup, self) && ctx.ChildCount(self) == 2;

        // Components & Sprite
        ok = ok && !ctx.HasComponent(child, hyko::ComponentKind::Sprite);
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::Sprite);
        ok = ok && ctx.HasComponent(child, hyko::ComponentKind::Sprite);
        ctx.SetSpriteTint(child, {0.2f, 0.4f, 0.6f, 0.8f});
        const hyko::Color tint = ctx.SpriteTint(child);
        ok = ok && std::abs(tint.r - 0.2f) < 1e-4f && std::abs(tint.a - 0.8f) < 1e-4f;
        ctx.SetSpriteFrame(child, 3);
        ok = ok && ctx.SpriteFrame(child) == 3;
        ctx.SetSpriteAnimation(child, "run");
        ok = ok && ctx.SpriteAnimation(child) == "run";
        ctx.SetSortingLayer(child, "Foreground");
        ctx.SetOrderInLayer(child, 7);
        ok = ok && ctx.SortingLayer(child) == "Foreground" && ctx.OrderInLayer(child) == 7;

        // Behaviors at runtime
        ok = ok && !ctx.HasBehavior(child, "EventListener");
        ok = ok && ctx.AddBehavior(child, "EventListener");
        ok = ok && ctx.HasBehavior(child, "EventListener");

        // Camera
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::Camera);
        ctx.SetPrimaryCamera(child);
        ctx.SetCameraSize(child, 14.0f);
        ok = ok && ctx.PrimaryCamera() == child && std::abs(ctx.CameraSize(child) - 14.0f) < 1e-4f;

        // Tilemap
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::Tilemap);
        ctx.SetTile(child, 2, 3, 5);
        ok = ok && ctx.TileAt(child, 2, 3) == 5;

        // Particles
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::ParticleEmitter);
        ctx.SetParticleRate(child, 25.0f);
        ctx.SetParticleColors(child, {1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 0.0f});
        ctx.BurstParticles(child, 5);
        ok = ok && std::abs(ctx.ParticleRate(child) - 25.0f) < 1e-4f && ctx.ParticleCount(child) == 5;
        ctx.StopParticles(child);
        ctx.PlayParticles(child);

        // UI
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::Ui);
        ctx.SetUiText(child, "Score: 10");
        ctx.SetUiValue(child, 0.75f);
        ctx.SetUiColor(child, {0.1f, 0.2f, 0.3f, 1.0f});
        ctx.SetUiFill(child, {0.4f, 0.5f, 0.6f, 1.0f});
        ok = ok && ctx.UiText(child) == "Score: 10" && std::abs(ctx.UiValue(child) - 0.75f) < 1e-4f;
        ok = ok && !ctx.UiHovered(child) && !ctx.UiFocused(child);

        // Physics (legacy 2D helpers + explicit Physics2D / Physics3D namespaces)
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::BoxCollider);
        ok = ok && ctx.AddComponent(child, hyko::ComponentKind::Rigidbody);
        ctx.SetGravityScale(child, 0.5f);
        ctx.SetAngularVelocity(child, 2.5f);
        ctx.ApplyImpulse(child, {1.0f, 2.0f});
        ctx.ApplyForce(child, {0.0f, 5.0f});
        ok = ok && std::abs(ctx.GravityScale(child) - 0.5f) < 1e-4f;
        ok = ok && std::abs(ctx.AngularVelocity(child) - 2.5f) < 1e-4f;

        const auto p2 = ctx.Physics2D();
        p2.SetGravityScale(child, 0.75f);
        p2.SetAngularVelocity(child, 1.5f);
        p2.SetVelocity(child, {2.0f, 3.0f});
        p2.ApplyForce(child, {1.0f, 0.0f});
        p2.ApplyImpulse(child, {0.0f, 1.0f});
        ok = ok && std::abs(p2.GravityScale(child) - 0.75f) < 1e-4f;
        ok = ok && std::abs(p2.AngularVelocity(child) - 1.5f) < 1e-4f;

        const auto p3 = ctx.Physics3D();
        p3.SetVelocity(child, {1.0f, 2.0f, 3.0f});
        p3.ApplyForce(child, {0.0f, 1.0f, 0.0f});
        p3.ApplyImpulse(child, {0.0f, 0.0f, 1.0f});
        p3.SetGravityScale(child, 1.0f);
        p3.SetAngularVelocity(child, {0.0f, 1.0f, 0.0f});
        ok = ok && p3.Velocity(child) == (hyko::Vec3{0.0f, 0.0f, 0.0f});
        ok = ok && p3.AngularVelocity(child) == (hyko::Vec3{0.0f, 0.0f, 0.0f});
        ok = ok && !p3.Raycast({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -10.0f}).hit;

        // 3D transforms & hierarchy
        const hyko::EntityId parent3d = ctx.Create("Parent3D");
        const hyko::EntityId child3d = ctx.Create("Child3D", parent3d);
        ctx.SetPosition3D(parent3d, {1.0f, 2.0f, 3.0f});
        ctx.Translate3D(parent3d, {0.5f, -0.5f, 1.0f});
        ctx.SetRotation3D(parent3d, hyko::Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, 1.5707963f));
        ctx.SetScale3D(parent3d, {2.0f, 3.0f, 4.0f});
        ctx.SetPosition3D(child3d, {1.0f, 0.0f, 0.0f});
        ctx.SetScale3D(child3d, {0.5f, 2.0f, 0.25f});
        const hyko::Vec3 p3d = ctx.Position3D(parent3d);
        ok = ok && std::abs(p3d.x - 1.5f) < 1e-4f && std::abs(p3d.y - 1.5f) < 1e-4f && std::abs(p3d.z - 4.0f) < 1e-4f;
        const hyko::Vec3 wp3d = ctx.WorldPosition3D(child3d);
        ok = ok && std::abs(wp3d.x - 1.5f) < 1e-3f && std::abs(wp3d.y - 1.5f) < 1e-3f && std::abs(wp3d.z - 2.0f) < 1e-3f;
        const hyko::Vec3 ws3d = ctx.WorldScale3D(child3d);
        ok = ok && std::abs(ws3d.x - 1.0f) < 1e-3f && std::abs(ws3d.y - 6.0f) < 1e-3f && std::abs(ws3d.z - 1.0f) < 1e-3f;
        const hyko::Quat wr3d = ctx.WorldRotation3D(child3d);
        ok = ok && std::abs(hyko::Quat::Dot(wr3d, ctx.Rotation3D(parent3d))) > 0.999f;

        // Component removal
        ok = ok && ctx.RemoveComponent(child, hyko::ComponentKind::Tilemap);
        ok = ok && !ctx.HasComponent(child, hyko::ComponentKind::Tilemap);

        // Emit custom event
        ctx.EmitEvent("score_changed", "10");

        ctx.SetTimeScale(-2.0f);
        ok = ok && ctx.TimeScale() == 0.0f;
        ctx.SetTimeScale(1.0f);
        ok = ok && std::abs(ctx.TimeScale() - 1.0f) < 1e-5f;

        passed = ok && std::abs(dt - lastDt) < 1e-5f;
    }
};

struct FixedDriver : hyko::Behavior {
    int fixedSteps = 0;
    int updates = 0;
    float lastFixedDt = 0.0f;
    float frameDt = 0.0f;
    float unscaled = 0.0f;
    float scale = 1.0f;
    bool fixedDeltaMatches = false;

    void OnUpdate(hyko::Context& ctx, float dt) override {
        ++updates;
        frameDt = dt;
        unscaled = ctx.UnscaledDeltaTime();
        scale = ctx.TimeScale();
    }

    void OnFixedUpdate(hyko::Context& ctx, float fixedDt) override {
        ++fixedSteps;
        lastFixedDt = fixedDt;
        fixedDeltaMatches = std::abs(ctx.DeltaTime() - fixedDt) < 1e-6f;
        ctx.SetVelocity(ctx.Entity(), {60.0f, 0.0f});
    }
};

HYKO_BEHAVIOR(ApiTester, HYKO_FIELD(passed), HYKO_FIELD(elapsed), HYKO_FIELD(lastDt));
HYKO_BEHAVIOR(
    FixedDriver,
    HYKO_FIELD(fixedSteps),
    HYKO_FIELD(updates),
    HYKO_FIELD(lastFixedDt),
    HYKO_FIELD(frameDt),
    HYKO_FIELD(unscaled),
    HYKO_FIELD(scale),
    HYKO_FIELD(fixedDeltaMatches));

HYKO_ENUM(Facing, Left, Right, Up);

struct Rich : hyko::Behavior {
    hyko::Vec3 offset{1.0f, 2.0f, 3.0f};
    hyko::Color tint{0.25f, 0.5f, 0.75f, 1.0f};
    hyko::AssetRef sprite{hyko::AssetKind::Sprite, "hero.png"};
    Facing facing = Facing::Up;
    std::vector<float> samples{1.0f, 2.0f};
    std::vector<std::string> labels{"a,b", "line\nbreak"};
    std::vector<hyko::EntityId> targets{};
    int ticks = 0;

    void OnUpdate(hyko::Context&, float) override {
        offset.x += 1.0f;
        ticks += 1;
    }
};

HYKO_BEHAVIOR(
    Rich,
    HYKO_FIELD(offset),
    HYKO_FIELD(tint),
    HYKO_FIELD(sprite),
    HYKO_FIELD(facing),
    HYKO_FIELD(samples),
    HYKO_FIELD(labels),
    HYKO_FIELD(targets),
    HYKO_FIELD(ticks));

struct Holder : hyko::Behavior {
    float speed = 2.0f;
    std::vector<float> samples{1.0f, 2.0f, 3.0f};
};

HYKO_BEHAVIOR(Holder, HYKO_FIELD(speed), HYKO_FIELD(samples));

struct FieldWriter : hyko::Behavior {
    float seen = 0.0f;
    int wrote = 0;
    int rejected = 0;

    void OnStart(hyko::Context& ctx) override {
        const hyko::EntityId id = ctx.Find("Holder");
        const std::vector<float> values{4.0f, 5.0f};
        if (ctx.WriteField(id, "Holder", "speed", 9.0f) && ctx.WriteField(id, "Holder", "samples", values)) {
            wrote = 1;
        }
        float speed = 0.0f;
        if (ctx.ReadField(id, "Holder", "speed", speed)) {
            seen = speed;
        }
        int wrong = 0;
        if (!ctx.ReadField(id, "Holder", "speed", wrong)) {
            rejected = 1;
        }
    }
};

HYKO_BEHAVIOR(FieldWriter, HYKO_FIELD(seen), HYKO_FIELD(wrote), HYKO_FIELD(rejected));

struct Scheduler : hyko::Behavior {
    int afters = 0;
    int everies = 0;
    float tween = -1.0f;
    int cancelled = 0;
    bool cancelEvery = false;

    void OnStart(hyko::Context& ctx) override {
        ctx.After(0.0f, [this](hyko::Context&) { afters += 10; });
        ctx.After(0.5f, [this](hyko::Context&) { afters += 1; });
        const hyko::TimerId repeat = ctx.Every(0.25f, [this](hyko::Context&) { everies += 1; });
        if (cancelEvery) {
            ctx.Cancel(repeat);
            cancelled = 1;
        }
        ctx.Tween(1.0f, [this](hyko::Context&, float t) { tween = t; }, hyko::Ease::Linear);
        ctx.Tween(0.0f, [this](hyko::Context&, float t) { tween = t; });
    }
};

HYKO_BEHAVIOR(Scheduler, HYKO_FIELD(afters), HYKO_FIELD(everies), HYKO_FIELD(tween), HYKO_FIELD(cancelled));

HYKO_EXPORT_BEHAVIORS()

void RegisterAll(hyko::ScriptRuntime& runtime) {
    hyko::HykoRegisterApi api;
    api.user = &runtime;
    api.add = [](void* user, const hyko::HykoBehaviorDesc* desc) {
        static_cast<hyko::ScriptRuntime*>(user)->Register(*desc);
    };
    HykoRegister(&api);
}

const hyko::ScriptField* FindField(const hyko::Entity& entity, const char* behavior, const char* name) {
    for (const hyko::ScriptComponent& script : entity.scripts) {
        if (script.behavior != behavior) {
            continue;
        }
        for (const hyko::ScriptField& field : script.fields) {
            if (field.name == name) {
                return &field;
            }
        }
    }
    return nullptr;
}

void AddBehavior(hyko::Scene& scene, hyko::ScriptRuntime& runtime, hyko::EntityId id, const char* name) {
    hyko::ScriptComponent component;
    component.behavior = name;
    CHECK(runtime.FillDefaults(component));
    CHECK(scene.AddScript(id, std::move(component)));
}

void CheckCounter() {
    g_Destroyed = 0;
    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Counter");
    AddBehavior(scene, runtime, id, "Counter");
    runtime.Start();
    runtime.PullFields(id);
    CHECK(FindField(*scene.Find(id), "Counter", "starts")->integer == 1);
    CHECK(FindField(*scene.Find(id), "Counter", "updates")->integer == 0);
    runtime.Tick(0.016f);
    runtime.Tick(0.016f);
    runtime.PullFields(id);
    CHECK(FindField(*scene.Find(id), "Counter", "starts")->integer == 1);
    CHECK(FindField(*scene.Find(id), "Counter", "updates")->integer == 2);
    runtime.Stop();
    CHECK(g_Destroyed == 1);
    CHECK(scene.Find(id) != nullptr);
}

void CheckDestroy() {
    g_Destroyed = 0;
    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Gone");
    AddBehavior(scene, runtime, id, "Destroyer");
    runtime.Start();
    runtime.Tick(0.016f);
    CHECK(scene.Find(id) == nullptr);
    CHECK(g_Destroyed == 1);
    runtime.Stop();
    CHECK(g_Destroyed == 1);
}

void CheckCollision() {
    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId first = scene.CreateEntity("A");
    const hyko::EntityId second = scene.CreateEntity("B");
    CHECK(scene.AddComponent(first, hyko::ComponentType::BoxCollider));
    CHECK(scene.AddComponent(second, hyko::ComponentType::BoxCollider));
    AddBehavior(scene, runtime, first, "Bumper");
    AddBehavior(scene, runtime, second, "Bumper");
    runtime.Start();
    runtime.Tick(0.016f);
    runtime.PullFields(first);
    runtime.PullFields(second);
    CHECK(FindField(*scene.Find(first), "Bumper", "hits")->integer == 1);
    CHECK(FindField(*scene.Find(second), "Bumper", "hits")->integer == 1);
    runtime.Tick(0.016f);
    runtime.PullFields(first);
    CHECK(FindField(*scene.Find(first), "Bumper", "hits")->integer == 1);
    CHECK(FindField(*scene.Find(first), "Bumper", "exits")->integer == 0);

    scene.Find(second)->transform->position = glm::vec3(10.0f, 0.0f, 0.0f);
    runtime.Tick(0.016f);
    runtime.PullFields(first);
    runtime.PullFields(second);
    CHECK(FindField(*scene.Find(first), "Bumper", "exits")->integer == 1);
    CHECK(FindField(*scene.Find(second), "Bumper", "exits")->integer == 1);
    runtime.Stop();
}

void CheckJump() {
    hyko::ActionMap actions;
    CHECK(actions.Load(hyko::AssetPath("input.json")));
    hyko::EventBus bus;
    hyko::InputSnapshot snapshot;
    snapshot.keys[static_cast<std::size_t>(hyko::Key::Space)] = true;
    actions.Update(snapshot, bus);

    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    services.actions = &actions;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Jumper");
    AddBehavior(scene, runtime, id, "Jumper");
    runtime.Start();
    runtime.Tick(0.016f);
    runtime.PullFields(id);
    CHECK(FindField(*scene.Find(id), "Jumper", "jumped")->integer == 1);
    runtime.Stop();
}

void CheckSpawn() {
    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    services.instantiate = [&](std::string_view path, hyko::Vec2 position) {
        CHECK(path == "prefabs/box.prefab");
        CHECK(position.x == 4.0f);
        CHECK(position.y == 5.0f);
        const hyko::EntityId id = scene.CreateEntity("Spawned");
        scene.Find(id)->transform->position = glm::vec3(position.x, position.y, 0.0f);
        hyko::ScriptComponent component;
        component.behavior = "Counter";
        CHECK(runtime.FillDefaults(component));
        CHECK(scene.AddScript(id, std::move(component)));
        return id;
    };
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Spawner");
    AddBehavior(scene, runtime, id, "Spawner");
    runtime.Start();
    const hyko::Entity* spawned = nullptr;
    for (const hyko::Entity& entity : scene.Entities()) {
        if (entity.name == "Spawned") {
            spawned = &entity;
        }
    }
    CHECK(spawned != nullptr);
    if (spawned != nullptr) {
        CHECK(spawned->transform->position.x == 4.0f);
        runtime.PullFields(spawned->id);
        const hyko::Entity* again = scene.Find(spawned->id);
        CHECK(again != nullptr);
        CHECK(FindField(*again, "Counter", "starts")->integer == 1);
    }
    runtime.Stop();
}

std::filesystem::path LibraryPath(const char* argv0) {
    const std::filesystem::path directory = std::filesystem::absolute(argv0).parent_path();
    const char* names[] = {
        "sample_behaviors.dll",
        "libsample_behaviors.dll",
        "sample_behaviors.so",
        "libsample_behaviors.so",
        "sample_behaviors.dylib",
        "libsample_behaviors.dylib",
    };
    for (const char* name : names) {
        const std::filesystem::path candidate = directory / name;
        std::error_code error;
        if (std::filesystem::is_regular_file(candidate, error) && !error) {
            return candidate;
        }
    }
    return directory / names[0];
}

void CheckLibrary(const std::filesystem::path& library) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(library, error) || error) {
        std::cerr << "FAIL missing sample library " << library.generic_string() << '\n';
        ++g_Failures;
        return;
    }

    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    CHECK(runtime.Load(library));
    CHECK(runtime.HasBehavior("Sample"));

    const hyko::EntityId id = scene.CreateEntity("Mover");
    AddBehavior(scene, runtime, id, "Sample");
    const hyko::ScriptField* speed = FindField(*scene.Find(id), "Sample", "speed");
    CHECK(speed != nullptr && speed->number == 1.0f);
    runtime.Start();
    runtime.Tick(1.0f);
    runtime.PullFields(id);
    CHECK(scene.Find(id)->transform->position.x == 1.0f);
    CHECK(FindField(*scene.Find(id), "Sample", "ticks")->integer == 1);

    CHECK(runtime.Load(library));
    runtime.Tick(1.0f);
    runtime.PullFields(id);
    CHECK(scene.Find(id)->transform->position.x == 2.0f);
    CHECK(FindField(*scene.Find(id), "Sample", "ticks")->integer == 2);
    runtime.Stop();
    runtime.Unload();
    CHECK(runtime.Load(library));
    runtime.Unload();
}

void CheckVec2Math() {
    const hyko::Vec2 a{3.0f, 4.0f};
    const hyko::Vec2 b{1.0f, -2.0f};
    CHECK((a + b) == (hyko::Vec2{4.0f, 2.0f}));
    CHECK((a - b) == (hyko::Vec2{2.0f, 6.0f}));
    CHECK((a * 2.0f) == (hyko::Vec2{6.0f, 8.0f}));
    CHECK((2.0f * a) == (hyko::Vec2{6.0f, 8.0f}));
    CHECK((-b) == (hyko::Vec2{-1.0f, 2.0f}));
    CHECK(std::abs(a.Length() - 5.0f) < 1e-5f);
    CHECK(std::abs(a.Normalized().Length() - 1.0f) < 1e-5f);
    CHECK(std::abs(hyko::Vec2::Dot(a, b) - (-5.0f)) < 1e-5f);
    CHECK(std::abs(hyko::Vec2::Distance({0.0f, 0.0f}, a) - 5.0f) < 1e-5f);
    CHECK(hyko::Vec2::Lerp({0.0f, 0.0f}, {10.0f, 20.0f}, 0.5f) == (hyko::Vec2{5.0f, 10.0f}));
}

void Check3DMath() {
    const hyko::Vec3 a{1.0f, 2.0f, 2.0f};
    const hyko::Vec3 b{3.0f, -1.0f, 4.0f};
    CHECK((a + b) == (hyko::Vec3{4.0f, 1.0f, 6.0f}));
    CHECK((a - b) == (hyko::Vec3{-2.0f, 3.0f, -2.0f}));
    CHECK((a * 2.0f) == (hyko::Vec3{2.0f, 4.0f, 4.0f}));
    CHECK((2.0f * a) == (hyko::Vec3{2.0f, 4.0f, 4.0f}));
    CHECK((-a) == (hyko::Vec3{-1.0f, -2.0f, -2.0f}));
    CHECK(a.XY() == (hyko::Vec2{1.0f, 2.0f}));
    CHECK(std::abs(a.Length() - 3.0f) < 1e-5f);
    CHECK(std::abs(a.Normalized().Length() - 1.0f) < 1e-5f);
    CHECK(std::abs(hyko::Vec3::Dot(a, b) - 9.0f) < 1e-5f);
    CHECK(hyko::Vec3::Cross({1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}) == (hyko::Vec3{0.0f, 0.0f, 1.0f}));
    CHECK(std::abs(hyko::Vec3::Distance({0.0f, 0.0f, 0.0f}, a) - 3.0f) < 1e-5f);
    CHECK(hyko::Vec3::Lerp({0.0f, 0.0f, 0.0f}, {2.0f, 4.0f, 6.0f}, 0.5f) == (hyko::Vec3{1.0f, 2.0f, 3.0f}));

    const hyko::Quat id = hyko::Quat::Identity();
    const hyko::Vec3 rotatedId = id * hyko::Vec3{1.0f, 2.0f, 3.0f};
    CHECK(std::abs(rotatedId.x - 1.0f) < 1e-5f && std::abs(rotatedId.y - 2.0f) < 1e-5f && std::abs(rotatedId.z - 3.0f) < 1e-5f);

    const hyko::Quat rotZ = hyko::Quat::FromAxisAngle({0.0f, 0.0f, 1.0f}, 1.5707963f);
    const hyko::Vec3 v = rotZ * hyko::Vec3{1.0f, 0.0f, 0.0f};
    CHECK(std::abs(v.x) < 1e-4f && std::abs(v.y - 1.0f) < 1e-4f && std::abs(v.z) < 1e-4f);

    const hyko::Vec3 eulerIn{0.3f, -0.4f, 0.5f};
    const hyko::Vec3 eulerOut = hyko::Quat::FromEuler(eulerIn).ToEuler();
    CHECK(std::abs(eulerOut.x - eulerIn.x) < 1e-4f);
    CHECK(std::abs(eulerOut.y - eulerIn.y) < 1e-4f);
    CHECK(std::abs(eulerOut.z - eulerIn.z) < 1e-4f);

    const hyko::Quat mid = hyko::Quat::Slerp(id, rotZ, 0.5f);
    const hyko::Vec3 vMid = mid * hyko::Vec3{1.0f, 0.0f, 0.0f};
    CHECK(std::abs(vMid.x - 0.70710678f) < 1e-4f && std::abs(vMid.y - 0.70710678f) < 1e-4f);
}

void CheckExpandedApi() {
    hyko::Scene scene;
    hyko::PhysicsWorld physics;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    services.physics = &physics;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId root = scene.CreateEntity("Tester");
    AddBehavior(scene, runtime, root, "ApiTester");
    runtime.Start();
    runtime.Tick(0.25f);
    physics.Step(scene, 0.25f, nullptr);
    runtime.PullFields(root);

    const hyko::Entity* tester = scene.Find(root);
    CHECK(tester != nullptr);
    CHECK(FindField(*tester, "ApiTester", "passed")->boolean == true);
    CHECK(std::abs(FindField(*tester, "ApiTester", "elapsed")->number - 0.25f) < 1e-5f);

    // Check that dynamically added EventListener on Child received the emitted event.
    const std::vector<hyko::EntityId> children = scene.Children(root);
    CHECK(children.size() == 2);
    if (!children.empty()) {
        runtime.PullFields(children[0]);
        const hyko::Entity* child = scene.Find(children[0]);
        CHECK(child != nullptr);
        CHECK(FindField(*child, "EventListener", "received")->integer == 1);
        CHECK(FindField(*child, "EventListener", "lastName")->text == "score_changed");
        CHECK(FindField(*child, "EventListener", "lastPayload")->text == "10");
    }
    runtime.Stop();
}

const hyko::ScriptField* Field(const hyko::Entity& entity, const char* behavior, const char* name) {
    return FindField(entity, behavior, name);
}

void CheckFixedStep() {
    constexpr float kStep = hyko::PhysicsWorld::kFixedDeltaTime;

    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Driver");
    AddBehavior(scene, runtime, id, "FixedDriver");
    runtime.Start();

    const float twoSteps = runtime.ScaleDelta(kStep * 2.0f);
    runtime.Tick(twoSteps);
    runtime.StepFixed(twoSteps, nullptr);
    runtime.PullFields(id);
    const hyko::Entity& first = *scene.Find(id);
    CHECK(Field(first, "FixedDriver", "updates")->integer == 1);
    CHECK(Field(first, "FixedDriver", "fixedSteps")->integer == 2);
    CHECK(std::abs(Field(first, "FixedDriver", "lastFixedDt")->number - kStep) < 1e-6f);
    CHECK(Field(first, "FixedDriver", "fixedDeltaMatches")->boolean);
    CHECK(std::abs(Field(first, "FixedDriver", "frameDt")->number - twoSteps) < 1e-5f);
    CHECK(std::abs(Field(first, "FixedDriver", "unscaled")->number - kStep * 2.0f) < 1e-5f);
    CHECK(std::abs(runtime.TimeScale() - 1.0f) < 1e-6f);

    const float half = runtime.ScaleDelta(kStep * 0.5f);
    runtime.Tick(half);
    runtime.StepFixed(half, nullptr);
    runtime.PullFields(id);
    CHECK(Field(*scene.Find(id), "FixedDriver", "fixedSteps")->integer == 2);

    const float rest = runtime.ScaleDelta(kStep * 0.5f);
    runtime.Tick(rest);
    runtime.StepFixed(rest, nullptr);
    runtime.PullFields(id);
    CHECK(Field(*scene.Find(id), "FixedDriver", "fixedSteps")->integer == 3);
    CHECK(Field(*scene.Find(id), "FixedDriver", "updates")->integer == 3);

    runtime.SetTimeScale(0.0f);
    const float frozen = runtime.ScaleDelta(1.0f);
    CHECK(frozen == 0.0f);
    runtime.Tick(frozen);
    runtime.StepFixed(frozen, nullptr);
    runtime.PullFields(id);
    const hyko::Entity& paused = *scene.Find(id);
    CHECK(Field(paused, "FixedDriver", "fixedSteps")->integer == 3);
    CHECK(Field(paused, "FixedDriver", "updates")->integer == 4);
    CHECK(Field(paused, "FixedDriver", "frameDt")->number == 0.0f);
    CHECK(std::abs(Field(paused, "FixedDriver", "unscaled")->number - 1.0f) < 1e-5f);
    CHECK(Field(paused, "FixedDriver", "scale")->number == 0.0f);

    scene.SetActive(id, false);
    runtime.SetTimeScale(1.0f);
    const float hidden = runtime.ScaleDelta(kStep);
    runtime.Tick(hidden);
    runtime.StepFixed(hidden, nullptr);
    scene.SetActive(id, true);
    runtime.PullFields(id);
    CHECK(Field(*scene.Find(id), "FixedDriver", "fixedSteps")->integer == 3);
    runtime.Stop();

    hyko::Scene worldScene;
    hyko::PhysicsWorld physics;
    hyko::ScriptRuntime synced;
    hyko::ScriptRuntime::Services worldServices;
    worldServices.scene = &worldScene;
    worldServices.physics = &physics;
    synced.Bind(std::move(worldServices));
    RegisterAll(synced);

    const hyko::EntityId body = worldScene.CreateEntity("Body");
    CHECK(worldScene.AddComponent(body, hyko::ComponentType::BoxCollider));
    CHECK(worldScene.AddComponent(body, hyko::ComponentType::Rigidbody));
    worldScene.Find(body)->rigidbody->gravityScale = 0.0f;
    AddBehavior(worldScene, synced, body, "FixedDriver");
    synced.Start();

    const float shortFrame = synced.ScaleDelta(kStep * 0.5f);
    synced.Tick(shortFrame);
    synced.StepFixed(shortFrame, nullptr);
    CHECK(std::abs(worldScene.Find(body)->transform->position.x) < 1e-4f);

    const float fullFrame = synced.ScaleDelta(kStep * 0.5f);
    synced.Tick(fullFrame);
    synced.StepFixed(fullFrame, nullptr);
    synced.PullFields(body);
    const float moved = worldScene.Find(body)->transform->position.x;
    CHECK(moved > 0.5f);
    CHECK(moved < 1.5f);
    CHECK(Field(*worldScene.Find(body), "FixedDriver", "fixedSteps")->integer == 1);

    synced.SetTimeScale(2.0f);
    const float fast = synced.ScaleDelta(kStep);
    CHECK(std::abs(fast - kStep * 2.0f) < 1e-5f);
    synced.Tick(fast);
    synced.StepFixed(fast, nullptr);
    synced.PullFields(body);
    CHECK(Field(*worldScene.Find(body), "FixedDriver", "fixedSteps")->integer == 3);
    synced.Stop();
}

void CheckAnimationDispatch(const std::filesystem::path& library) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(library, error) || error) {
        std::cerr << "FAIL missing sample library " << library.generic_string() << '\n';
        ++g_Failures;
        return;
    }

    hyko::Scene scene;
    hyko::ResourceManager resources;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    CHECK(runtime.Load(library));
    CHECK(runtime.HasBehavior("AnimationListener"));

    const hyko::EntityId id = scene.CreateEntity("Actor");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Animator));
    hyko::AnimatorComponent& animator = *scene.Find(id)->animator;
    animator.entry = "Idle";
    animator.states.clear();
    hyko::AnimatorState idle;
    idle.name = "Idle";
    idle.events.push_back(hyko::AnimationEvent{"footstep", 0.0f});
    animator.states.push_back(std::move(idle));
    AddBehavior(scene, runtime, id, "AnimationListener");
    runtime.Start();
    scene.Update(0.016f, resources);
    runtime.DispatchAnimationEvents();
    runtime.PullFields(id);
    const hyko::ScriptField* hits = FindField(*scene.Find(id), "AnimationListener", "hits");
    CHECK(hits != nullptr && hits->integer == 1);
    const hyko::ScriptField* last = FindField(*scene.Find(id), "AnimationListener", "last");
    CHECK(last != nullptr && last->text == "footstep");

    scene.Update(0.016f, resources);
    runtime.DispatchAnimationEvents();
    runtime.PullFields(id);
    CHECK(FindField(*scene.Find(id), "AnimationListener", "hits")->integer == 1);
    runtime.Stop();
}

void CheckRichFields() {
    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId id = scene.CreateEntity("Rich");
    AddBehavior(scene, runtime, id, "Rich");
    const hyko::ScriptField* offset = FindField(*scene.Find(id), "Rich", "offset");
    CHECK(offset != nullptr && offset->type == hyko::ScriptFieldType::Vec3);
    CHECK(offset->vec3.x == 1.0f && offset->vec3.y == 2.0f && offset->vec3.z == 3.0f);
    const hyko::ScriptField* tint = FindField(*scene.Find(id), "Rich", "tint");
    CHECK(tint != nullptr && tint->type == hyko::ScriptFieldType::Color);
    CHECK(tint->color.r == 0.25f && tint->color.a == 1.0f);
    const hyko::ScriptField* sprite = FindField(*scene.Find(id), "Rich", "sprite");
    CHECK(sprite != nullptr && sprite->type == hyko::ScriptFieldType::Asset);
    CHECK(sprite->assetKind == static_cast<int>(hyko::AssetKind::Sprite));
    CHECK(sprite->text == "hero.png");
    const hyko::ScriptField* facing = FindField(*scene.Find(id), "Rich", "facing");
    CHECK(facing != nullptr && facing->type == hyko::ScriptFieldType::Enum);
    CHECK(facing->integer == 2);
    CHECK(facing->enumNames.size() == 3 && facing->enumNames[2] == "Up");
    const hyko::ScriptField* labels = FindField(*scene.Find(id), "Rich", "labels");
    CHECK(labels != nullptr && labels->type == hyko::ScriptFieldType::Vector);
    CHECK(labels->elementType == static_cast<int>(hyko::ScriptFieldType::String));
    CHECK(labels->elements.size() == 2);
    CHECK(labels->elements[1].text == "line\nbreak");

    hyko::Entity* entity = scene.Find(id);
    for (hyko::ScriptField& field : entity->scripts[0].fields) {
        if (field.name == "targets") {
            hyko::ScriptField element;
            element.type = hyko::ScriptFieldType::Entity;
            element.entity = 42;
            field.elements.push_back(element);
        }
        if (field.name == "tint") {
            field.color = glm::vec4(0.1f, 0.2f, 0.3f, 0.4f);
        }
    }

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko_rich_fields.hyko";
    glm::vec4 clear(0.0f);
    CHECK(hyko::SaveScene(scene, path, {}, clear));
    hyko::Scene loaded;
    CHECK(hyko::LoadScene(loaded, path, {}, clear));
    const hyko::ScriptField* loadedTint = FindField(*loaded.Find(id), "Rich", "tint");
    CHECK(loadedTint != nullptr && loadedTint->color.r == 0.1f && loadedTint->color.a == 0.4f);
    const hyko::ScriptField* loadedLabels = FindField(*loaded.Find(id), "Rich", "labels");
    CHECK(loadedLabels != nullptr && loadedLabels->elements.size() == 2);
    CHECK(loadedLabels->elements[1].text == "line\nbreak");
    const hyko::ScriptField* loadedTargets = FindField(*loaded.Find(id), "Rich", "targets");
    CHECK(loadedTargets != nullptr && loadedTargets->elements.size() == 1);
    CHECK(loadedTargets->elements[0].entity == 42);
    std::error_code error;
    std::filesystem::remove(path, error);

    runtime.Start();
    runtime.Tick(0.016f);
    runtime.PullFields(id);
    const hyko::ScriptField* played = FindField(*scene.Find(id), "Rich", "offset");
    CHECK(played != nullptr && played->vec3.x == 2.0f);
    CHECK(FindField(*scene.Find(id), "Rich", "ticks")->integer == 1);
    CHECK(FindField(*scene.Find(id), "Rich", "labels")->elements[1].text == "line\nbreak");
    runtime.Stop();

    hyko::Entity sample;
    hyko::ScriptComponent script;
    script.behavior = "Rich";
    hyko::ScriptField targets;
    targets.name = "targets";
    targets.type = hyko::ScriptFieldType::Vector;
    targets.elementType = static_cast<int>(hyko::ScriptFieldType::Entity);
    hyko::ScriptField element;
    element.type = hyko::ScriptFieldType::Entity;
    element.entity = 5;
    targets.elements.push_back(element);
    script.fields.push_back(targets);
    sample.scripts.push_back(script);
    hyko::RemapEntityReferences(sample, {{5, 9}}, false);
    CHECK(sample.scripts[0].fields[0].elements[0].entity == 9);
}

void CheckTimersAndFields() {
    CHECK(std::abs(hyko::ApplyEase(hyko::Ease::Linear, 0.5f) - 0.5f) < 1e-5f);
    CHECK(std::abs(hyko::ApplyEase(hyko::Ease::InOutQuad, 0.0f)) < 1e-5f);
    CHECK(std::abs(hyko::ApplyEase(hyko::Ease::InOutQuad, 1.0f) - 1.0f) < 1e-5f);
    CHECK(hyko::ApplyEase(hyko::Ease::InQuad, 0.5f) < 0.5f);

    hyko::Scene scene;
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(std::move(services));
    RegisterAll(runtime);

    const hyko::EntityId holder = scene.CreateEntity("Holder");
    const hyko::EntityId writer = scene.CreateEntity("Writer");
    const hyko::EntityId scheduler = scene.CreateEntity("Scheduler");
    AddBehavior(scene, runtime, holder, "Holder");
    AddBehavior(scene, runtime, writer, "FieldWriter");
    AddBehavior(scene, runtime, scheduler, "Scheduler");
    runtime.Start();
    runtime.PullFields(writer);
    CHECK(FindField(*scene.Find(writer), "FieldWriter", "wrote")->integer == 1);
    CHECK(FindField(*scene.Find(writer), "FieldWriter", "seen")->number == 9.0f);
    CHECK(FindField(*scene.Find(writer), "FieldWriter", "rejected")->integer == 1);
    runtime.PullFields(holder);
    CHECK(FindField(*scene.Find(holder), "Holder", "speed")->number == 9.0f);
    const hyko::ScriptField* samples = FindField(*scene.Find(holder), "Holder", "samples");
    CHECK(samples != nullptr && samples->elements.size() == 2);
    CHECK(samples->elements[0].number == 4.0f && samples->elements[1].number == 5.0f);

    runtime.PullFields(scheduler);
    CHECK(FindField(*scene.Find(scheduler), "Scheduler", "tween")->number == 1.0f);
    runtime.Tick(0.2f);
    runtime.PullFields(scheduler);
    CHECK(FindField(*scene.Find(scheduler), "Scheduler", "afters")->integer == 10);
    CHECK(FindField(*scene.Find(scheduler), "Scheduler", "everies")->integer == 0);
    const float earlyTween = FindField(*scene.Find(scheduler), "Scheduler", "tween")->number;
    CHECK(std::abs(earlyTween - 0.2f) < 1e-4f);
    runtime.Tick(0.4f);
    runtime.PullFields(scheduler);
    CHECK(FindField(*scene.Find(scheduler), "Scheduler", "afters")->integer == 11);
    CHECK(FindField(*scene.Find(scheduler), "Scheduler", "everies")->integer == 1);
    runtime.Stop();
}

}  // namespace

int main(int argc, char** argv) {
    CheckCounter();
    CheckDestroy();
    CheckCollision();
    CheckJump();
    CheckSpawn();
    CheckVec2Math();
    Check3DMath();
    CheckExpandedApi();
    CheckFixedStep();
    CheckRichFields();
    CheckTimersAndFields();
    const std::filesystem::path library = LibraryPath(argc > 0 ? argv[0] : "scripts");
    CheckLibrary(library);
    CheckAnimationDispatch(library);
    if (g_Failures != 0) {
        std::cerr << g_Failures << " script checks failed\n";
        return 1;
    }
    std::cout << "script checks passed\n";
    return 0;
}

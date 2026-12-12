#include "hyko/Progress.h"
#include "hyko/ScriptRuntime.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/Behavior.h"

#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec3.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

extern "C" HYKO_SCRIPT_EXPORT void HykoRegister(hyko::HykoRegisterApi* api);

void RegisterAll(hyko::ScriptRuntime& runtime) {
    hyko::HykoRegisterApi api;
    api.user = &runtime;
    api.add = [](void* user, const hyko::HykoBehaviorDesc* desc) {
        static_cast<hyko::ScriptRuntime*>(user)->Register(*desc);
    };
    HykoRegister(&api);
}

void AddBehavior(hyko::Scene& scene, hyko::ScriptRuntime& runtime, hyko::EntityId id, const char* name) {
    hyko::ScriptComponent component;
    component.behavior = name;
    CHECK(runtime.FillDefaults(component));
    CHECK(scene.AddScript(id, std::move(component)));
}

float Eps() {
    return 1e-4f;
}

bool Nearly(float a, float b) {
    return std::fabs(a - b) <= Eps();
}

bool NearlyVec(const glm::vec2& a, const glm::vec2& b) {
    return Nearly(a.x, b.x) && Nearly(a.y, b.y);
}

int g_Destroyed = 0;
std::string g_SecondSceneId = "scenes/second.hyko";
std::filesystem::path g_SecondScenePath;

struct KeepAndSwitch : hyko::Behavior {
    void OnStart(hyko::Context& ctx) override {
        ctx.DontDestroy(ctx.Entity());
        ctx.LoadScene(g_SecondSceneId);
    }
};

HYKO_BEHAVIOR(KeepAndSwitch);

struct DestroyCounter : hyko::Behavior {
    void OnDestroy(hyko::Context&) override { g_Destroyed += 1; }
};

HYKO_BEHAVIOR(DestroyCounter);

bool g_InvalidSaveOk = true;
bool g_InvalidLoadOk = true;

struct InvalidSlotSaver : hyko::Behavior {
    void OnStart(hyko::Context& ctx) override {
        g_InvalidSaveOk = ctx.SaveGame("bad/slot");
        g_InvalidLoadOk = ctx.LoadGame("bad/slot");
    }
};

HYKO_BEHAVIOR(InvalidSlotSaver);

bool g_WroteOk = false;
int g_LoadedScore = -1;

struct WriteProgressAndSave : hyko::Behavior {
    void OnStart(hyko::Context& ctx) override {
        ctx.SetProgressInt("score", 42);
        g_WroteOk = ctx.SaveGame("slotA");
    }
};

HYKO_BEHAVIOR(WriteProgressAndSave);

struct LoadProgressAndRead : hyko::Behavior {
    void OnStart(hyko::Context& ctx) override {
        const bool ok = ctx.LoadGame("slotA");
        g_LoadedScore = ok ? ctx.ProgressInt("score", -1) : -1;
    }
};

HYKO_BEHAVIOR(LoadProgressAndRead);

HYKO_EXPORT_BEHAVIORS()

void CheckSceneReplacePersistent() {
    g_Destroyed = 0;

    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_stageg_scene_replace";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);
    g_SecondScenePath = directory / "second.hyko";

    // Save a second scene with entity ids that collide with scene1 ids (1 and 2).
    hyko::Scene scene2;
    scene2.CreateEntity("Incoming1");  // id=1
    scene2.CreateEntity("Incoming2");  // id=2
    const glm::vec4 scene2ClearColor{0.0f, 0.0f, 0.0f, 1.0f};
    CHECK(hyko::SaveScene(scene2, g_SecondScenePath, {}, scene2ClearColor));

    const hyko::EntityId survivorId = 1;

    hyko::Scene scene1;
    const hyko::EntityId survivor = scene1.CreateEntity("Survivor");  // id=1
    CHECK(survivor == survivorId);
    const hyko::EntityId doomed = scene1.CreateEntity("Doomed");  // id=2

    hyko::ScriptRuntime runtime1;
    hyko::ScriptRuntime::Services services1;
    services1.scene = &scene1;
    services1.resolve = [](std::string_view id) -> std::filesystem::path {
        if (id == g_SecondSceneId) {
            return g_SecondScenePath;
        }
        return {};
    };
    runtime1.Bind(std::move(services1));
    RegisterAll(runtime1);

    AddBehavior(scene1, runtime1, survivor, "KeepAndSwitch");
    AddBehavior(scene1, runtime1, doomed, "DestroyCounter");

    runtime1.Start();
    glm::vec4 clearColor{0.0f};
    const std::size_t applied = runtime1.ApplySceneSwitches(4, clearColor);
    CHECK(applied > 0);

    // Survivor is kept and keeps its id.
    CHECK(scene1.Find(survivor) != nullptr);
    CHECK(scene1.Find(survivor)->name == "Survivor");

    // Doomed entity is replaced, so its name is gone.
    bool foundDoomed = false;
    for (const hyko::Entity& entity : scene1.Entities()) {
        if (entity.name == "Doomed") {
            foundDoomed = true;
            break;
        }
    }
    CHECK(!foundDoomed);

    // DestroyCounter behavior instance was released.
    CHECK(g_Destroyed == 1);

    // Incoming entities were remapped above the kept id=1:
    // incoming ids were 1 and 2, so they became 2 and 3.
    CHECK(scene1.Find(2) != nullptr && scene1.Find(2)->name == "Incoming1");
    CHECK(scene1.Find(3) != nullptr && scene1.Find(3)->name == "Incoming2");
    CHECK(scene1.Find(survivor)->scripts.size() == 1);

    runtime1.Stop();
    std::filesystem::remove_all(directory, error);
}

void CheckSaveFormatAndSlotValidation() {
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "hyko_stageg_saves";
    std::error_code error;
    std::filesystem::remove_all(directory, error);
    std::filesystem::create_directories(directory, error);

    // Direct Progress save/load.
    {
        hyko::Progress progress;
        progress.SetBool("b", true);
        progress.SetInt("i", 7);
        progress.SetFloat("f", 3.5f);
        progress.SetVec2("v", glm::vec2{1.25f, -2.5f});
        progress.SetString("s", "hello");

        const std::filesystem::path save = directory / "direct.save.json";
        CHECK(progress.Save(save));

        hyko::Progress loaded;
        CHECK(loaded.Load(save));
        CHECK(loaded.GetBool("b", false));
        CHECK(loaded.GetInt("i", 0) == 7);
        CHECK(loaded.GetFloat("f", 0.0f) == 3.5f);
        const glm::vec2 expectedV{1.25f, -2.5f};
        CHECK(loaded.GetVec2("v", glm::vec2{0.0f}) == expectedV);
        CHECK(loaded.GetString("s", "") == "hello");

        // Unknown version should fail.
        const std::filesystem::path bad = directory / "bad.version.save.json";
        {
            std::ofstream out(bad);
            out << R"({"version": 999, "values": {}})";
        }
        CHECK(!loaded.Load(bad));

        const std::filesystem::path binary = directory / "direct.save";
        CHECK(progress.SaveBinary(binary));
        hyko::Progress fromBinary;
        CHECK(fromBinary.LoadBinary(binary));
        CHECK(fromBinary.GetBool("b", false));
        CHECK(fromBinary.GetInt("i", 0) == 7);
        CHECK(fromBinary.GetString("s", "") == "hello");
    }

    // ScriptRuntime slot validation + save/load.
    {
        const std::filesystem::path savePath = directory / "HykoTest";

        auto saveSlotPath = [savePath](std::string_view slot) -> std::filesystem::path {
            const std::string name(slot);
            return savePath / (name + ".save.json");
        };

        {
            hyko::Scene scene;
            const hyko::EntityId id = scene.CreateEntity("InvalidSaver");
            scene.AddComponent(id, hyko::ComponentType::Transform);
            hyko::ScriptRuntime runtime;
            hyko::ScriptRuntime::Services services;
            services.scene = &scene;
            services.saveSlotPath = saveSlotPath;
            runtime.Bind(std::move(services));
            RegisterAll(runtime);
            AddBehavior(scene, runtime, id, "InvalidSlotSaver");
            runtime.Start();
            runtime.Stop();
            CHECK(!g_InvalidSaveOk);
            CHECK(!g_InvalidLoadOk);
        }

        {
            hyko::Scene scene;
            const hyko::EntityId writer = scene.CreateEntity("Writer");
            scene.AddComponent(writer, hyko::ComponentType::Transform);
            hyko::ScriptRuntime runtime;
            hyko::ScriptRuntime::Services services;
            services.scene = &scene;
            services.saveSlotPath = saveSlotPath;
            runtime.Bind(std::move(services));
            RegisterAll(runtime);
            AddBehavior(scene, runtime, writer, "WriteProgressAndSave");
            runtime.Start();
            runtime.Stop();
            CHECK(g_WroteOk);
        }

        {
            hyko::Scene scene;
            const hyko::EntityId reader = scene.CreateEntity("Reader");
            scene.AddComponent(reader, hyko::ComponentType::Transform);
            hyko::ScriptRuntime runtime;
            hyko::ScriptRuntime::Services services;
            services.scene = &scene;
            services.saveSlotPath = saveSlotPath;
            runtime.Bind(std::move(services));
            RegisterAll(runtime);
            AddBehavior(scene, runtime, reader, "LoadProgressAndRead");
            runtime.Start();
            runtime.Stop();
            CHECK(g_LoadedScore == 42);
        }
    }

    std::filesystem::remove_all(directory, error);
}

void CheckParticleSimulation() {
    hyko::Scene scene;
    const hyko::EntityId emitterId = scene.CreateEntity("Emitter");
    CHECK(scene.AddComponent(emitterId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& emitter = *scene.Find(emitterId)->particles;

    scene.BeginPlay();

    emitter.spawnRate = 10.0f;
    emitter.lifetime = 1.0f;
    emitter.velocity = glm::vec3{1.0f, 0.0f, 0.0f};
    emitter.velocityVariance = glm::vec3{0.0f};
    emitter.gravityScale = 0.0f;
    emitter.maxParticles = 4;

    scene.SimulateParticles(0.1f);
    CHECK(scene.ActiveParticleCount(emitterId) == 1);
    std::vector<glm::vec2> positions = scene.ActiveParticlePositions(emitterId);
    CHECK(positions.size() == 1);
    CHECK(NearlyVec(positions[0], glm::vec2{0.0f, 0.0f}));

    scene.SimulateParticles(0.1f);
    CHECK(scene.ActiveParticleCount(emitterId) == 2);
    positions = scene.ActiveParticlePositions(emitterId);
    CHECK(positions.size() == 2);
    // Existing particle moved, newly spawned particle stays at origin (spawn happens after update).
    CHECK(NearlyVec(positions[0], glm::vec2{0.1f, 0.0f}));
    CHECK(NearlyVec(positions[1], glm::vec2{0.0f, 0.0f}));

    // Pool cap: if dt spawns more than maxParticles, the emitter reuses the oldest slot.
    emitter.maxParticles = 1;
    scene.SimulateParticles(0.2f);
    CHECK(scene.ActiveParticleCount(emitterId) == 1);
    positions = scene.ActiveParticlePositions(emitterId);
    CHECK(positions.size() == 1);
    CHECK(NearlyVec(positions[0], glm::vec2{0.0f, 0.0f}));

    // Positive gravity accelerates particles downward (-Y).
    emitter.velocity = glm::vec3{0.0f};
    emitter.gravityScale = 10.0f;
    emitter.spawnRate = 0.0f;
    scene.BurstParticles(emitterId, 1);
    scene.SimulateParticles(0.1f);
    positions = scene.ActiveParticlePositions(emitterId);
    CHECK(positions.size() == 1);
    CHECK(positions[0].y < 0.0f);
}

void CheckParticlePlayback() {
    hyko::Scene scene;
    const hyko::EntityId emitterId = scene.CreateEntity("Emitter");
    CHECK(scene.AddComponent(emitterId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& emitter = *scene.Find(emitterId)->particles;
    emitter.spawnRate = 10.0f;
    emitter.lifetime = 5.0f;
    emitter.velocity = glm::vec3{0.0f};
    emitter.looping = false;
    emitter.duration = 0.1f;
    emitter.playOnStart = false;
    emitter.maxParticles = 32;

    scene.SimulateParticles(0.2f);
    CHECK(scene.ActiveParticleCount(emitterId) == 0);
    CHECK(!scene.ParticlesPlaying(emitterId));

    scene.PlayParticles(emitterId);
    scene.SimulateParticles(0.1f);
    CHECK(scene.ActiveParticleCount(emitterId) == 1);
    CHECK(!scene.ParticlesPlaying(emitterId));

    const std::size_t beforeStop = scene.ActiveParticleCount(emitterId);
    scene.PlayParticles(emitterId);
    scene.StopParticles(emitterId);
    scene.SimulateParticles(0.2f);
    CHECK(scene.ActiveParticleCount(emitterId) == beforeStop);

    scene.BurstParticles(emitterId, 4);
    CHECK(scene.ActiveParticleCount(emitterId) == beforeStop + 4);

    emitter.spawnRate = 0.0f;
    emitter.duration = 0.0f;
    scene.StopParticles(emitterId);
    scene.SimulateParticles(1.0f);
    scene.BurstParticles(emitterId, 3);
    CHECK(scene.ActiveParticleCount(emitterId) == beforeStop + 4 + 3);
}

void CheckParticleShapesAndMotion() {
    hyko::Scene scene;
    const hyko::EntityId emitterId = scene.CreateEntity("Emitter");
    CHECK(scene.AddComponent(emitterId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& emitter = *scene.Find(emitterId)->particles;
    emitter.spawnRate = 0.0f;
    emitter.playOnStart = false;
    emitter.lifetime = 2.0f;
    emitter.velocity = glm::vec3{0.0f, 1.0f, 0.0f};
    emitter.velocityVariance = glm::vec3{0.0f};
    emitter.maxParticles = 64;
    emitter.shape = hyko::ParticleShape::Circle;
    emitter.shapeEdge = true;
    emitter.shapeRadius = 2.0f;

    scene.BurstParticles(emitterId, 12);
    const std::vector<glm::vec2> circle = scene.ActiveParticlePositions(emitterId);
    CHECK(circle.size() == 12);
    for (const glm::vec2& position : circle) {
        CHECK(Nearly(glm::length(position), 2.0f));
    }

    emitter.shape = hyko::ParticleShape::Cone;
    emitter.shapeRadius = 0.0f;
    emitter.shapeAngleDegrees = 20.0f;
    emitter.maxParticles = 16;
    scene.BurstParticles(emitterId, 16);
    const std::vector<glm::vec3> cone = scene.ActiveParticleVelocities(emitterId);
    CHECK(cone.size() == 16);
    const float minDot = std::cos(glm::radians(20.5f));
    for (const glm::vec3& velocity : cone) {
        CHECK(glm::length(velocity) > 0.5f);
        const glm::vec3 direction = glm::normalize(velocity);
        CHECK(glm::dot(direction, glm::vec3(0.0f, 1.0f, 0.0f)) >= minDot);
    }

    hyko::Scene dragScene;
    const hyko::EntityId dragId = dragScene.CreateEntity("Drag");
    CHECK(dragScene.AddComponent(dragId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& drag = *dragScene.Find(dragId)->particles;
    drag.spawnRate = 0.0f;
    drag.playOnStart = false;
    drag.lifetime = 2.0f;
    drag.velocity = glm::vec3{1.0f, 0.0f, 0.0f};
    drag.drag = 1.0f;
    dragScene.BurstParticles(dragId, 1);
    dragScene.SimulateParticles(0.5f);
    const std::vector<glm::vec3> dragVelocity = dragScene.ActiveParticleVelocities(dragId);
    CHECK(dragVelocity.size() == 1);
    CHECK(Nearly(dragVelocity[0].x, std::exp(-0.5f)));
    CHECK(dragScene.ActiveParticlePositions(dragId)[0].x < 0.4f);

    hyko::Scene spinScene;
    const hyko::EntityId spinId = spinScene.CreateEntity("Spin");
    CHECK(spinScene.AddComponent(spinId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& spin = *spinScene.Find(spinId)->particles;
    spin.spawnRate = 0.0f;
    spin.playOnStart = false;
    spin.lifetime = 2.0f;
    spin.angularVelocityDegrees = 90.0f;
    spinScene.BurstParticles(spinId, 1);
    spinScene.SimulateParticles(0.5f);
    const std::vector<float> rotations = spinScene.ActiveParticleRotations(spinId);
    CHECK(rotations.size() == 1);
    CHECK(Nearly(rotations[0], glm::radians(45.0f)));

    hyko::Scene localScene;
    const hyko::EntityId localId = localScene.CreateEntity("Local");
    CHECK(localScene.AddComponent(localId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& local = *localScene.Find(localId)->particles;
    local.spawnRate = 0.0f;
    local.playOnStart = false;
    local.lifetime = 2.0f;
    local.localSpace = true;
    local.velocity = glm::vec3{1.0f, 0.0f, 0.0f};
    localScene.BurstParticles(localId, 1);
    localScene.Find(localId)->transform->position = glm::vec3{5.0f, 0.0f, 0.0f};
    CHECK(NearlyVec(localScene.ActiveParticlePositions(localId)[0], glm::vec2{5.0f, 0.0f}));
    localScene.SimulateParticles(0.1f);
    CHECK(NearlyVec(localScene.ActiveParticlePositions(localId)[0], glm::vec2{5.1f, 0.0f}));
}

void CheckParticleSerialization() {
    hyko::Scene scene;
    const hyko::EntityId emitterId = scene.CreateEntity("Emitter");
    CHECK(scene.AddComponent(emitterId, hyko::ComponentType::ParticleEmitter));
    hyko::ParticleEmitterComponent& emitter = *scene.Find(emitterId)->particles;
    emitter.looping = false;
    emitter.duration = 0.25f;
    emitter.playOnStart = false;
    emitter.shape = hyko::ParticleShape::Circle;
    emitter.shapeEdge = true;
    emitter.shapeRadius = 1.5f;
    emitter.drag = 2.5f;
    emitter.localSpace = true;
    emitter.sheetFps = 12.0f;
    emitter.renderMode = hyko::ParticleRenderMode::Mesh;
    emitter.meshPrimitive = hyko::MeshPrimitive::Sphere;
    emitter.velocity = glm::vec3{1.0f, 2.0f, 3.0f};

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko-particles-roundtrip.hyko";
    CHECK(hyko::SaveScene(scene, path, {}, glm::vec4(0.0f)));
    hyko::Scene loaded;
    glm::vec4 clear(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, clear));
    const hyko::Entity* saved = loaded.Find(emitterId);
    CHECK(saved != nullptr && saved->particles);
    if (saved != nullptr && saved->particles) {
        const hyko::ParticleEmitterComponent& copy = *saved->particles;
        CHECK(!copy.looping);
        CHECK(Nearly(copy.duration, 0.25f));
        CHECK(!copy.playOnStart);
        CHECK(copy.shape == hyko::ParticleShape::Circle);
        CHECK(copy.shapeEdge);
        CHECK(Nearly(copy.shapeRadius, 1.5f));
        CHECK(Nearly(copy.drag, 2.5f));
        CHECK(copy.localSpace);
        CHECK(Nearly(copy.sheetFps, 12.0f));
        CHECK(copy.renderMode == hyko::ParticleRenderMode::Mesh);
        CHECK(copy.meshPrimitive == hyko::MeshPrimitive::Sphere);
        CHECK(Nearly(copy.velocity.x, 1.0f) && Nearly(copy.velocity.y, 2.0f) && Nearly(copy.velocity.z, 3.0f));
    }
    std::error_code error;
    std::filesystem::remove(path, error);
}

}  // namespace

int main() {
    CheckSceneReplacePersistent();
    CheckSaveFormatAndSlotValidation();
    CheckParticleSimulation();
    CheckParticlePlayback();
    CheckParticleShapesAndMotion();
    CheckParticleSerialization();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " stage G checks failed\n";
        return 1;
    }
    std::cout << "stage G checks passed\n";
    return 0;
}


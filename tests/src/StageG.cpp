#include "hyko/Progress.h"
#include "hyko/ScriptRuntime.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/Behavior.h"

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
    emitter.velocity = glm::vec2{1.0f, 0.0f};
    emitter.velocityVariance = glm::vec2{0.0f, 0.0f};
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
}

}  // namespace

int main() {
    CheckSceneReplacePersistent();
    CheckSaveFormatAndSlotValidation();
    CheckParticleSimulation();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " stage G checks failed\n";
        return 1;
    }
    std::cout << "stage G checks passed\n";
    return 0;
}


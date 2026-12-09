#include "hyko/Behavior.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"

#include <glm/vec4.hpp>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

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

struct LifecycleProbe : hyko::Behavior {
    static inline int starts = 0;
    static inline int updates = 0;
    static inline int events = 0;
    static inline bool tagMatched = false;
    static inline std::size_t taggedCount = 0;
    static inline bool activeSelf = false;
    static inline bool activeInHierarchy = false;

    void OnStart(hyko::Context& ctx) override {
        ++starts;
        activeSelf = ctx.IsActiveSelf(ctx.Entity());
        activeInHierarchy = ctx.IsActive(ctx.Entity());
        tagMatched = ctx.HasTag(ctx.Entity(), "Enemy") && ctx.Tag(ctx.Entity()) == "Enemy";
        taggedCount = ctx.FindByTag("Enemy").size();
    }

    void OnUpdate(hyko::Context& ctx, float dt) override {
        (void)ctx;
        (void)dt;
        ++updates;
    }

    void OnEvent(hyko::Context& ctx, std::string_view name, std::string_view payload) override {
        (void)ctx;
        (void)name;
        (void)payload;
        ++events;
    }
};

void CheckEntityIndexConsistency() {
    hyko::Scene scene;
    const hyko::EntityId a = scene.CreateEntity("A");
    const hyko::EntityId b = scene.CreateEntity("B");
    const hyko::EntityId c = scene.CreateEntity("C");
    const hyko::EntityId child = scene.CreateEntity("Child", a);

    CHECK(scene.Find(a) != nullptr && scene.Find(a)->name == "A");
    CHECK(scene.Find(b) != nullptr && scene.Find(b)->name == "B");
    CHECK(scene.Find(c) != nullptr && scene.Find(c)->name == "C");
    CHECK(scene.Find(child) != nullptr && scene.Find(child)->parent == a);

    CHECK(scene.MoveBefore(c, a));
    CHECK(scene.Find(a) != nullptr && scene.Find(a)->name == "A");
    CHECK(scene.Find(b) != nullptr && scene.Find(b)->name == "B");
    CHECK(scene.Find(c) != nullptr && scene.Find(c)->name == "C");

    CHECK(scene.MoveAfter(a, b));
    CHECK(scene.MoveToEnd(c, hyko::kNullEntity));
    CHECK(scene.Find(a) != nullptr && scene.Find(a)->name == "A");
    CHECK(scene.Find(b) != nullptr && scene.Find(b)->name == "B");
    CHECK(scene.Find(c) != nullptr && scene.Find(c)->name == "C");

    scene.DestroyEntity(a);
    CHECK(scene.Find(a) == nullptr);
    CHECK(scene.Find(child) == nullptr);
    CHECK(scene.Find(b) != nullptr && scene.Find(b)->name == "B");
    CHECK(scene.Find(c) != nullptr && scene.Find(c)->name == "C");

    CHECK(scene.SetPersistent(b, true));
    hyko::Scene incoming;
    const hyko::EntityId fresh = incoming.CreateEntity("Fresh");
    CHECK(incoming.Find(fresh) != nullptr);
    scene.ReplaceKeepingPersistent(std::move(incoming));
    CHECK(scene.Find(b) != nullptr && scene.Find(b)->name == "B");
    CHECK(scene.Find(c) != nullptr && scene.Find(c)->name == "Fresh");
    CHECK(scene.Entities().size() == 2);
    for (const hyko::Entity& e : scene.Entities()) {
        CHECK(scene.Find(e.id) != nullptr);
        CHECK(scene.Find(e.id)->id == e.id);
    }
}

void CheckActiveFlagAndSystems() {
    hyko::Scene scene;
    const hyko::EntityId parent = scene.CreateEntity("Parent");
    const hyko::EntityId child = scene.CreateEntity("Child", parent);

    CHECK(scene.AddComponent(parent, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(child, hyko::ComponentType::Sprite));
    CHECK(scene.AddComponent(child, hyko::ComponentType::Camera));
    scene.Find(child)->camera->primary = true;
    CHECK(scene.AddComponent(child, hyko::ComponentType::Ui));
    CHECK(scene.AddComponent(child, hyko::ComponentType::BoxCollider));

    const hyko::EntityId other = scene.CreateEntity("Other");
    CHECK(scene.AddComponent(other, hyko::ComponentType::BoxCollider));

    CHECK(scene.IsActiveInHierarchy(parent));
    CHECK(scene.IsActiveInHierarchy(child));
    CHECK(scene.Drawables().size() == 2);
    CHECK(scene.PrimaryCamera() != nullptr && scene.PrimaryCamera()->id == child);
    CHECK(scene.IsUiVisible(child));
    CHECK(scene.OverlapContacts().size() == 1);

    // Disable parent -> child is disabled in hierarchy.
    CHECK(scene.SetActive(parent, false));
    CHECK(!scene.IsActiveInHierarchy(parent));
    CHECK(!scene.IsActiveInHierarchy(child));
    CHECK(scene.Drawables().empty());
    CHECK(scene.PrimaryCamera() == nullptr);
    CHECK(!scene.IsUiVisible(child));
    CHECK(scene.OverlapContacts().empty());

    // PhysicsWorld removes bodies for disabled entities and recreates them when re-enabled.
    hyko::PhysicsWorld physics;
    physics.Step(scene, 1.0f / 60.0f, nullptr);
    CHECK(!physics.Raycast(glm::vec2(-2.0f, 0.0f), glm::vec2(4.0f, 0.0f)).hit ||
          physics.Raycast(glm::vec2(-2.0f, 0.0f), glm::vec2(4.0f, 0.0f)).entity == other);

    CHECK(scene.SetActive(parent, true));
    CHECK(scene.IsActiveInHierarchy(child));
    CHECK(scene.Drawables().size() == 2);
    CHECK(scene.PrimaryCamera() != nullptr && scene.PrimaryCamera()->id == child);
    CHECK(scene.IsUiVisible(child));
    CHECK(scene.OverlapContacts().size() == 1);
}

void CheckTagsAndScripting() {
    LifecycleProbe::starts = 0;
    LifecycleProbe::updates = 0;
    LifecycleProbe::events = 0;
    LifecycleProbe::tagMatched = false;
    LifecycleProbe::taggedCount = 0;
    LifecycleProbe::activeSelf = false;
    LifecycleProbe::activeInHierarchy = false;

    hyko::Scene scene;
    const hyko::EntityId parent = scene.CreateEntity("Parent");
    const hyko::EntityId enemy1 = scene.CreateEntity("Enemy1", parent);
    const hyko::EntityId enemy2 = scene.CreateEntity("Enemy2");

    CHECK(scene.SetTag(enemy1, "Enemy"));
    CHECK(scene.SetTag(enemy2, "Enemy"));
    CHECK(scene.HasTag(enemy1, "Enemy"));
    CHECK(!scene.HasTag(parent, "Enemy"));
    CHECK(scene.FindByTag("Enemy").size() == 2);

    hyko::ScriptComponent script;
    script.behavior = "LifecycleProbe";
    CHECK(scene.AddScript(enemy1, script));

    // Start with parent disabled: OnStart and OnUpdate must not run yet.
    CHECK(scene.SetActive(parent, false));

    hyko::ScriptRuntime runtime;
    hyko::HykoBehaviorDesc desc;
    desc.name = "LifecycleProbe";
    desc.create = &hyko::detail::CreateBehavior<LifecycleProbe>;
    desc.destroy = &hyko::detail::DestroyBehavior<LifecycleProbe>;
    desc.onStart = &hyko::detail::StartThunk<LifecycleProbe>;
    desc.onUpdate = &hyko::detail::UpdateThunk<LifecycleProbe>;
    desc.onEvent = &hyko::detail::EventThunk<LifecycleProbe>;
    runtime.Register(desc);

    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    runtime.Bind(services);

    runtime.Start();
    runtime.Tick(0.016f);
    CHECK(LifecycleProbe::starts == 0);
    CHECK(LifecycleProbe::updates == 0);

    // Enable parent: OnStart runs on next tick, then OnUpdate runs.
    CHECK(scene.SetActive(parent, true));
    runtime.Tick(0.016f);
    CHECK(LifecycleProbe::starts == 1);
    CHECK(LifecycleProbe::events == 0);
    CHECK(LifecycleProbe::activeSelf);
    CHECK(LifecycleProbe::activeInHierarchy);
    CHECK(LifecycleProbe::tagMatched);
    CHECK(LifecycleProbe::taggedCount == 2);

    // Disable again: OnUpdate is skipped.
    const int updatesBefore = LifecycleProbe::updates;
    CHECK(scene.SetActive(enemy1, false));
    runtime.Tick(0.016f);
    CHECK(LifecycleProbe::updates == updatesBefore);

    runtime.Stop();
}

void CheckSerializationRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId a = scene.CreateEntity("ActiveTagged");
    const hyko::EntityId b = scene.CreateEntity("InactiveUntagged");
    CHECK(scene.SetTag(a, "Player"));
    CHECK(scene.SetActive(b, false));

    const std::filesystem::path tempPath = std::filesystem::temp_directory_path() / "hyko_scene_lifecycle_test.hyko";
    hyko::SceneAssetLookup assets;
    glm::vec4 clearColor(0.1f, 0.2f, 0.3f, 1.0f);
    CHECK(hyko::SaveScene(scene, tempPath, assets, clearColor));

    hyko::Scene loaded;
    glm::vec4 loadedClear(0.0f);
    CHECK(hyko::LoadScene(loaded, tempPath, assets, loadedClear));
    CHECK(loaded == scene);
    CHECK(loaded.Find(a) != nullptr && loaded.Find(a)->tag == "Player" && loaded.Find(a)->active);
    CHECK(loaded.Find(b) != nullptr && loaded.Find(b)->tag.empty() && !loaded.Find(b)->active);

    std::error_code ec;
    std::filesystem::remove(tempPath, ec);
}

}  // namespace

int main() {
    CheckEntityIndexConsistency();
    CheckActiveFlagAndSystems();
    CheckTagsAndScripting();
    CheckSerializationRoundTrip();

    if (g_Failures != 0) {
        std::cerr << g_Failures << " failure(s)\n";
        return 1;
    }
    return 0;
}

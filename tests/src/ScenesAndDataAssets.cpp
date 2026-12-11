#include "hyko/AssetDatabase.h"
#include "hyko/Behavior.h"
#include "hyko/DataAsset.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"

#include <glm/vec4.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
        ++g_Failures;
    }
}

#define EXPECT(expr) Expect((expr), #expr, __LINE__)

struct WeaponData {
    std::string displayName = "Sword";
    int damage = 10;
    float fireRate = 1.5f;
};

HYKO_DATA_ASSET(
    WeaponData,
    HYKO_FIELD(displayName),
    HYKO_FIELD(damage),
    HYKO_FIELD(fireRate));

struct TestLoaderBehavior : hyko::Behavior {
    hyko::DataAssetRef<WeaponData> weapon;
    std::string loadedName;
    int loadedDamage = 0;
    float loadedRate = 0.0f;
    int loadedCount = 0;
    bool hudLoaded = false;

    void OnStart(hyko::Context& ctx) {
        WeaponData data;
        if (ctx.LoadDataAsset(weapon, data)) {
            loadedName = data.displayName;
            loadedDamage = data.damage;
            loadedRate = data.fireRate;
        }
        loadedCount = ctx.LoadedSceneCount();
        hudLoaded = ctx.IsSceneLoaded("scenes/hud.hyko");
    }
};

HYKO_BEHAVIOR(
    TestLoaderBehavior,
    HYKO_FIELD(weapon),
    HYKO_FIELD(loadedName),
    HYKO_FIELD(loadedDamage),
    HYKO_FIELD(loadedRate),
    HYKO_FIELD(loadedCount),
    HYKO_FIELD(hudLoaded));

void TestAdditiveScenesAndPersistence() {
    hyko::Scene mainScene;
    mainScene.SetPrimaryScene("scenes/main.hyko", "Main");
    const hyko::EntityId player = mainScene.CreateEntity("Player");
    mainScene.SetPersistent(player, true);
    const hyko::EntityId tree = mainScene.CreateEntity("Tree");

    hyko::Scene hudScene;
    const hyko::EntityId hudRoot = hudScene.CreateEntity("HudRoot");
    hudScene.CreateEntity("HealthBar", hudRoot);

    EXPECT(mainScene.LoadAdditive(std::move(hudScene), "scenes/hud.hyko", "HUD"));
    EXPECT(mainScene.LoadedScenes().size() == 2);
    EXPECT(mainScene.IsSceneLoaded("scenes/main.hyko"));
    EXPECT(mainScene.IsSceneLoaded("scenes/hud.hyko"));
    EXPECT(mainScene.Entities().size() == 4);

    // Move Tree into HUD scene and verify ExtractSubScene.
    EXPECT(mainScene.MoveEntityToScene(tree, "scenes/hud.hyko"));
    hyko::Scene extractedHud = mainScene.ExtractSubScene("scenes/hud.hyko");
    EXPECT(extractedHud.Entities().size() == 3);

    // Unload HUD scene: Tree + HudRoot + HealthBar should be removed, Player stays.
    EXPECT(mainScene.UnloadScene("scenes/hud.hyko"));
    EXPECT(!mainScene.IsSceneLoaded("scenes/hud.hyko"));
    EXPECT(mainScene.Entities().size() == 1);
    EXPECT(mainScene.Find(player) != nullptr);
    EXPECT(mainScene.Find(tree) == nullptr);
}

void TestDataAssetsAndScriptRuntime() {
    const std::filesystem::path tempRoot =
        std::filesystem::temp_directory_path() / "hyko_test_scenes_and_data_assets";
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    std::filesystem::create_directories(tempRoot / "assets" / "data", ec);
    std::filesystem::create_directories(tempRoot / "scenes", ec);

    // 1. Save a DataAsset file and index it in AssetDatabase.
    hyko::ScriptRuntime runtime;
    for (const hyko::HykoBehaviorDesc& desc : hyko::detail::RegisteredBehaviors()) {
        runtime.Register(desc);
    }
    for (const hyko::HykoDataAssetDesc& desc : hyko::detail::RegisteredDataAssets()) {
        runtime.RegisterDataAsset(desc);
    }
    EXPECT(runtime.HasDataAsset("WeaponData"));

    hyko::DataAssetDocument doc;
    doc.type = "WeaponData";
    EXPECT(runtime.FillDataAssetDefaults("WeaponData", doc.fields));
    for (hyko::ScriptField& field : doc.fields) {
        if (field.name == "displayName") field.text = "Plasma Rifle";
        if (field.name == "damage") field.integer = 42;
        if (field.name == "fireRate") field.number = 0.25f;
    }
    const std::filesystem::path weaponPath = tempRoot / "assets" / "data" / "plasma.asset";
    EXPECT(hyko::SaveDataAssetFile(weaponPath, doc));

    hyko::AssetDatabase db;
    db.Scan(tempRoot, true);
    const std::string weaponGuid = db.GuidForPath(weaponPath);
    EXPECT(hyko::IsValidGuid(weaponGuid));
    EXPECT(hyko::DetectAssetType(weaponPath) == hyko::AssetType::DataAsset);

    // 2. Save an additive HUD scene on disk.
    hyko::Scene hudDisk;
    hudDisk.CreateEntity("HudCanvas");
    const std::filesystem::path hudPath = tempRoot / "scenes" / "hud.hyko";
    EXPECT(hyko::SaveScene(hudDisk, hudPath, {}, glm::vec4(0.0f)));

    // 3. Run ScriptRuntime with a behavior that loads the DataAsset by GUID and checks additive scenes.
    hyko::Scene scene;
    scene.SetPrimaryScene("scenes/main.hyko", "Main");
    const hyko::EntityId loader = scene.CreateEntity("Loader");
    hyko::ScriptComponent script;
    script.behavior = "TestLoaderBehavior";
    EXPECT(runtime.FillDefaults(script));
    for (hyko::ScriptField& field : script.fields) {
        if (field.name == "weapon") {
            field.text = weaponGuid;
        }
    }
    EXPECT(scene.AddScript(loader, script));

    hyko::ScriptRuntime::Services services;
    services.scene = &scene;
    services.resolve = [&](std::string_view id) { return db.Resolve(id); };
    runtime.Bind(services);

    // Load HUD additively before Start so OnStart sees it.
    hyko::Scene hudIncoming;
    glm::vec4 clearColor(0.0f);
    EXPECT(hyko::LoadScene(hudIncoming, hudPath, {}, clearColor));
    EXPECT(scene.LoadAdditive(std::move(hudIncoming), "scenes/hud.hyko", "HUD", hudPath));

    runtime.Start();
    runtime.PullFields(loader);

    const hyko::Entity* entity = scene.Find(loader);
    EXPECT(entity != nullptr && !entity->scripts.empty());
    std::string gotName;
    int gotDamage = 0;
    float gotRate = 0.0f;
    int gotCount = 0;
    bool gotHud = false;
    for (const hyko::ScriptField& field : entity->scripts[0].fields) {
        if (field.name == "loadedName") gotName = field.text;
        if (field.name == "loadedDamage") gotDamage = field.integer;
        if (field.name == "loadedRate") gotRate = field.number;
        if (field.name == "loadedCount") gotCount = field.integer;
        if (field.name == "hudLoaded") gotHud = field.boolean;
    }
    EXPECT(gotName == "Plasma Rifle");
    EXPECT(gotDamage == 42);
    EXPECT(std::abs(gotRate - 0.25f) < 1e-4f);
    EXPECT(gotCount == 2);
    EXPECT(gotHud);

    runtime.Stop();
    std::filesystem::remove_all(tempRoot, ec);
}

}  // namespace

int main() {
    TestAdditiveScenesAndPersistence();
    TestDataAssetsAndScriptRuntime();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " test(s) failed\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

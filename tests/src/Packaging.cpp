#include "hyko/AssetPack.h"
#include "hyko/AssetRefs.h"
#include "hyko/Behavior.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/ScriptRuntime.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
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

void WriteText(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

bool Has(const std::vector<std::string>& paths, const std::string& suffix) {
    for (const std::string& path : paths) {
        if (path == suffix || path.ends_with(suffix)) {
            return true;
        }
    }
    return false;
}

bool Named(const hyko::Scene& scene, const char* name) {
    for (const hyko::Entity& entity : scene.Entities()) {
        if (entity.name == name) {
            return true;
        }
    }
    return false;
}

void CheckReferences() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hyko_asset_refs";
    std::filesystem::remove_all(root);
    WriteText(root / "scenes" / "level.hyko",
        R"({"entities":[{"sprite":"hero.sprite","prefab":"props/crate.prefab"}]})");
    WriteText(root / "assets" / "hero.sprite", R"({"image":"hero.png"})");
    WriteText(root / "assets" / "hero.png", "png");
    WriteText(root / "assets" / "props" / "crate.prefab", "{}");
    WriteText(root / "assets" / "unused.png", "nope");

    const std::vector<std::string> refs = hyko::CollectReferencedAssets(root);
    CHECK(Has(refs, "scenes/level.hyko"));
    CHECK(Has(refs, "assets/hero.sprite"));
    CHECK(Has(refs, "assets/hero.png"));
    CHECK(Has(refs, "assets/props/crate.prefab"));
    CHECK(!Has(refs, "unused.png"));
    std::filesystem::remove_all(root);
}

void CheckPack() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hyko_asset_pack";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const std::filesystem::path source = root / "hello.txt";
    WriteText(source, std::string(4096, 'a'));

    hyko::PackFile file;
    file.key = "assets/hello.txt";
    file.source = source;
    std::string error;
    const std::filesystem::path pak = root / "game.pak";
    CHECK(hyko::AssetPack::Write(pak, {file}, error));

    hyko::AssetPack pack;
    CHECK(pack.Open(pak));
    std::vector<std::uint8_t> bytes;
    CHECK(pack.Read("assets/hello.txt", bytes));
    CHECK(bytes.size() == 4096);
    if (bytes.size() == 4096) {
        CHECK(bytes.front() == 'a' && bytes.back() == 'a');
    }
    CHECK(!pack.Read("assets/missing.txt", bytes));
    pack.Close();
    std::filesystem::remove_all(root);
}

struct ImmediateLoader : hyko::Behavior {
    void OnUpdate(hyko::Context& ctx, float) override { ctx.LoadScene("sync.hyko"); }
};

HYKO_BEHAVIOR(ImmediateLoader);
HYKO_EXPORT_BEHAVIORS();

extern "C" HYKO_SCRIPT_EXPORT void HykoRegister(hyko::HykoRegisterApi* api);

void RegisterAll(hyko::ScriptRuntime& runtime) {
    hyko::HykoRegisterApi api;
    api.user = &runtime;
    api.add = [](void* user, const hyko::HykoBehaviorDesc* desc) {
        static_cast<hyko::ScriptRuntime*>(user)->Register(*desc);
    };
    HykoRegister(&api);
}

void CheckAsyncLoad() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hyko_async_scene";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);

    hyko::Scene next;
    next.CreateEntity("Next");
    hyko::Scene synced;
    synced.CreateEntity("Synced");
    glm::vec4 clear{0.1f, 0.2f, 0.3f, 1.0f};
    CHECK(hyko::SaveScene(next, root / "next.hyko", {}, clear));
    CHECK(hyko::SaveScene(synced, root / "sync.hyko", {}, clear));

    hyko::Scene current;
    current.CreateEntity("Current");
    hyko::ScriptRuntime runtime;
    hyko::ScriptRuntime::Services services;
    services.scene = &current;
    services.resolve = [root](std::string_view id) { return root / std::string(id); };
    runtime.Bind(std::move(services));
    runtime.Start();
    CHECK(runtime.LoadSceneAsync("next.hyko"));

    bool swapped = false;
    for (int frame = 0; frame < 1000 && !swapped; ++frame) {
        swapped = runtime.PumpAsyncSceneLoad(clear);
        if (!swapped) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    CHECK(swapped);
    CHECK(runtime.SceneLoadProgress() > 0.99f);
    CHECK(Named(current, "Next"));
    CHECK(!Named(current, "Current"));

    hyko::Scene immediate;
    const hyko::EntityId loader = immediate.CreateEntity("Loader");
    hyko::ScriptRuntime syncRuntime;
    hyko::ScriptRuntime::Services syncServices;
    syncServices.scene = &immediate;
    syncServices.resolve = [root](std::string_view id) { return root / std::string(id); };
    syncRuntime.Bind(std::move(syncServices));
    RegisterAll(syncRuntime);
    hyko::ScriptComponent component;
    component.behavior = "ImmediateLoader";
    CHECK(syncRuntime.FillDefaults(component));
    CHECK(immediate.AddScript(loader, std::move(component)));
    syncRuntime.Start();
    syncRuntime.Tick(1.0f / 60.0f);
    CHECK(syncRuntime.ApplySceneSwitches(1, clear) == 1);
    CHECK(Named(immediate, "Synced"));
    CHECK(!Named(immediate, "Loader"));

    runtime.Stop();
    syncRuntime.Stop();
    std::filesystem::remove_all(root);
}

}  // namespace

int main() {
    CheckReferences();
    CheckPack();
    CheckAsyncLoad();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " packaging checks failed\n";
        return 1;
    }
    std::cout << "packaging ok\n";
    return 0;
}

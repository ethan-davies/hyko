#include "session/Exporter.h"
#include "session/Project.h"

#include "hyko/AssetPack.h"
#include "hyko/AssetPath.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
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

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

std::optional<Project> CreateFixtureProject(const std::filesystem::path& projectDir) {
    CHECK(WriteText(projectDir / "hyko.project", R"({
  "name": "DemoGame",
  "lastScene": "scenes/main.hyko"
})"));
    CHECK(WriteText(projectDir / "scenes" / "main.hyko", R"({
  "version": 3,
  "nextId": 2,
  "entities": [
    {
      "id": 1,
      "name": "Hero",
      "sprite": {"sprite": "hero.sprite"}
    }
  ]
})"));
    CHECK(WriteText(projectDir / "assets" / "hero.sprite", R"({"image": "hero.png"})"));
    CHECK(WriteText(projectDir / "assets" / "hero.png", "png-data"));
    CHECK(WriteText(projectDir / "assets" / "unused.png", "unused-data"));
    CHECK(WriteText(projectDir / "assets" / "extra" / "notes.txt", "extra-content"));
    CHECK(WriteText(projectDir / "input.json", R"({"version": 1, "actions": {}})"));
    return Project::Open(projectDir);
}

void CheckValidationErrors(const Project& project, const std::filesystem::path& outParent) {
    ExportOptions badName;
    badName.appName = "bad:name";
    badName.outputParent = outParent;
    const ExportResult badNameRes = ExportGameProject(project, badName);
    CHECK(!badNameRes.ok);
    CHECK(!badNameRes.error.empty());
    CHECK(!std::filesystem::exists(outParent / "bad:name"));

    ExportOptions noOut;
    noOut.appName = "ValidName";
    const ExportResult noOutRes = ExportGameProject(project, noOut);
    CHECK(!noOutRes.ok);
    CHECK(!noOutRes.error.empty());
}

void CheckPrunedExport(const Project& project, const std::filesystem::path& outParent) {
    ExportOptions options;
    options.appName = "PrunedApp";
    options.windowTitle = "My Title";
    options.windowWidth = 100;
    options.windowHeight = 50;
    options.startScene = project.Scenes() / "main.hyko";
    options.outputParent = outParent;
    options.pruneAssets = true;
    options.packAssets = false;
    options.includeDirectories = "extra";

    float lastProgress = 0.0f;
    const ExportResult res = ExportGameProject(project, options, [&](float progress, const std::string&) {
        lastProgress = progress;
    });
    CHECK(res.ok);
    if (!res.ok) {
        std::cerr << "Pruned export error: " << res.error << '\n';
        return;
    }
    CHECK(lastProgress >= 0.99f);

    const std::filesystem::path& dir = res.outputDir;
#if defined(_WIN32)
    CHECK(std::filesystem::is_regular_file(dir / "PrunedApp.exe"));
#else
    CHECK(std::filesystem::is_regular_file(dir / "PrunedApp"));
#endif
    CHECK(std::filesystem::is_regular_file(dir / "scenes" / "main.hyko"));
    CHECK(std::filesystem::is_regular_file(dir / "assets" / "hero.sprite"));
    CHECK(std::filesystem::is_regular_file(dir / "assets" / "hero.png"));
    CHECK(!std::filesystem::exists(dir / "assets" / "unused.png"));
    CHECK(std::filesystem::is_regular_file(dir / "assets" / "extra" / "notes.txt"));
    CHECK(std::filesystem::is_regular_file(dir / "input.json"));

    if (std::filesystem::is_directory(hyko::AssetPath("shaders"))) {
        CHECK(std::filesystem::is_directory(dir / "engine_assets" / "shaders"));
    }
    if (std::filesystem::is_directory(hyko::AssetPath("fonts"))) {
        CHECK(std::filesystem::is_directory(dir / "engine_assets" / "fonts"));
    }

    std::ifstream in(dir / "game.json");
    CHECK(static_cast<bool>(in));
    if (in) {
        nlohmann::json manifest;
        in >> manifest;
        CHECK(manifest["name"] == "PrunedApp");
        CHECK(manifest["startScene"] == "scenes/main.hyko");
        CHECK(manifest["window"]["title"] == "My Title");
        CHECK(manifest["window"]["width"] == 320);
        CHECK(manifest["window"]["height"] == 240);
        CHECK(!manifest.contains("assets"));
    }
}

void CheckPackedExport(const Project& project, const std::filesystem::path& outParent) {
    ExportOptions options;
    options.appName = "PackedApp";
    options.windowWidth = 1280;
    options.windowHeight = 720;
    options.startScene = project.Scenes() / "main.hyko";
    options.outputParent = outParent;
    options.pruneAssets = true;
    options.packAssets = true;

    const ExportResult res = ExportGameProject(project, options);
    CHECK(res.ok);
    if (!res.ok) {
        std::cerr << "Packed export error: " << res.error << '\n';
        return;
    }

    const std::filesystem::path& dir = res.outputDir;
    const std::filesystem::path pakPath = dir / "game.pak";
    CHECK(std::filesystem::is_regular_file(pakPath));
    CHECK(!std::filesystem::exists(dir / "assets"));
    CHECK(!std::filesystem::exists(dir / "scenes"));

    hyko::AssetPack pack;
    CHECK(pack.Open(pakPath));
    std::vector<std::uint8_t> bytes;
    CHECK(pack.Read("scenes/main.hyko", bytes) && !bytes.empty());
    CHECK(pack.Read("assets/hero.png", bytes) && !bytes.empty());
    CHECK(!pack.Read("assets/unused.png", bytes));
    pack.Close();

    std::ifstream in(dir / "game.json");
    CHECK(static_cast<bool>(in));
    if (in) {
        nlohmann::json manifest;
        in >> manifest;
        CHECK(manifest["assets"] == "game.pak");
    }
}

}  // namespace

int main() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "hyko_exporter_test";
    std::error_code error;
    std::filesystem::remove_all(root, error);
    std::filesystem::create_directories(root, error);

    const std::optional<Project> project = CreateFixtureProject(root / "project");
    CHECK(project.has_value());
    if (project) {
        const std::filesystem::path outParent = root / "exports";
        std::filesystem::create_directories(outParent, error);
        CheckValidationErrors(*project, outParent);
        CheckPrunedExport(*project, outParent);
        CheckPackedExport(*project, outParent);
    }

    std::filesystem::remove_all(root, error);
    if (g_Failures != 0) {
        std::cerr << g_Failures << " exporter checks failed\n";
        return 1;
    }
    std::cout << "exporter ok\n";
    return 0;
}

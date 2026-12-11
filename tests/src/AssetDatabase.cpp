#include "hyko/AssetDatabase.h"
#include "hyko/Mesh.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"

#include <glm/vec4.hpp>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++g_Failures;
    }
}

struct TempDir {
    std::filesystem::path path;

    explicit TempDir(const char* name) {
        path = std::filesystem::temp_directory_path() / name;
        std::error_code err;
        std::filesystem::remove_all(path, err);
        std::filesystem::create_directories(path, err);
    }

    ~TempDir() {
        std::error_code err;
        std::filesystem::remove_all(path, err);
    }
};

void WriteFile(const std::filesystem::path& path, const std::string& content) {
    std::error_code err;
    std::filesystem::create_directories(path.parent_path(), err);
    std::ofstream out(path, std::ios::binary);
    out << content;
}

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void TestGuidAndMetaCreation() {
    TempDir tmp("hyko_test_asset_db_meta");
    const std::filesystem::path tex = tmp.path / "assets" / "textures" / "hero.png";
    WriteFile(tex, "fake-png");

    hyko::AssetDatabase db;
    db.Scan(tmp.path, true);

    const std::string guid = db.GuidForPath(tex);
    Expect(hyko::IsValidGuid(guid), "Scan creates a valid UUIDv4 for asset");
    Expect(std::filesystem::is_regular_file(hyko::MetaPathForAsset(tex)), "Sidecar .meta file exists on disk");
    Expect(db.Resolve(guid) == tex, "Resolve(guid) returns exact asset path");
    Expect(db.Resolve("textures/hero.png") == tex, "Resolve(legacy relative path) falls back to asset path");

    // Simulate moving the asset and its .meta file.
    const std::filesystem::path moved = tmp.path / "assets" / "sprites" / "player.png";
    std::filesystem::create_directories(moved.parent_path());
    std::filesystem::rename(tex, moved);
    std::filesystem::rename(hyko::MetaPathForAsset(tex), hyko::MetaPathForAsset(moved));
    db.NotifyMoved(tex, moved);

    Expect(db.Resolve(guid) == moved, "GUID still resolves after moving/renaming asset");
    Expect(db.GuidForPath(moved) == guid, "GuidForPath returns same GUID after move");

    // Re-scanning from disk preserves the exact same GUID.
    hyko::AssetDatabase db2;
    db2.Scan(tmp.path, true);
    Expect(db2.Resolve(guid) == moved, "Fresh Scan preserves GUID across move");
}

void TestImportSettingsRoundTrip() {
    TempDir tmp("hyko_test_asset_db_import");
    const std::filesystem::path tex = tmp.path / "assets" / "albedo.png";
    WriteFile(tex, "fake-png");

    hyko::AssetMeta meta = hyko::EnsureAssetMeta(tex);
    meta.texture.filter = hyko::TextureFilterMode::Nearest;
    meta.texture.wrap = hyko::TextureWrapMode::Repeat;
    meta.texture.mipmaps = true;
    meta.texture.srgb = true;
    Expect(hyko::SaveAssetMeta(tex, meta), "SaveAssetMeta succeeds");

    const std::optional<hyko::AssetMeta> reloaded = hyko::LoadAssetMeta(tex);
    Expect(reloaded.has_value(), "LoadAssetMeta reads saved .meta");
    if (reloaded) {
        Expect(reloaded->guid == meta.guid, "GUID round-trips");
        Expect(reloaded->texture == meta.texture, "TextureImportSettings round-trips");
    }

    // Mesh import settings: scale and Z-up to Y-up transform.
    hyko::MeshData cube = hyko::MeshData::Primitive(hyko::MeshPrimitive::Cube);
    const glm::vec3 origPos = cube.vertices[0].position;
    hyko::MeshImportSettings meshSettings;
    meshSettings.scale = 2.0f;
    meshSettings.upAxis = hyko::MeshUpAxis::Z;
    cube.ApplyImportSettings(meshSettings);
    const glm::vec3 expected(origPos.x * 2.0f, origPos.z * 2.0f, -origPos.y * 2.0f);
    Expect(
        std::abs(cube.vertices[0].position.x - expected.x) < 1e-4f &&
            std::abs(cube.vertices[0].position.y - expected.y) < 1e-4f &&
            std::abs(cube.vertices[0].position.z - expected.z) < 1e-4f,
        "MeshData::ApplyImportSettings applies scale and Z-up rotation");
}

void TestSceneGuidMigrationAndIndex() {
    TempDir tmp("hyko_test_asset_db_scene");
    const std::filesystem::path spritePath = tmp.path / "assets" / "sprites" / "hero.png";
    WriteFile(spritePath, "fake-png");

    hyko::AssetDatabase db;
    db.Scan(tmp.path, true);
    const std::string guid = db.GuidForPath(spritePath);
    Expect(hyko::IsValidGuid(guid), "Sprite gets a GUID");

    // Save a scene with a legacy relative path; serializeId should migrate it to the GUID.
    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Hero");
    scene.AddComponent(id, hyko::ComponentType::Sprite);
    scene.Find(id)->sprite->spritePath = "sprites/hero.png";

    hyko::SceneAssetLookup lookup;
    lookup.serializeId = [&](std::string_view assetId) { return db.CanonicalId(assetId); };

    const std::filesystem::path sceneFile = tmp.path / "scenes" / "level1.hyko";
    const glm::vec4 clearColor(0.1f, 0.2f, 0.3f, 1.0f);
    Expect(hyko::SaveScene(scene, sceneFile, lookup, clearColor), "SaveScene succeeds");

    const std::string savedJson = ReadFile(sceneFile);
    Expect(savedJson.find(guid) != std::string::npos, "Saved scene contains migrated GUID");
    Expect(savedJson.find("sprites/hero.png") == std::string::npos, "Legacy path was migrated to GUID on save");

    // Index save/load round-trip (for exported runtime builds).
    const std::filesystem::path indexFile = tmp.path / "asset_database.json";
    Expect(db.SaveIndex(indexFile), "SaveIndex succeeds");
    hyko::AssetDatabase runtimeDb;
    Expect(runtimeDb.LoadIndex(tmp.path, indexFile), "LoadIndex succeeds");
    Expect(runtimeDb.Resolve(guid) == spritePath, "Runtime index resolves GUID");
}

}  // namespace

int main() {
    TestGuidAndMetaCreation();
    TestImportSettingsRoundTrip();
    TestSceneGuidMigrationAndIndex();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " test(s) failed\n";
        return 1;
    }
    return 0;
}

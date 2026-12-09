#include "hyko/MapImport.h"
#include "hyko/Scene.h"
#include "hyko/SceneSerializer.h"
#include "hyko/TilemapOps.h"

#include <glm/vec4.hpp>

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

hyko::TilemapComponent MakeMap(int columns, int rows) {
    hyko::TilemapComponent map;
    map.Resize(columns, rows);
    return map;
}

int Cell(const hyko::ImportedTileLayer& layer, int x, int y) {
    return layer.cells[static_cast<std::size_t>(y * layer.columns + x)];
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }
    out << text;
    return static_cast<bool>(out);
}

bool WarningContains(const hyko::ImportedMap& map, const std::string& fragment) {
    for (const std::string& warning : map.warnings) {
        if (warning.find(fragment) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void CheckAutoTile() {
    hyko::TilemapComponent map = MakeMap(3, 3);
    map.rules.push_back(hyko::MakeDefaultAutoTileRule());
    map.autoTile = true;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            map.SetTerrainAt(x, y, 0);
        }
    }
    hyko::ResolveAutoTileAll(map);
    CHECK(map.Get(1, 1) == 15);
    CHECK(map.Get(0, 0) == (hyko::kAutoTileNorth | hyko::kAutoTileEast));
    CHECK(map.Get(1, 0) == (hyko::kAutoTileNorth | hyko::kAutoTileEast | hyko::kAutoTileWest));
    CHECK(map.TerrainAt(1, 1) == 0);

    hyko::TilemapComponent isolated = MakeMap(1, 1);
    isolated.rules.push_back(hyko::MakeDefaultAutoTileRule());
    isolated.SetTerrainAt(0, 0, 0);
    hyko::ResolveAutoTileCell(isolated, 0, 0);
    CHECK(isolated.Get(0, 0) == 0);

    map.Set(0, 0, 5);
    CHECK(map.Get(0, 0) == 5);
    CHECK(map.TerrainAt(0, 0) == -1);
    hyko::ResolveAutoTileAll(map);
    CHECK(map.Get(0, 0) == 5);
    CHECK(map.Get(1, 0) == (hyko::kAutoTileNorth | hyko::kAutoTileEast));
}

void CheckResizeTerrain() {
    hyko::TilemapComponent map = MakeMap(2, 2);
    map.SetTerrainAt(0, 0, 3);
    map.Resize(4, 4);
    CHECK(map.TerrainAt(0, 0) == 3);
    CHECK(map.TerrainAt(1, 1) == -1);
    CHECK(map.TerrainAt(3, 3) == -1);
    CHECK(map.cells.size() == map.terrain.size());
}

void CheckFloodAndStamp() {
    hyko::TilemapComponent map = MakeMap(4, 4);
    map.Set(0, 0, 1);
    map.Set(1, 0, 1);
    map.Set(0, 1, 1);
    map.Set(2, 0, 2);
    hyko::FloodFill(map, 0, 0, 7);
    CHECK(map.Get(0, 0) == 7);
    CHECK(map.Get(1, 0) == 7);
    CHECK(map.Get(0, 1) == 7);
    CHECK(map.Get(2, 0) == 2);
    CHECK(map.Get(3, 3) == -1);
    CHECK(map.Get(1, 1) == -1);

    hyko::TilemapComponent stamp = MakeMap(4, 4);
    const int frames[] = {1, 2, 3, 4};
    hyko::Stamp(stamp, 0, 2, frames, 2, 2);
    CHECK(stamp.Get(0, 2) == 1);
    CHECK(stamp.Get(1, 2) == 2);
    CHECK(stamp.Get(0, 1) == 3);
    CHECK(stamp.Get(1, 1) == 4);
    CHECK(stamp.Get(0, 0) == -1);

    hyko::Stamp(stamp, 3, 0, frames, 2, 2);
    CHECK(stamp.Get(3, 0) == 1);
    CHECK(stamp.Get(2, 0) == -1);
    CHECK(stamp.Get(3, 1) == -1);
}

void CheckSceneRoundTrip() {
    hyko::Scene scene;
    const hyko::EntityId id = scene.CreateEntity("Ground");
    CHECK(scene.AddComponent(id, hyko::ComponentType::Tilemap));
    hyko::TilemapComponent& map = *scene.Find(id)->tilemap;
    map.Resize(2, 2);
    map.autoTile = true;
    map.rules.push_back(hyko::MakeDefaultAutoTileRule());
    map.rules[0].frames[3] = 9;
    map.SetTerrainAt(0, 0, 0);
    map.Set(1, 0, 4);
    map.generateColliders = true;
    map.colliderFriction = 0.55f;
    map.categoryBits = 4;
    hyko::ResolveAutoTileAll(map);

    hyko::Scene other = scene;
    CHECK(scene == other);
    other.Find(id)->tilemap->categoryBits = 8;
    CHECK(!(scene == other));
    other = scene;
    other.Find(id)->tilemap->SetTerrainAt(1, 1, 0);
    CHECK(!(scene == other));

    const std::filesystem::path path = std::filesystem::temp_directory_path() / "hyko_tilemap_roundtrip.hyko";
    glm::vec4 clear(0.1f, 0.2f, 0.3f, 1.0f);
    CHECK(hyko::SaveScene(scene, path, {}, clear));
    hyko::Scene loaded;
    glm::vec4 loadedClear(0.0f);
    CHECK(hyko::LoadScene(loaded, path, {}, loadedClear));
    CHECK(loaded == scene);
    CHECK(loaded.Find(id)->tilemap->autoTile);
    CHECK(loaded.Find(id)->tilemap->rules[0].frames[3] == 9);
    CHECK(loaded.Find(id)->tilemap->TerrainAt(0, 0) == 0);
    CHECK(loaded.Find(id)->tilemap->TerrainAt(1, 0) == -1);
    CHECK(loaded.Find(id)->tilemap->Get(1, 0) == 4);
    std::filesystem::remove(path);
}

void CheckImportedLayer(const hyko::ImportedMap& map) {
    CHECK(map.ok);
    CHECK(map.layers.size() == 1);
    CHECK(map.layers[0].columns == 2);
    CHECK(map.layers[0].rows == 2);
    CHECK(map.layers[0].tileSize == 1.0f);
    CHECK(Cell(map.layers[0], 0, 0) == 1);
    CHECK(Cell(map.layers[0], 1, 0) == 2);
    CHECK(Cell(map.layers[0], 0, 1) == 0);
    CHECK(Cell(map.layers[0], 1, 1) == -1);
    CHECK(map.objects.size() == 1);
    CHECK(map.objects[0].name == "Spawn");
    CHECK(map.objects[0].position.x == 0.5f);
    CHECK(map.objects[0].position.y == 1.5f);
    CHECK(map.tilesets.size() == 1);
    CHECK(map.tilesets[0].image.filename() == "grass.png");
}

void CheckImports() {
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / "hyko_map_import";
    std::filesystem::create_directories(directory);

    const std::string tileset = R"({
        "firstgid": 1,
        "name": "grass",
        "tilewidth": 16,
        "tileheight": 16,
        "columns": 2,
        "image": "grass.png",
        "imagewidth": 32,
        "imageheight": 16
    })";
    const std::string tmj = std::string(R"({
        "orientation": "orthogonal",
        "width": 2,
        "height": 2,
        "tilewidth": 16,
        "tileheight": 16,
        "tilesets": [)") + tileset + R"(],
        "layers": [
            {
                "type": "tilelayer",
                "name": "Ground",
                "width": 2,
                "height": 2,
                "data": [1, 0, 2, 3]
            },
            {
                "type": "objectgroup",
                "name": "Objects",
                "objects": [{"name": "Spawn", "x": 8, "y": 8, "width": 0, "height": 0}]
            }
        ]
    })";
    const std::filesystem::path tmjPath = directory / "grass.tmj";
    CHECK(WriteText(tmjPath, tmj));
    CheckImportedLayer(hyko::ImportMap(tmjPath));

    const std::string zlibTmj = std::string(R"({
        "orientation": "orthogonal",
        "width": 2,
        "height": 2,
        "tilewidth": 16,
        "tileheight": 16,
        "tilesets": [)") + tileset + R"(],
        "layers": [{
            "type": "tilelayer",
            "name": "Ground",
            "width": 2,
            "height": 2,
            "encoding": "base64",
            "compression": "zlib",
            "data": "eJxjZIAAJiBmBmIAADwABw=="
        }]
    })";
    const std::filesystem::path zlibPath = directory / "zlib.tmj";
    CHECK(WriteText(zlibPath, zlibTmj));
    const hyko::ImportedMap zlib = hyko::ImportMap(zlibPath);
    CHECK(zlib.ok);
    CHECK(zlib.layers.size() == 1);
    CHECK(Cell(zlib.layers[0], 0, 0) == 1);
    CHECK(Cell(zlib.layers[0], 1, 0) == 2);
    CHECK(Cell(zlib.layers[0], 0, 1) == 0);
    CHECK(Cell(zlib.layers[0], 1, 1) == -1);

    const std::string rawTmj = std::string(R"({
        "orientation": "orthogonal",
        "width": 2,
        "height": 2,
        "tilewidth": 16,
        "tileheight": 16,
        "tilesets": [)") + tileset + R"(],
        "layers": [{
            "type": "tilelayer",
            "name": "Ground",
            "width": 2,
            "height": 2,
            "encoding": "base64",
            "data": "AQAAAAAAAAACAAAAAwAAAA=="
        }]
    })";
    const std::filesystem::path rawPath = directory / "raw.tmj";
    CHECK(WriteText(rawPath, rawTmj));
    const hyko::ImportedMap raw = hyko::ImportMap(rawPath);
    CHECK(raw.ok);
    CHECK(Cell(raw.layers[0], 0, 0) == 1);
    CHECK(Cell(raw.layers[0], 1, 1) == -1);

    const char* tmx = R"(<?xml version="1.0" encoding="UTF-8"?>
<map version="1.10" orientation="orthogonal" width="2" height="2" tilewidth="16" tileheight="16">
 <tileset firstgid="1" name="grass" tilewidth="16" tileheight="16" columns="2">
  <image source="grass.png" width="32" height="16"/>
 </tileset>
 <layer name="Ground" width="2" height="2">
  <data encoding="csv">1,0,2,3</data>
 </layer>
 <objectgroup name="Objects">
  <object name="Spawn" x="8" y="8"/>
 </objectgroup>
</map>
)";
    const std::filesystem::path tmxPath = directory / "grass.tmx";
    CHECK(WriteText(tmxPath, tmx));
    CheckImportedLayer(hyko::ImportMap(tmxPath));

    const char* flipped = R"(<?xml version="1.0" encoding="UTF-8"?>
<map orientation="orthogonal" width="2" height="2" tilewidth="16" tileheight="16">
 <tileset firstgid="1" name="grass" tilewidth="16" tileheight="16" columns="2">
  <image source="grass.png" width="32" height="16"/>
 </tileset>
 <layer name="Ground" width="2" height="2">
  <data encoding="csv">2147483649,0,0,0</data>
 </layer>
</map>
)";
    const std::filesystem::path flipPath = directory / "flip.tmx";
    CHECK(WriteText(flipPath, flipped));
    const hyko::ImportedMap flip = hyko::ImportMap(flipPath);
    CHECK(flip.ok);
    CHECK(Cell(flip.layers[0], 0, 1) == 0);
    CHECK(Cell(flip.layers[0], 1, 1) == -1);
    CHECK(WarningContains(flip, "flip"));

    const char* isometric = R"({"orientation":"isometric","width":2,"height":2,"tilewidth":16,"tileheight":16,"layers":[]})";
    const std::filesystem::path isoPath = directory / "iso.tmj";
    CHECK(WriteText(isoPath, isometric));
    const hyko::ImportedMap iso = hyko::ImportMap(isoPath);
    CHECK(!iso.ok);

    const char* ldtk = R"({
        "defs": {
            "tilesets": [{
                "identifier": "Tiles",
                "uid": 1,
                "relPath": "tiles.png",
                "tileGridSize": 16,
                "pxWid": 32,
                "pxHei": 16
            }]
        },
        "levels": [{
            "identifier": "Level_0",
            "worldX": 0,
            "worldY": 0,
            "pxWid": 32,
            "pxHei": 32,
            "layerInstances": [
                {
                    "__identifier": "Ground",
                    "__type": "Tiles",
                    "__cWid": 2,
                    "__cHei": 2,
                    "__gridSize": 16,
                    "__tilesetDefUid": 1,
                    "gridTiles": [{"px": [0, 0], "src": [0, 0], "t": 1}]
                },
                {
                    "__identifier": "Entities",
                    "__type": "Entities",
                    "entityInstances": [{
                        "__identifier": "Player",
                        "px": [16, 0],
                        "width": 16,
                        "height": 16,
                        "__tile": {"tilesetUid": 1, "x": 0, "y": 0}
                    }]
                }
            ]
        }]
    })";
    const std::filesystem::path ldtkPath = directory / "level.ldtk";
    CHECK(WriteText(ldtkPath, ldtk));
    const hyko::ImportedMap level = hyko::ImportMap(ldtkPath);
    CHECK(level.ok);
    CHECK(level.levels.size() == 1);
    CHECK(level.levels[0].position.x == 0.0f);
    CHECK(level.levels[0].position.y == 0.0f);
    CHECK(level.layers.size() == 1);
    CHECK(level.layers[0].columns == 2);
    CHECK(level.layers[0].rows == 2);
    CHECK(Cell(level.layers[0], 0, 1) == 1);
    CHECK(Cell(level.layers[0], 0, 0) == -1);
    CHECK(level.objects.size() == 1);
    CHECK(level.objects[0].name == "Player");
    CHECK(level.objects[0].position.x == 1.5f);
    CHECK(level.objects[0].position.y == 1.5f);
    CHECK(level.objects[0].frame == 0);
    CHECK(level.objects[0].tileset == 0);

    std::filesystem::remove_all(directory);
}

}  // namespace

int main() {
    CheckAutoTile();
    CheckResizeTerrain();
    CheckFloodAndStamp();
    CheckSceneRoundTrip();
    CheckImports();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " checks failed\n";
        return 1;
    }
    std::cout << "tilemap ok\n";
    return 0;
}

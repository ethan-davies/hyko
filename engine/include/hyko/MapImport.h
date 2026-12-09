#pragma once

#include <glm/vec2.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace hyko {

// World units used when a map does not name its own pixels-per-unit. 16px tiles become size 1.
constexpr float kMapPixelsPerUnit = 16.0f;

struct ImportedTileset {
    std::string name;
    std::filesystem::path image;
    int tileWidth = 16;
    int tileHeight = 16;
    int columns = 1;
    int rows = 1;
    int margin = 0;
    int spacing = 0;
};

struct ImportedLevel {
    std::string name;
    glm::vec2 position{0.0f};
};

struct ImportedTileLayer {
    std::string name;
    int level = 0;
    int tileset = 0;
    int order = 0;
    int columns = 0;
    int rows = 0;
    float tileSize = 1.0f;
    // Row-major, y up. -1 is empty. Already flipped from the file's top-left origin.
    std::vector<int> cells;
};

struct ImportedObject {
    std::string name;
    int level = 0;
    glm::vec2 position{0.0f};
    int tileset = -1;
    int frame = -1;
};

struct ImportedMap {
    bool ok = false;
    std::string name;
    std::vector<ImportedLevel> levels;
    std::vector<ImportedTileset> tilesets;
    std::vector<ImportedTileLayer> layers;
    std::vector<ImportedObject> objects;
    std::vector<std::string> warnings;
};

// Reads a Tiled .tmj/.tmx or LDtk .ldtk file. `ok` is false when the file is missing or not a map.
ImportedMap ImportMap(const std::filesystem::path& path);

// Copies tiles out of a spaced or padded atlas into a tight grid PNG.
bool PackTilesetImage(
    const std::filesystem::path& source,
    int tileWidth,
    int tileHeight,
    int columns,
    int rows,
    int margin,
    int spacing,
    const std::filesystem::path& destination,
    std::string& error);

}  // namespace hyko

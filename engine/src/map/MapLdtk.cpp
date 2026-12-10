#include "hyko/MapImport.h"

#include "map/MapImportDetail.h"

#include "stb_image.h"
#include "stb_image_write.h"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>

namespace hyko {
int LdtkFrame(const json& tile, const ImportedTileset& tileset) {
    if (tile.contains("t") && tile.at("t").is_number_integer()) {
        return tile.at("t").get<int>();
    }
    if (!tile.contains("src") || !tile.at("src").is_array() || tile.at("src").size() < 2) {
        return 0;
    }
    const int x = tile.at("src").at(0).is_number() ? tile.at("src").at(0).get<int>() : 0;
    const int y = tile.at("src").at(1).is_number() ? tile.at("src").at(1).get<int>() : 0;
    const int strideX = std::max(1, tileset.tileWidth + tileset.spacing);
    const int strideY = std::max(1, tileset.tileHeight + tileset.spacing);
    const int column = std::max(0, x - tileset.margin) / strideX;
    const int row = std::max(0, y - tileset.margin) / strideY;
    return row * std::max(tileset.columns, 1) + column;
}

int FindLdtkTileset(const std::vector<int>& uids, int uid) {
    for (int index = 0; index < static_cast<int>(uids.size()); ++index) {
        if (uids[static_cast<std::size_t>(index)] == uid) {
            return index;
        }
    }
    return -1;
}

void PaintLdtkTiles(
    const json& tiles,
    int columns,
    int rows,
    int grid,
    const ImportedTileset& tileset,
    std::vector<int>& cells,
    bool& warnedFlip,
    std::vector<std::string>& warnings) {
    if (!tiles.is_array() || grid <= 0) {
        return;
    }
    for (const json& tile : tiles) {
        if (!tile.is_object() || !tile.contains("px") || !tile.at("px").is_array() || tile.at("px").size() < 2) {
            continue;
        }
        const int pixelX = tile.at("px").at(0).is_number() ? tile.at("px").at(0).get<int>() : 0;
        const int pixelY = tile.at("px").at(1).is_number() ? tile.at("px").at(1).get<int>() : 0;
        const int column = pixelX / grid;
        const int row = pixelY / grid;
        if (column < 0 || row < 0 || column >= columns || row >= rows) {
            continue;
        }
        if (tile.contains("f") && tile.at("f").is_number_integer() && tile.at("f").get<int>() != 0) {
            NoteFlip(true, warnedFlip, warnings);
        }
        const int hykoY = rows - 1 - row;
        cells[static_cast<std::size_t>(hykoY * columns + column)] = LdtkFrame(tile, tileset);
    }
}

ImportedMap ImportLdtk(const json& document, const std::filesystem::path& path) {
    ImportedMap map;
    map.name = path.stem().string();
    if (!document.is_object() || !document.contains("levels")) {
        map.warnings.push_back("LDtk file has no levels");
        return map;
    }
    std::vector<int> tilesetUids;
    if (document.contains("defs") && document.at("defs").is_object() && document.at("defs").contains("tilesets") &&
        document.at("defs").at("tilesets").is_array()) {
        for (const json& node : document.at("defs").at("tilesets")) {
            if (!node.is_object()) {
                continue;
            }
            ImportedTileset tileset;
            tileset.name = node.value("identifier", std::string{});
            const std::string relative = node.value("relPath", std::string{});
            tileset.image = JoinPath(path.parent_path(), relative);
            tileset.tileWidth = node.value("tileGridSize", 16);
            tileset.tileHeight = tileset.tileWidth;
            tileset.spacing = node.value("spacing", 0);
            tileset.margin = node.value("padding", 0);
            const int imageWidth = node.value("pxWid", 0);
            const int imageHeight = node.value("pxHei", 0);
            tileset.columns = 0;
            tileset.rows = 0;
            FinishTileset(tileset, imageWidth, imageHeight);
            tilesetUids.push_back(node.value("uid", -1));
            map.tilesets.push_back(std::move(tileset));
        }
    }

    struct BuiltLevel {
        ImportedLevel level;
        float bottom = 0.0f;
    };
    std::vector<BuiltLevel> built;
    bool warnedFlip = false;
    bool warnedCrop = false;
    int order = 0;
    const json& levels = document.at("levels");
    if (!levels.is_array()) {
        map.warnings.push_back("LDtk file has no levels");
        return map;
    }
    for (const json& levelNode : levels) {
        if (!levelNode.is_object()) {
            continue;
        }
        BuiltLevel builtLevel;
        builtLevel.level.name = levelNode.value("identifier", std::string{"Level"});
        const float worldX = levelNode.value("worldX", 0.0f);
        const float worldY = levelNode.value("worldY", 0.0f);
        const float pixelHeight = levelNode.value("pxHei", 0.0f);
        builtLevel.level.position.x = worldX / kMapPixelsPerUnit;
        builtLevel.bottom = worldY + pixelHeight;
        const int levelIndex = static_cast<int>(built.size());
        if (!levelNode.contains("layerInstances") || !levelNode.at("layerInstances").is_array()) {
            map.warnings.push_back(builtLevel.level.name + " has no layer instances");
            built.push_back(std::move(builtLevel));
            continue;
        }
        for (const json& layer : levelNode.at("layerInstances")) {
            if (!layer.is_object()) {
                continue;
            }
            const std::string type = layer.value("__type", std::string{});
            const std::string name = layer.value("__identifier", std::string{"Layer"});
            if (type == "Entities") {
                if (!layer.contains("entityInstances") || !layer.at("entityInstances").is_array()) {
                    continue;
                }
                for (const json& entity : layer.at("entityInstances")) {
                    if (!entity.is_object()) {
                        continue;
                    }
                    ImportedObject object;
                    object.name = entity.value("__identifier", std::string{"Entity"});
                    object.level = levelIndex;
                    const float width = entity.value("width", 0.0f);
                    const float height = entity.value("height", 0.0f);
                    float pixelX = 0.0f;
                    float pixelY = 0.0f;
                    if (entity.contains("px") && entity.at("px").is_array() && entity.at("px").size() >= 2) {
                        pixelX = entity.at("px").at(0).is_number() ? entity.at("px").at(0).get<float>() : 0.0f;
                        pixelY = entity.at("px").at(1).is_number() ? entity.at("px").at(1).get<float>() : 0.0f;
                    }
                    const float centerX = pixelX + width * 0.5f;
                    const float centerY = pixelY + height * 0.5f;
                    object.position = glm::vec2(centerX / kMapPixelsPerUnit, (pixelHeight - centerY) / kMapPixelsPerUnit);
                    if (entity.contains("__tile") && entity.at("__tile").is_object()) {
                        const json& tile = entity.at("__tile");
                        const int uid = tile.value("tilesetUid", -1);
                        object.tileset = FindLdtkTileset(tilesetUids, uid);
                        if (object.tileset >= 0) {
                            const ImportedTileset& tileset = map.tilesets[static_cast<std::size_t>(object.tileset)];
                            const int x = tile.value("x", 0);
                            const int y = tile.value("y", 0);
                            const int strideX = std::max(1, tileset.tileWidth + tileset.spacing);
                            const int strideY = std::max(1, tileset.tileHeight + tileset.spacing);
                            const int column = std::max(0, x - tileset.margin) / strideX;
                            const int row = std::max(0, y - tileset.margin) / strideY;
                            object.frame = row * std::max(tileset.columns, 1) + column;
                        }
                    }
                    map.objects.push_back(std::move(object));
                }
                continue;
            }
            const json* tiles = nullptr;
            if (layer.contains("gridTiles") && layer.at("gridTiles").is_array() && !layer.at("gridTiles").empty()) {
                tiles = &layer.at("gridTiles");
            } else if (layer.contains("autoLayerTiles") && layer.at("autoLayerTiles").is_array() && !layer.at("autoLayerTiles").empty()) {
                tiles = &layer.at("autoLayerTiles");
            }
            if (tiles == nullptr) {
                if (type == "IntGrid") {
                    map.warnings.push_back(name + " has no rendered tiles");
                }
                continue;
            }
            int grid = layer.value("__gridSize", 16);
            int tilesetIndex = FindLdtkTileset(tilesetUids, layer.value("__tilesetDefUid", -1));
            if (tilesetIndex < 0 && !map.tilesets.empty()) {
                tilesetIndex = 0;
            }
            if (tilesetIndex < 0) {
                map.warnings.push_back(name + " has no tileset");
                continue;
            }
            const ImportedTileset& tileset = map.tilesets[static_cast<std::size_t>(tilesetIndex)];
            if (grid <= 0) {
                grid = tileset.tileWidth;
            }
            int columns = layer.value("__cWid", 0);
            int rows = layer.value("__cHei", 0);
            if (columns <= 0) {
                columns = std::max(1, levelNode.value("pxWid", grid) / grid);
            }
            if (rows <= 0) {
                rows = std::max(1, levelNode.value("pxHei", grid) / grid);
            }
            if (LayerTooBig(columns, rows, name, map.warnings)) {
                continue;
            }
            NoteCrop(columns, rows, warnedCrop, map.warnings);
            columns = std::min(columns, kMaxImportedTiles);
            rows = std::min(rows, kMaxImportedTiles);
            ImportedTileLayer imported;
            imported.name = name.empty() ? "Tilemap" : name;
            imported.level = levelIndex;
            imported.tileset = tilesetIndex;
            imported.order = order++;
            imported.columns = columns;
            imported.rows = rows;
            imported.tileSize = TileWorldSize(grid);
            imported.cells.assign(static_cast<std::size_t>(columns * rows), -1);
            PaintLdtkTiles(*tiles, columns, rows, grid, tileset, imported.cells, warnedFlip, map.warnings);
            map.layers.push_back(std::move(imported));
        }
        built.push_back(std::move(builtLevel));
    }

    float maxBottom = 0.0f;
    for (const BuiltLevel& level : built) {
        maxBottom = std::max(maxBottom, level.bottom);
    }
    for (BuiltLevel& level : built) {
        level.level.position.y = (maxBottom - level.bottom) / kMapPixelsPerUnit;
        map.levels.push_back(std::move(level.level));
    }
    if (map.levels.empty()) {
        map.warnings.push_back("LDtk file has no levels");
        return map;
    }
    map.ok = true;
    return map;
}
}  // namespace hyko

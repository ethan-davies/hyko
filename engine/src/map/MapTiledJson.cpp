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
void ReadTilesetFields(ImportedTileset& tileset, int tileWidth, int tileHeight, int columns, int margin, int spacing) {
    if (tileWidth > 0) {
        tileset.tileWidth = tileWidth;
    }
    if (tileHeight > 0) {
        tileset.tileHeight = tileHeight;
    }
    if (columns > 0) {
        tileset.columns = columns;
    }
    tileset.margin = std::max(margin, 0);
    tileset.spacing = std::max(spacing, 0);
}

bool LoadExternalTileset(const std::filesystem::path& path, TilesetSource& source, std::string& error);

void AdoptTilesetJson(const json& node, const std::filesystem::path& base, TilesetSource& source, std::vector<std::string>& warnings) {
    if (node.contains("name") && node.at("name").is_string()) {
        source.tileset.name = node.at("name").get<std::string>();
    }
    int imageWidth = 0;
    int imageHeight = 0;
    if (node.contains("imagewidth") && node.at("imagewidth").is_number_integer()) {
        imageWidth = node.at("imagewidth").get<int>();
    }
    if (node.contains("imageheight") && node.at("imageheight").is_number_integer()) {
        imageHeight = node.at("imageheight").get<int>();
    }
    ReadTilesetFields(
        source.tileset,
        node.value("tilewidth", source.tileset.tileWidth),
        node.value("tileheight", source.tileset.tileHeight),
        node.value("columns", source.tileset.columns),
        node.value("margin", 0),
        node.value("spacing", 0));
    if (node.contains("image") && node.at("image").is_string()) {
        source.tileset.image = JoinPath(base, node.at("image").get<std::string>());
    } else if (node.contains("tiles")) {
        warnings.push_back("Collection tilesets are not supported");
    }
    FinishTileset(source.tileset, imageWidth, imageHeight);
}

bool LoadExternalTileset(const std::filesystem::path& path, TilesetSource& source, std::string& error) {
    const std::string text = ReadFile(path, error);
    if (!error.empty()) {
        return false;
    }
    const std::string extension = ExtensionOf(path);
    if (extension == ".tsx" || extension == ".xml") {
        XmlParser parser(text);
        XmlNode root;
        if (!parser.Parse(root, error) || root.name != "tileset") {
            if (error.empty()) {
                error = "Tileset XML is invalid";
            }
            return false;
        }
        if (const std::string name(XmlAttr(root, "name")); !name.empty()) {
            source.tileset.name = name;
        }
        ReadTilesetFields(
            source.tileset,
            XmlInt(root, "tilewidth", source.tileset.tileWidth),
            XmlInt(root, "tileheight", source.tileset.tileHeight),
            XmlInt(root, "columns", 0),
            XmlInt(root, "margin", 0),
            XmlInt(root, "spacing", 0));
        int imageWidth = 0;
        int imageHeight = 0;
        if (const XmlNode* image = XmlChild(root, "image")) {
            source.tileset.image = JoinPath(path.parent_path(), std::string(XmlAttr(*image, "source")));
            imageWidth = XmlInt(*image, "width", 0);
            imageHeight = XmlInt(*image, "height", 0);
        }
        FinishTileset(source.tileset, imageWidth, imageHeight);
        return true;
    }

    json document;
    try {
        document = json::parse(text);
    } catch (const json::exception&) {
        error = "Tileset JSON is invalid";
        return false;
    }
    if (!document.is_object()) {
        error = "Tileset JSON is invalid";
        return false;
    }
    std::vector<std::string> warnings;
    AdoptTilesetJson(document, path.parent_path(), source, warnings);
    return true;
}

void AddTilesetJson(
    const json& node,
    const std::filesystem::path& base,
    std::vector<TilesetSource>& tilesets,
    std::vector<std::string>& warnings) {
    TilesetSource source;
    source.firstGid = node.value("firstgid", 1);
    if (node.contains("source") && node.at("source").is_string()) {
        const std::filesystem::path file = JoinPath(base, node.at("source").get<std::string>());
        std::string error;
        if (!LoadExternalTileset(file, source, error)) {
            warnings.push_back(error.empty() ? "Could not read tileset " + file.generic_string() : error);
            return;
        }
        tilesets.push_back(std::move(source));
        return;
    }
    AdoptTilesetJson(node, base, source, warnings);
    tilesets.push_back(std::move(source));
}

bool LayerTooBig(int width, int height, const std::string& name, std::vector<std::string>& warnings) {
    if (width > kMaxSourceTiles || height > kMaxSourceTiles) {
        warnings.push_back(name + " is too large to import");
        return true;
    }
    return false;
}

void AddJsonObjects(
    const json& objects,
    int level,
    int columns,
    int rows,
    int tileWidth,
    int tileHeight,
    const std::vector<TilesetSource>& tilesets,
    ImportedMap& map,
    bool& warnedFlip,
    bool& warnedOutside) {
    if (!objects.is_array()) {
        return;
    }
    for (const json& node : objects) {
        if (!node.is_object()) {
            continue;
        }
        RawObject object;
        object.name = node.value("name", std::string{});
        if (object.name.empty()) {
            object.name = node.value("type", std::string{"Object"});
        }
        object.x = node.value("x", 0.0);
        object.y = node.value("y", 0.0);
        object.width = node.value("width", 0.0);
        object.height = node.value("height", 0.0);
        if (node.contains("gid")) {
            object.hasGid = ReadJsonGid(node.at("gid"), object.gid);
        }
        if (node.contains("polyline") || node.contains("polygon") || node.contains("ellipse")) {
            map.warnings.push_back("Shape objects were imported as points");
        }
        EmitObject(object, level, columns, rows, tileWidth, tileHeight, tilesets, map, warnedFlip, warnedOutside);
    }
}

void WalkJsonLayers(
    const json& layers,
    int mapWidth,
    int mapHeight,
    int tileWidth,
    int tileHeight,
    const std::vector<TilesetSource>& tilesets,
    ImportedMap& map,
    int& order,
    bool& warnedFlip,
    bool& warnedCrop,
    bool& warnedOutside) {
    if (!layers.is_array()) {
        return;
    }
    for (const json& layer : layers) {
        if (!layer.is_object()) {
            continue;
        }
        const std::string type = layer.value("type", std::string{});
        const std::string name = layer.value("name", std::string{"Layer"});
        if (type == "group") {
            if (layer.contains("layers")) {
                WalkJsonLayers(
                    layer.at("layers"), mapWidth, mapHeight, tileWidth, tileHeight, tilesets, map, order, warnedFlip, warnedCrop, warnedOutside);
            }
            continue;
        }
        if (type == "objectgroup") {
            const int columns = std::min(mapWidth, kMaxImportedTiles);
            const int rows = std::min(mapHeight, kMaxImportedTiles);
            if (layer.contains("objects")) {
                AddJsonObjects(layer.at("objects"), 0, columns, rows, tileWidth, tileHeight, tilesets, map, warnedFlip, warnedOutside);
            }
            continue;
        }
        if (type != "tilelayer") {
            continue;
        }
        const int width = layer.value("width", mapWidth);
        const int height = layer.value("height", mapHeight);
        if (LayerTooBig(width, height, name, map.warnings)) {
            continue;
        }
        std::vector<std::uint32_t> gids;
        std::string error;
        if (layer.contains("data") && layer.at("data").is_array()) {
            gids.reserve(layer.at("data").size());
            for (const json& cell : layer.at("data")) {
                std::uint32_t gid = 0;
                if (!ReadJsonGid(cell, gid)) {
                    gid = 0;
                }
                gids.push_back(gid);
            }
            gids.resize(static_cast<std::size_t>(std::max(width, 0) * std::max(height, 0)), 0);
        } else if (layer.contains("data") && layer.at("data").is_string()) {
            const std::string encoding = layer.value("encoding", std::string{"base64"});
            const std::string compression = layer.value("compression", std::string{});
            if (!GidsFromEncoded(layer.at("data").get<std::string>(), encoding, compression, width * height, gids, error)) {
                map.warnings.push_back(name + ": " + error);
                continue;
            }
        } else if (layer.value("infinite", false)) {
            map.warnings.push_back("Infinite maps are not supported");
            continue;
        }
        EmitTileLayer(name, 0, order++, width, height, tileWidth, gids, tilesets, map, warnedFlip, warnedCrop);
    }
}

ImportedMap ImportTiledJson(const json& document, const std::filesystem::path& path) {
    ImportedMap map;
    map.name = path.stem().string();
    if (!document.is_object()) {
        map.warnings.push_back("Map JSON is invalid");
        return map;
    }
    const std::string orientation = document.value("orientation", std::string{"orthogonal"});
    if (orientation != "orthogonal") {
        map.warnings.push_back("Only orthogonal maps can be imported");
        return map;
    }
    if (document.value("infinite", false)) {
        map.warnings.push_back("Infinite maps are not supported");
        return map;
    }
    const int width = document.value("width", 0);
    const int height = document.value("height", 0);
    const int tileWidth = document.value("tilewidth", 16);
    const int tileHeight = document.value("tileheight", tileWidth);
    if (width <= 0 || height <= 0) {
        map.warnings.push_back("Map has no size");
        return map;
    }
    std::vector<TilesetSource> tilesets;
    if (document.contains("tilesets") && document.at("tilesets").is_array()) {
        for (const json& tileset : document.at("tilesets")) {
            if (tileset.is_object()) {
                AddTilesetJson(tileset, path.parent_path(), tilesets, map.warnings);
            }
        }
    }
    for (const TilesetSource& tileset : tilesets) {
        map.tilesets.push_back(tileset.tileset);
    }
    bool warnedFlip = false;
    bool warnedCrop = false;
    bool warnedOutside = false;
    int order = 0;
    if (document.contains("layers")) {
        WalkJsonLayers(
            document.at("layers"), width, height, tileWidth, tileHeight, tilesets, map, order, warnedFlip, warnedCrop, warnedOutside);
    }
    ImportedLevel level;
    level.name = map.name.empty() ? "Map" : map.name;
    map.levels.push_back(std::move(level));
    map.ok = true;
    return map;
}
}  // namespace hyko

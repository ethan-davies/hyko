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

std::vector<std::uint32_t> GidsFromXmlData(const XmlNode& data, int expected, std::string& error) {
    std::vector<std::uint32_t> gids;
    bool tiles = false;
    for (const XmlNode& child : data.children) {
        if (child.name == "tile") {
            tiles = true;
            gids.push_back(XmlGid(child, "gid"));
        }
    }
    if (tiles) {
        gids.resize(static_cast<std::size_t>(std::max(expected, 0)), 0);
        return gids;
    }
    const std::string encoding(XmlAttr(data, "encoding"));
    const std::string compression(XmlAttr(data, "compression"));
    if (!GidsFromEncoded(data.text, encoding, compression, expected, gids, error)) {
        return {};
    }
    return gids;
}

void AddXmlTileset(const XmlNode& node, const std::filesystem::path& base, std::vector<TilesetSource>& tilesets, std::vector<std::string>& warnings) {
    TilesetSource source;
    source.firstGid = XmlInt(node, "firstgid", 1);
    if (const std::string external(XmlAttr(node, "source")); !external.empty()) {
        const std::filesystem::path file = JoinPath(base, external);
        std::string error;
        if (!LoadExternalTileset(file, source, error)) {
            warnings.push_back(error.empty() ? "Could not read tileset " + file.generic_string() : error);
            return;
        }
        tilesets.push_back(std::move(source));
        return;
    }
    if (const std::string name(XmlAttr(node, "name")); !name.empty()) {
        source.tileset.name = name;
    }
    ReadTilesetFields(
        source.tileset,
        XmlInt(node, "tilewidth", 16),
        XmlInt(node, "tileheight", 16),
        XmlInt(node, "columns", 0),
        XmlInt(node, "margin", 0),
        XmlInt(node, "spacing", 0));
    int imageWidth = 0;
    int imageHeight = 0;
    if (const XmlNode* image = XmlChild(node, "image")) {
        source.tileset.image = JoinPath(base, std::string(XmlAttr(*image, "source")));
        imageWidth = XmlInt(*image, "width", 0);
        imageHeight = XmlInt(*image, "height", 0);
    }
    FinishTileset(source.tileset, imageWidth, imageHeight);
    tilesets.push_back(std::move(source));
}

void WalkXmlLayers(
    const XmlNode& parent,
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
    for (const XmlNode& node : parent.children) {
        if (node.name == "group") {
            WalkXmlLayers(node, mapWidth, mapHeight, tileWidth, tileHeight, tilesets, map, order, warnedFlip, warnedCrop, warnedOutside);
            continue;
        }
        if (node.name == "objectgroup") {
            const int columns = std::min(mapWidth, kMaxImportedTiles);
            const int rows = std::min(mapHeight, kMaxImportedTiles);
            for (const XmlNode& objectNode : node.children) {
                if (objectNode.name != "object") {
                    continue;
                }
                RawObject object;
                object.name = std::string(XmlAttr(objectNode, "name"));
                if (object.name.empty()) {
                    object.name = std::string(XmlAttr(objectNode, "type"));
                }
                if (object.name.empty()) {
                    object.name = "Object";
                }
                object.x = XmlDouble(objectNode, "x", 0.0);
                object.y = XmlDouble(objectNode, "y", 0.0);
                object.width = XmlDouble(objectNode, "width", 0.0);
                object.height = XmlDouble(objectNode, "height", 0.0);
                if (!std::string(XmlAttr(objectNode, "gid")).empty()) {
                    object.hasGid = true;
                    object.gid = XmlGid(objectNode, "gid");
                }
                if (XmlChild(objectNode, "polygon") != nullptr || XmlChild(objectNode, "polyline") != nullptr ||
                    XmlChild(objectNode, "ellipse") != nullptr) {
                    map.warnings.push_back("Shape objects were imported as points");
                }
                EmitObject(object, 0, columns, rows, tileWidth, tileHeight, tilesets, map, warnedFlip, warnedOutside);
            }
            continue;
        }
        if (node.name != "layer") {
            continue;
        }
        const std::string name(XmlAttr(node, "name"));
        const int width = XmlInt(node, "width", mapWidth);
        const int height = XmlInt(node, "height", mapHeight);
        const std::string layerName = name.empty() ? "Layer" : name;
        if (LayerTooBig(width, height, layerName, map.warnings)) {
            continue;
        }
        const XmlNode* data = XmlChild(node, "data");
        if (data == nullptr) {
            map.warnings.push_back(layerName + " has no tile data");
            continue;
        }
        std::string error;
        std::vector<std::uint32_t> gids = GidsFromXmlData(*data, width * height, error);
        if (!error.empty()) {
            map.warnings.push_back(layerName + ": " + error);
            continue;
        }
        EmitTileLayer(layerName, 0, order++, width, height, tileWidth, gids, tilesets, map, warnedFlip, warnedCrop);
    }
}

ImportedMap ImportTmx(const std::string& text, const std::filesystem::path& path) {
    ImportedMap map;
    map.name = path.stem().string();
    XmlParser parser(text);
    XmlNode root;
    std::string error;
    if (!parser.Parse(root, error)) {
        map.warnings.push_back(error.empty() ? "Map XML could not be parsed" : error);
        return map;
    }
    if (root.name != "map") {
        map.warnings.push_back("XML root is not a Tiled map");
        return map;
    }
    const std::string orientation(XmlAttr(root, "orientation"));
    if (!orientation.empty() && orientation != "orthogonal") {
        map.warnings.push_back("Only orthogonal maps can be imported");
        return map;
    }
    const std::string infinite(XmlAttr(root, "infinite"));
    if (infinite == "1" || Lower(infinite) == "true") {
        map.warnings.push_back("Infinite maps are not supported");
        return map;
    }
    const int width = XmlInt(root, "width", 0);
    const int height = XmlInt(root, "height", 0);
    const int tileWidth = XmlInt(root, "tilewidth", 16);
    const int tileHeight = XmlInt(root, "tileheight", tileWidth);
    if (width <= 0 || height <= 0) {
        map.warnings.push_back("Map has no size");
        return map;
    }
    std::vector<TilesetSource> tilesets;
    for (const XmlNode& child : root.children) {
        if (child.name == "tileset") {
            AddXmlTileset(child, path.parent_path(), tilesets, map.warnings);
        }
    }
    for (const TilesetSource& tileset : tilesets) {
        map.tilesets.push_back(tileset.tileset);
    }
    bool warnedFlip = false;
    bool warnedCrop = false;
    bool warnedOutside = false;
    int order = 0;
    WalkXmlLayers(root, width, height, tileWidth, tileHeight, tilesets, map, order, warnedFlip, warnedCrop, warnedOutside);
    ImportedLevel level;
    level.name = map.name.empty() ? "Map" : map.name;
    map.levels.push_back(std::move(level));
    map.ok = true;
    return map;
}
}  // namespace hyko

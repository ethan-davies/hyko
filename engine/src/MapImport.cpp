#include "hyko/MapImport.h"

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
namespace {

using json = nlohmann::json;

constexpr int kMaxImportedTiles = 256;
constexpr int kMaxSourceTiles = 4096;
constexpr std::uint32_t kFlipMask = 0xE0000000u;

struct XmlNode {
    std::string name;
    std::string text;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<XmlNode> children;
};

struct TilesetSource {
    ImportedTileset tileset;
    int firstGid = 1;
};

struct RawObject {
    std::string name;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
    std::uint32_t gid = 0;
    bool hasGid = false;
};

std::string Lower(std::string text) {
    for (char& character : text) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return text;
}

std::string ExtensionOf(const std::filesystem::path& path) {
    return Lower(path.extension().string());
}

std::filesystem::path JoinPath(const std::filesystem::path& base, const std::string& relative) {
    if (relative.empty()) {
        return {};
    }
    const std::filesystem::path file(relative);
    if (file.is_absolute()) {
        return file;
    }
    return (base / file).lexically_normal();
}

std::string ReadFile(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "Could not read " + path.generic_string();
        return {};
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (!in && !in.eof()) {
        error = "Could not read " + path.generic_string();
        return {};
    }
    std::string text = buffer.str();
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    return text;
}

int GridCount(int imageSize, int tileSize, int margin, int spacing) {
    const int stride = tileSize + std::max(spacing, 0);
    if (imageSize <= 0 || tileSize <= 0 || stride <= 0) {
        return 1;
    }
    const int usable = imageSize - std::max(margin, 0) * 2 + std::max(spacing, 0);
    return std::max(1, usable / stride);
}

void FinishTileset(ImportedTileset& tileset, int imageWidth, int imageHeight) {
    if (tileset.tileWidth <= 0) {
        tileset.tileWidth = 16;
    }
    if (tileset.tileHeight <= 0) {
        tileset.tileHeight = tileset.tileWidth;
    }
    if (tileset.columns <= 0) {
        tileset.columns = GridCount(imageWidth, tileset.tileWidth, tileset.margin, tileset.spacing);
    }
    if (tileset.rows <= 0) {
        tileset.rows = GridCount(imageHeight, tileset.tileHeight, tileset.margin, tileset.spacing);
    }
}

float TileWorldSize(int tilePixels) {
    return static_cast<float>(std::max(tilePixels, 1)) / kMapPixelsPerUnit;
}

struct GidHit {
    int tileset = -1;
    int frame = -1;
    bool flipped = false;
};

GidHit FindGid(std::uint32_t raw, const std::vector<TilesetSource>& tilesets) {
    GidHit hit;
    hit.flipped = (raw & kFlipMask) != 0;
    const std::uint32_t gid = raw & ~kFlipMask;
    if (gid == 0) {
        return hit;
    }
    int best = -1;
    int bestGid = -1;
    for (int index = 0; index < static_cast<int>(tilesets.size()); ++index) {
        const int first = tilesets[static_cast<std::size_t>(index)].firstGid;
        if (first > 0 && first <= static_cast<int>(gid) && first >= bestGid) {
            best = index;
            bestGid = first;
        }
    }
    if (best < 0) {
        return hit;
    }
    hit.tileset = best;
    hit.frame = static_cast<int>(gid) - bestGid;
    return hit;
}

void NoteFlip(bool flipped, bool& warned, std::vector<std::string>& warnings) {
    if (!flipped || warned) {
        return;
    }
    warned = true;
    warnings.push_back("Tile flip flags were ignored");
}

void NoteCrop(int width, int height, bool& warned, std::vector<std::string>& warnings) {
    if ((width <= kMaxImportedTiles && height <= kMaxImportedTiles) || warned) {
        return;
    }
    warned = true;
    warnings.push_back("Layers larger than 256 tiles were cropped");
}

bool DecodeBase64(std::string_view text, std::vector<unsigned char>& out) {
    int value = 0;
    int bits = 0;
    for (const char character : text) {
        if (character == '=' || std::isspace(static_cast<unsigned char>(character)) != 0) {
            continue;
        }
        int digit = -1;
        if (character >= 'A' && character <= 'Z') {
            digit = character - 'A';
        } else if (character >= 'a' && character <= 'z') {
            digit = character - 'a' + 26;
        } else if (character >= '0' && character <= '9') {
            digit = character - '0' + 52;
        } else if (character == '+') {
            digit = 62;
        } else if (character == '/') {
            digit = 63;
        }
        if (digit < 0) {
            return false;
        }
        value = (value << 6) | digit;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((value >> bits) & 0xFF));
        }
    }
    return true;
}

bool InflateZlib(const std::vector<unsigned char>& source, std::size_t expected, std::vector<unsigned char>& out) {
    if (source.empty()) {
        return false;
    }
    if (expected < source.size()) {
        expected = source.size() * 4 + 64;
    }
    out.resize(expected);
    uLongf destination = static_cast<uLongf>(out.size());
    int result = uncompress(out.data(), &destination, source.data(), static_cast<uLong>(source.size()));
    if (result == Z_BUF_ERROR) {
        out.resize(expected * 2 + 64);
        destination = static_cast<uLongf>(out.size());
        result = uncompress(out.data(), &destination, source.data(), static_cast<uLong>(source.size()));
    }
    if (result != Z_OK) {
        return false;
    }
    out.resize(static_cast<std::size_t>(destination));
    return true;
}

std::vector<std::uint32_t> GidsFromBytes(const std::vector<unsigned char>& bytes) {
    std::vector<std::uint32_t> gids;
    gids.reserve(bytes.size() / 4);
    for (std::size_t index = 0; index + 3 < bytes.size(); index += 4) {
        const std::uint32_t gid = static_cast<std::uint32_t>(bytes[index]) |
            (static_cast<std::uint32_t>(bytes[index + 1]) << 8) |
            (static_cast<std::uint32_t>(bytes[index + 2]) << 16) |
            (static_cast<std::uint32_t>(bytes[index + 3]) << 24);
        gids.push_back(gid);
    }
    return gids;
}

std::vector<std::uint32_t> ParseCsvGids(std::string_view text) {
    std::vector<std::uint32_t> gids;
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() &&
            (std::isspace(static_cast<unsigned char>(text[index])) != 0 || text[index] == ',')) {
            ++index;
        }
        if (index >= text.size()) {
            break;
        }
        const std::size_t start = index;
        if (text[index] == '-' || text[index] == '+') {
            ++index;
        }
        while (index < text.size() && std::isdigit(static_cast<unsigned char>(text[index])) != 0) {
            ++index;
        }
        if (start == index) {
            ++index;
            continue;
        }
        const std::string token(text.substr(start, index - start));
        gids.push_back(static_cast<std::uint32_t>(std::strtoull(token.c_str(), nullptr, 10)));
    }
    return gids;
}

bool ReadJsonGid(const json& value, std::uint32_t& gid) {
    if (value.is_number_unsigned()) {
        gid = static_cast<std::uint32_t>(value.get<std::uint64_t>() & 0xFFFFFFFFull);
        return true;
    }
    if (value.is_number_integer()) {
        const std::int64_t number = value.get<std::int64_t>();
        if (number < 0) {
            return false;
        }
        gid = static_cast<std::uint32_t>(static_cast<std::uint64_t>(number) & 0xFFFFFFFFull);
        return true;
    }
    return false;
}

std::string_view XmlAttr(const XmlNode& node, std::string_view key) {
    for (const auto& [name, value] : node.attributes) {
        if (name == key) {
            return value;
        }
    }
    return {};
}

int XmlInt(const XmlNode& node, const char* key, int fallback) {
    const std::string value(XmlAttr(node, key));
    if (value.empty()) {
        return fallback;
    }
    return static_cast<int>(std::strtol(value.c_str(), nullptr, 10));
}

double XmlDouble(const XmlNode& node, const char* key, double fallback) {
    const std::string value(XmlAttr(node, key));
    if (value.empty()) {
        return fallback;
    }
    return std::strtod(value.c_str(), nullptr);
}

std::uint32_t XmlGid(const XmlNode& node, const char* key) {
    const std::string value(XmlAttr(node, key));
    if (value.empty()) {
        return 0;
    }
    return static_cast<std::uint32_t>(std::strtoull(value.c_str(), nullptr, 10));
}

const XmlNode* XmlChild(const XmlNode& node, std::string_view name) {
    for (const XmlNode& child : node.children) {
        if (child.name == name) {
            return &child;
        }
    }
    return nullptr;
}

std::string DecodeXml(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] != '&') {
            out.push_back(text[index]);
            continue;
        }
        const std::size_t end = text.find(';', index + 1);
        if (end == std::string_view::npos) {
            out.push_back('&');
            continue;
        }
        const std::string_view token = text.substr(index + 1, end - index - 1);
        if (token == "amp") {
            out.push_back('&');
        } else if (token == "lt") {
            out.push_back('<');
        } else if (token == "gt") {
            out.push_back('>');
        } else if (token == "quot") {
            out.push_back('"');
        } else if (token == "apos") {
            out.push_back('\'');
        } else if (!token.empty() && token.front() == '#') {
            const int code = token.size() > 1 && token[1] == 'x'
                ? static_cast<int>(std::strtol(std::string(token.substr(2)).c_str(), nullptr, 16))
                : static_cast<int>(std::strtol(std::string(token.substr(1)).c_str(), nullptr, 10));
            if (code > 0 && code < 128) {
                out.push_back(static_cast<char>(code));
            }
        } else {
            out.push_back('&');
            out.append(token);
            out.push_back(';');
            continue;
        }
        index = end;
    }
    return out;
}

class XmlParser {
public:
    explicit XmlParser(std::string_view text)
        : m_Text(text) {}

    bool Parse(XmlNode& root, std::string& error) {
        SkipNoise();
        if (m_Index >= m_Text.size() || m_Text[m_Index] != '<') {
            error = "Map XML is empty";
            return false;
        }
        if (!ParseElement(root)) {
            error = "Map XML could not be parsed";
            return false;
        }
        return true;
    }

private:
    void SkipSpace() {
        while (m_Index < m_Text.size() && std::isspace(static_cast<unsigned char>(m_Text[m_Index])) != 0) {
            ++m_Index;
        }
    }

    void SkipNoise() {
        for (;;) {
            SkipSpace();
            if (m_Index + 1 >= m_Text.size() || m_Text[m_Index] != '<') {
                return;
            }
            if (m_Text.compare(m_Index, 4, "<!--") == 0) {
                const std::size_t end = m_Text.find("-->", m_Index + 4);
                if (end == std::string_view::npos) {
                    m_Index = m_Text.size();
                    return;
                }
                m_Index = end + 3;
                continue;
            }
            if (m_Text.compare(m_Index, 2, "<?") == 0 || m_Text.compare(m_Index, 2, "<!") == 0) {
                const std::size_t end = m_Text.find('>', m_Index + 2);
                if (end == std::string_view::npos) {
                    m_Index = m_Text.size();
                    return;
                }
                m_Index = end + 1;
                continue;
            }
            return;
        }
    }

    bool ParseName(std::string& name) {
        const std::size_t start = m_Index;
        while (m_Index < m_Text.size()) {
            const unsigned char character = static_cast<unsigned char>(m_Text[m_Index]);
            if (std::isalnum(character) == 0 && character != '_' && character != '-' && character != ':' && character != '.') {
                break;
            }
            ++m_Index;
        }
        if (start == m_Index) {
            return false;
        }
        name.assign(m_Text.substr(start, m_Index - start));
        return true;
    }

    bool ParseElement(XmlNode& node) {
        if (m_Index >= m_Text.size() || m_Text[m_Index] != '<') {
            return false;
        }
        ++m_Index;
        if (!ParseName(node.name)) {
            return false;
        }
        while (m_Index < m_Text.size()) {
            SkipSpace();
            if (m_Index >= m_Text.size()) {
                return false;
            }
            if (m_Text[m_Index] == '>') {
                ++m_Index;
                break;
            }
            if (m_Text[m_Index] == '/' && m_Index + 1 < m_Text.size() && m_Text[m_Index + 1] == '>') {
                m_Index += 2;
                return true;
            }
            std::string key;
            if (!ParseName(key)) {
                return false;
            }
            SkipSpace();
            if (m_Index >= m_Text.size() || m_Text[m_Index] != '=') {
                return false;
            }
            ++m_Index;
            SkipSpace();
            if (m_Index >= m_Text.size() || (m_Text[m_Index] != '"' && m_Text[m_Index] != '\'')) {
                return false;
            }
            const char quote = m_Text[m_Index++];
            const std::size_t start = m_Index;
            while (m_Index < m_Text.size() && m_Text[m_Index] != quote) {
                ++m_Index;
            }
            if (m_Index >= m_Text.size()) {
                return false;
            }
            node.attributes.emplace_back(std::move(key), DecodeXml(m_Text.substr(start, m_Index - start)));
            ++m_Index;
        }

        std::string text;
        while (m_Index < m_Text.size()) {
            if (m_Text[m_Index] == '<') {
                if (m_Index + 1 < m_Text.size() && m_Text[m_Index + 1] == '/') {
                    m_Index += 2;
                    std::string closing;
                    if (!ParseName(closing) || closing != node.name) {
                        return false;
                    }
                    SkipSpace();
                    if (m_Index >= m_Text.size() || m_Text[m_Index] != '>') {
                        return false;
                    }
                    ++m_Index;
                    node.text += DecodeXml(text);
                    return true;
                }
                if (!text.empty()) {
                    node.text += DecodeXml(text);
                    text.clear();
                }
                SkipNoise();
                if (m_Index >= m_Text.size() || m_Text[m_Index] != '<') {
                    return false;
                }
                XmlNode child;
                if (!ParseElement(child)) {
                    return false;
                }
                node.children.push_back(std::move(child));
                continue;
            }
            text.push_back(m_Text[m_Index]);
            ++m_Index;
        }
        return false;
    }

    std::string_view m_Text;
    std::size_t m_Index = 0;
};

void EmitTileLayer(
    const std::string& name,
    int level,
    int order,
    int width,
    int height,
    int tileWidth,
    const std::vector<std::uint32_t>& gids,
    const std::vector<TilesetSource>& tilesets,
    ImportedMap& map,
    bool& warnedFlip,
    bool& warnedCrop) {
    if (width <= 0 || height <= 0) {
        return;
    }
    NoteCrop(width, height, warnedCrop, map.warnings);
    const int columns = std::min(width, kMaxImportedTiles);
    const int rows = std::min(height, kMaxImportedTiles);
    std::vector<std::vector<int>> cells(tilesets.size());
    std::vector<char> used(tilesets.size(), 0);
    for (std::vector<int>& layer : cells) {
        layer.assign(static_cast<std::size_t>(columns * rows), -1);
    }
    for (int fileRow = 0; fileRow < rows; ++fileRow) {
        for (int fileColumn = 0; fileColumn < columns; ++fileColumn) {
            const std::size_t source = static_cast<std::size_t>(fileRow * width + fileColumn);
            if (source >= gids.size()) {
                continue;
            }
            const GidHit hit = FindGid(gids[source], tilesets);
            NoteFlip(hit.flipped, warnedFlip, map.warnings);
            if (hit.tileset < 0 || hit.frame < 0) {
                continue;
            }
            const int hykoY = rows - 1 - fileRow;
            cells[static_cast<std::size_t>(hit.tileset)][static_cast<std::size_t>(hykoY * columns + fileColumn)] = hit.frame;
            used[static_cast<std::size_t>(hit.tileset)] = 1;
        }
    }
    if (tilesets.empty()) {
        map.warnings.push_back(name + " has no tileset");
        return;
    }
    bool any = false;
    for (int index = 0; index < static_cast<int>(tilesets.size()); ++index) {
        if (used[static_cast<std::size_t>(index)] == 0) {
            continue;
        }
        any = true;
        ImportedTileLayer layer;
        layer.name = tilesets.size() == 1 ? name : name + " " + tilesets[static_cast<std::size_t>(index)].tileset.name;
        if (layer.name.empty()) {
            layer.name = "Tilemap";
        }
        layer.level = level;
        layer.tileset = index;
        layer.order = order;
        layer.columns = columns;
        layer.rows = rows;
        layer.tileSize = TileWorldSize(tilesets[static_cast<std::size_t>(index)].tileset.tileWidth);
        layer.cells = std::move(cells[static_cast<std::size_t>(index)]);
        map.layers.push_back(std::move(layer));
    }
    if (!any) {
        ImportedTileLayer layer;
        layer.name = name.empty() ? "Tilemap" : name;
        layer.level = level;
        layer.tileset = 0;
        layer.order = order;
        layer.columns = columns;
        layer.rows = rows;
        layer.tileSize = TileWorldSize(tileWidth);
        layer.cells.assign(static_cast<std::size_t>(columns * rows), -1);
        map.layers.push_back(std::move(layer));
    }
}

void EmitObject(
    const RawObject& object,
    int level,
    int cropColumns,
    int cropRows,
    int tileWidth,
    int tileHeight,
    const std::vector<TilesetSource>& tilesets,
    ImportedMap& map,
    bool& warnedFlip,
    bool& warnedOutside) {
    const double mapWidth = static_cast<double>(cropColumns) * tileWidth;
    const double mapHeight = static_cast<double>(cropRows) * tileHeight;
    if (object.x < 0.0 || object.y < 0.0 || object.x >= mapWidth || object.y >= mapHeight) {
        if (!warnedOutside) {
            warnedOutside = true;
            map.warnings.push_back("Objects outside the imported area were skipped");
        }
        return;
    }
    double centerX = object.x;
    double centerY = object.y;
    if (object.hasGid) {
        centerX += object.width * 0.5;
        centerY -= object.height * 0.5;
    } else if (object.width > 0.0 || object.height > 0.0) {
        centerX += object.width * 0.5;
        centerY += object.height * 0.5;
    }
    ImportedObject imported;
    imported.name = object.name.empty() ? "Object" : object.name;
    imported.level = level;
    imported.position = glm::vec2(
        static_cast<float>(centerX / kMapPixelsPerUnit),
        static_cast<float>((mapHeight - centerY) / kMapPixelsPerUnit));
    if (object.hasGid) {
        const GidHit hit = FindGid(object.gid, tilesets);
        NoteFlip(hit.flipped, warnedFlip, map.warnings);
        imported.tileset = hit.tileset;
        imported.frame = hit.frame;
    }
    map.objects.push_back(std::move(imported));
}

bool GidsFromEncoded(
    const std::string& text,
    const std::string& encoding,
    const std::string& compression,
    int expected,
    std::vector<std::uint32_t>& gids,
    std::string& error) {
    const std::string kind = Lower(encoding);
    const std::string compressed = Lower(compression);
    if (compressed == "gzip" || compressed == "zstd") {
        error = "Compressed tile data uses " + compressed + ", which is not supported. Save the map as CSV, JSON, or zlib.";
        return false;
    }
    if (kind.empty() || kind == "csv") {
        gids = ParseCsvGids(text);
    } else if (kind == "base64") {
        std::vector<unsigned char> bytes;
        if (!DecodeBase64(text, bytes)) {
            error = "Tile data is not valid base64";
            return false;
        }
        if (compressed == "zlib") {
            std::vector<unsigned char> inflated;
            const std::size_t bytesNeeded = static_cast<std::size_t>(std::max(expected, 0)) * 4;
            if (!InflateZlib(bytes, bytesNeeded, inflated)) {
                error = "Tile data could not be inflated";
                return false;
            }
            bytes = std::move(inflated);
        } else if (!compressed.empty()) {
            error = "Unknown tile compression " + compressed;
            return false;
        }
        gids = GidsFromBytes(bytes);
    } else {
        error = "Unknown tile encoding " + encoding;
        return false;
    }
    if (expected > 0) {
        gids.resize(static_cast<std::size_t>(expected), 0);
    }
    return true;
}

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

}  // namespace

ImportedMap ImportMap(const std::filesystem::path& path) {
    ImportedMap map;
    map.name = path.stem().string();
    std::string error;
    const std::string text = ReadFile(path, error);
    if (!error.empty()) {
        map.warnings.push_back(error);
        return map;
    }
    const std::string extension = ExtensionOf(path);
    try {
        if (extension == ".ldtk") {
            return ImportLdtk(json::parse(text), path);
        }
        if (extension == ".tmx") {
            return ImportTmx(text, path);
        }
        if (extension == ".tmj" || extension == ".json") {
            return ImportTiledJson(json::parse(text), path);
        }
    } catch (const json::exception&) {
        map.warnings.push_back("Map JSON could not be parsed");
        return map;
    }
    map.warnings.push_back("Unsupported map file " + path.filename().string());
    return map;
}

bool PackTilesetImage(
    const std::filesystem::path& source,
    int tileWidth,
    int tileHeight,
    int columns,
    int rows,
    int margin,
    int spacing,
    const std::filesystem::path& destination,
    std::string& error) {
    if (tileWidth <= 0 || tileHeight <= 0 || columns <= 0 || rows <= 0) {
        error = "Tileset grid is invalid";
        return false;
    }
    int imageWidth = 0;
    int imageHeight = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load(source.string().c_str(), &imageWidth, &imageHeight, &channels, 4);
    if (pixels == nullptr) {
        error = "Could not read " + source.generic_string();
        return false;
    }
    const int strideX = tileWidth + std::max(spacing, 0);
    const int strideY = tileHeight + std::max(spacing, 0);
    const int packedWidth = columns * tileWidth;
    const int packedHeight = rows * tileHeight;
    std::vector<unsigned char> packed(static_cast<std::size_t>(packedWidth * packedHeight * 4), 0);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const int sourceX = margin + column * strideX;
            const int sourceY = margin + row * strideY;
            for (int y = 0; y < tileHeight; ++y) {
                if (sourceY + y < 0 || sourceY + y >= imageHeight) {
                    continue;
                }
                for (int x = 0; x < tileWidth; ++x) {
                    if (sourceX + x < 0 || sourceX + x >= imageWidth) {
                        continue;
                    }
                    const std::size_t from = static_cast<std::size_t>(((sourceY + y) * imageWidth + (sourceX + x)) * 4);
                    const std::size_t to = static_cast<std::size_t>(((row * tileHeight + y) * packedWidth + (column * tileWidth + x)) * 4);
                    std::memcpy(packed.data() + to, pixels + from, 4);
                }
            }
        }
    }
    stbi_image_free(pixels);
    std::error_code failure;
    if (destination.has_parent_path()) {
        std::filesystem::create_directories(destination.parent_path(), failure);
    }
    if (failure || stbi_write_png(destination.string().c_str(), packedWidth, packedHeight, 4, packed.data(), packedWidth * 4) == 0) {
        error = "Could not write " + destination.generic_string();
        return false;
    }
    return true;
}

}  // namespace hyko

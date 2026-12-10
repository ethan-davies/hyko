#pragma once

#include "hyko/MapImport.h"

#include <nlohmann/json.hpp>
#include <zlib.h>

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyko {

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

inline std::string Lower(std::string text) {
    for (char& character : text) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return text;
}

inline std::string ExtensionOf(const std::filesystem::path& path) {
    return Lower(path.extension().string());
}

inline std::filesystem::path JoinPath(const std::filesystem::path& base, const std::string& relative) {
    if (relative.empty()) {
        return {};
    }
    const std::filesystem::path file(relative);
    if (file.is_absolute()) {
        return file;
    }
    return (base / file).lexically_normal();
}

inline std::string ReadFile(const std::filesystem::path& path, std::string& error) {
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

inline int GridCount(int imageSize, int tileSize, int margin, int spacing) {
    const int stride = tileSize + std::max(spacing, 0);
    if (imageSize <= 0 || tileSize <= 0 || stride <= 0) {
        return 1;
    }
    const int usable = imageSize - std::max(margin, 0) * 2 + std::max(spacing, 0);
    return std::max(1, usable / stride);
}

inline void FinishTileset(ImportedTileset& tileset, int imageWidth, int imageHeight) {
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

inline float TileWorldSize(int tilePixels) {
    return static_cast<float>(std::max(tilePixels, 1)) / kMapPixelsPerUnit;
}

struct GidHit {
    int tileset = -1;
    int frame = -1;
    bool flipped = false;
};

inline GidHit FindGid(std::uint32_t raw, const std::vector<TilesetSource>& tilesets) {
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

inline void NoteFlip(bool flipped, bool& warned, std::vector<std::string>& warnings) {
    if (!flipped || warned) {
        return;
    }
    warned = true;
    warnings.push_back("Tile flip flags were ignored");
}

inline void NoteCrop(int width, int height, bool& warned, std::vector<std::string>& warnings) {
    if ((width <= kMaxImportedTiles && height <= kMaxImportedTiles) || warned) {
        return;
    }
    warned = true;
    warnings.push_back("Layers larger than 256 tiles were cropped");
}

inline bool DecodeBase64(std::string_view text, std::vector<unsigned char>& out) {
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

inline bool InflateZlib(const std::vector<unsigned char>& source, std::size_t expected, std::vector<unsigned char>& out) {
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

inline std::vector<std::uint32_t> GidsFromBytes(const std::vector<unsigned char>& bytes) {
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

inline std::vector<std::uint32_t> ParseCsvGids(std::string_view text) {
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

inline bool ReadJsonGid(const json& value, std::uint32_t& gid) {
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


inline void EmitTileLayer(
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

inline void EmitObject(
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

inline bool GidsFromEncoded(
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

inline std::string_view XmlAttr(const XmlNode& node, std::string_view key) {
    for (const auto& [name, value] : node.attributes) {
        if (name == key) {
            return value;
        }
    }
    return {};
}

inline int XmlInt(const XmlNode& node, const char* key, int fallback) {
    const std::string value(XmlAttr(node, key));
    if (value.empty()) {
        return fallback;
    }
    return static_cast<int>(std::strtol(value.c_str(), nullptr, 10));
}

inline double XmlDouble(const XmlNode& node, const char* key, double fallback) {
    const std::string value(XmlAttr(node, key));
    if (value.empty()) {
        return fallback;
    }
    return std::strtod(value.c_str(), nullptr);
}

inline std::uint32_t XmlGid(const XmlNode& node, const char* key) {
    const std::string value(XmlAttr(node, key));
    if (value.empty()) {
        return 0;
    }
    return static_cast<std::uint32_t>(std::strtoull(value.c_str(), nullptr, 10));
}

inline const XmlNode* XmlChild(const XmlNode& node, std::string_view name) {
    for (const XmlNode& child : node.children) {
        if (child.name == name) {
            return &child;
        }
    }
    return nullptr;
}

inline std::string DecodeXml(std::string_view text) {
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

void ReadTilesetFields(ImportedTileset& tileset, int tileWidth, int tileHeight, int columns, int margin, int spacing);
bool LoadExternalTileset(const std::filesystem::path& path, TilesetSource& source, std::string& error);
bool LayerTooBig(int width, int height, const std::string& name, std::vector<std::string>& warnings);

ImportedMap ImportTiledJson(const json& document, const std::filesystem::path& path);
ImportedMap ImportTmx(const std::string& text, const std::filesystem::path& path);
ImportedMap ImportLdtk(const json& document, const std::filesystem::path& path);

}  // namespace hyko

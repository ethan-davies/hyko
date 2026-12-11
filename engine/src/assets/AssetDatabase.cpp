#include "hyko/AssetDatabase.h"

#include "hyko/AssetPack.h"
#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <random>

namespace hyko {
namespace {

using json = nlohmann::json;

std::string LowerExt(const std::filesystem::path& path) {
    std::string ext = path.extension().string();
    for (char& c : ext) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return ext;
}

bool IsHexChar(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool ShouldIgnoreFile(const std::filesystem::path& path) {
    const std::string ext = LowerExt(path);
    if (ext == ".meta") {
        return true;
    }
    const std::string name = path.filename().string();
    if (name.empty() || name[0] == '.') {
        return true;
    }
    return false;
}

const char* FilterName(TextureFilterMode mode) {
    return mode == TextureFilterMode::Nearest ? "nearest" : "linear";
}

TextureFilterMode FilterFromName(std::string_view name, TextureFilterMode fallback) {
    if (name == "nearest") {
        return TextureFilterMode::Nearest;
    }
    if (name == "linear") {
        return TextureFilterMode::Linear;
    }
    return fallback;
}

const char* WrapName(TextureWrapMode mode) {
    switch (mode) {
        case TextureWrapMode::Repeat:
            return "repeat";
        case TextureWrapMode::MirroredRepeat:
            return "mirroredRepeat";
        case TextureWrapMode::ClampToEdge:
        default:
            return "clamp";
    }
}

TextureWrapMode WrapFromName(std::string_view name) {
    if (name == "repeat") {
        return TextureWrapMode::Repeat;
    }
    if (name == "mirroredRepeat") {
        return TextureWrapMode::MirroredRepeat;
    }
    return TextureWrapMode::ClampToEdge;
}

const char* CompressionName(AudioCompressionHint hint) {
    switch (hint) {
        case AudioCompressionHint::Vorbis:
            return "vorbis";
        case AudioCompressionHint::Adpcm:
            return "adpcm";
        case AudioCompressionHint::None:
        default:
            return "none";
    }
}

AudioCompressionHint CompressionFromName(std::string_view name) {
    if (name == "vorbis") {
        return AudioCompressionHint::Vorbis;
    }
    if (name == "adpcm") {
        return AudioCompressionHint::Adpcm;
    }
    return AudioCompressionHint::None;
}

void ReadImporterJson(const json& doc, AssetMeta& meta) {
    if (!doc.contains("importer") || !doc.at("importer").is_object()) {
        return;
    }
    const json& imp = doc.at("importer");
    switch (meta.type) {
        case AssetType::Texture:
            if (imp.contains("filter") && imp.at("filter").is_string()) {
                meta.texture.filter = FilterFromName(imp.at("filter").get<std::string>(), meta.texture.filter);
            }
            if (imp.contains("wrap") && imp.at("wrap").is_string()) {
                meta.texture.wrap = WrapFromName(imp.at("wrap").get<std::string>());
            }
            if (imp.contains("mipmaps") && imp.at("mipmaps").is_boolean()) {
                meta.texture.mipmaps = imp.at("mipmaps").get<bool>();
            }
            if (imp.contains("srgb") && imp.at("srgb").is_boolean()) {
                meta.texture.srgb = imp.at("srgb").get<bool>();
            }
            if (imp.contains("pixelsPerUnit") && imp.at("pixelsPerUnit").is_number()) {
                meta.sprite.pixelsPerUnit = std::max(1.0f, imp.at("pixelsPerUnit").get<float>());
            }
            break;
        case AssetType::Sprite:
            if (imp.contains("pixelsPerUnit") && imp.at("pixelsPerUnit").is_number()) {
                meta.sprite.pixelsPerUnit = std::max(1.0f, imp.at("pixelsPerUnit").get<float>());
            }
            if (imp.contains("filter") && imp.at("filter").is_string()) {
                meta.sprite.filter = FilterFromName(imp.at("filter").get<std::string>(), meta.sprite.filter);
            }
            break;
        case AssetType::Mesh:
            if (imp.contains("scale") && imp.at("scale").is_number()) {
                const float s = imp.at("scale").get<float>();
                meta.mesh.scale = s > 0.0001f ? s : 1.0f;
            }
            if (imp.contains("upAxis") && imp.at("upAxis").is_string()) {
                meta.mesh.upAxis = imp.at("upAxis").get<std::string>() == "z" ? MeshUpAxis::Z : MeshUpAxis::Y;
            }
            break;
        case AssetType::Audio:
            if (imp.contains("streaming") && imp.at("streaming").is_boolean()) {
                meta.audio.streaming = imp.at("streaming").get<bool>();
            }
            if (imp.contains("compression") && imp.at("compression").is_string()) {
                meta.audio.compression = CompressionFromName(imp.at("compression").get<std::string>());
            }
            break;
        default:
            break;
    }
}

json WriteImporterJson(const AssetMeta& meta) {
    json imp = json::object();
    switch (meta.type) {
        case AssetType::Texture:
            imp["filter"] = FilterName(meta.texture.filter);
            imp["wrap"] = WrapName(meta.texture.wrap);
            imp["mipmaps"] = meta.texture.mipmaps;
            imp["srgb"] = meta.texture.srgb;
            break;
        case AssetType::Sprite:
            imp["pixelsPerUnit"] = meta.sprite.pixelsPerUnit;
            imp["filter"] = FilterName(meta.sprite.filter);
            break;
        case AssetType::Mesh:
            imp["scale"] = meta.mesh.scale;
            imp["upAxis"] = meta.mesh.upAxis == MeshUpAxis::Z ? "z" : "y";
            break;
        case AssetType::Audio:
            imp["streaming"] = meta.audio.streaming;
            imp["compression"] = CompressionName(meta.audio.compression);
            break;
        default:
            break;
    }
    return imp;
}

}  // namespace

std::string GenerateGuid() {
    thread_local std::mt19937_64 rng([] {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd()};
        return std::mt19937_64(seq);
    }());

    std::uniform_int_distribution<std::uint64_t> dist;
    std::uint64_t a = dist(rng);
    std::uint64_t b = dist(rng);

    // Set UUID version 4 and RFC 4122 variant bits.
    a = (a & 0xffffffffffff0fffull) | 0x0000000000004000ull;
    b = (b & 0x3fffffffffffffffull) | 0x8000000000000000ull;

    char buf[37];
    std::snprintf(
        buf,
        sizeof(buf),
        "%08x-%04x-%04x-%04x-%012llx",
        static_cast<unsigned int>((a >> 32) & 0xffffffffu),
        static_cast<unsigned int>((a >> 16) & 0xffffu),
        static_cast<unsigned int>(a & 0xffffu),
        static_cast<unsigned int>((b >> 48) & 0xffffu),
        static_cast<unsigned long long>(b & 0x0000ffffffffffffull));
    return std::string(buf);
}

bool IsValidGuid(std::string_view value) {
    if (value.size() != 36) {
        return false;
    }
    for (std::size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (value[i] != '-') {
                return false;
            }
        } else if (!IsHexChar(value[i])) {
            return false;
        }
    }
    return true;
}

std::filesystem::path MetaPathForAsset(const std::filesystem::path& assetPath) {
    if (assetPath.empty()) {
        return {};
    }
    std::filesystem::path meta = assetPath;
    meta += ".meta";
    return meta;
}

AssetType DetectAssetType(const std::filesystem::path& assetPath) {
    const std::string ext = LowerExt(assetPath);
    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".hdr") {
        return AssetType::Texture;
    }
    if (ext == ".gltf" || ext == ".glb") {
        return AssetType::Mesh;
    }
    if (ext == ".wav" || ext == ".ogg" || ext == ".mp3" || ext == ".flac") {
        return AssetType::Audio;
    }
    if (ext == ".sprite") {
        return AssetType::Sprite;
    }
    if (ext == ".vert" || ext == ".frag" || ext == ".glsl") {
        return AssetType::Shader;
    }
    if (ext == ".prefab") {
        return AssetType::Prefab;
    }
    if (ext == ".hyko") {
        return AssetType::Scene;
    }
    if (ext == ".ttf" || ext == ".otf") {
        return AssetType::Font;
    }
    if (ext == ".asset") {
        return AssetType::DataAsset;
    }
    return AssetType::Unknown;
}

const char* AssetTypeName(AssetType type) {
    switch (type) {
        case AssetType::Texture:
            return "texture";
        case AssetType::Mesh:
            return "mesh";
        case AssetType::Audio:
            return "audio";
        case AssetType::Sprite:
            return "sprite";
        case AssetType::Shader:
            return "shader";
        case AssetType::Prefab:
            return "prefab";
        case AssetType::Scene:
            return "scene";
        case AssetType::Font:
            return "font";
        case AssetType::DataAsset:
            return "data_asset";
        case AssetType::Unknown:
        default:
            return "other";
    }
}

AssetType AssetTypeFromName(std::string_view name) {
    if (name == "texture") return AssetType::Texture;
    if (name == "mesh") return AssetType::Mesh;
    if (name == "audio") return AssetType::Audio;
    if (name == "sprite") return AssetType::Sprite;
    if (name == "shader") return AssetType::Shader;
    if (name == "prefab") return AssetType::Prefab;
    if (name == "scene") return AssetType::Scene;
    if (name == "font") return AssetType::Font;
    if (name == "data_asset") return AssetType::DataAsset;
    return AssetType::Unknown;
}

std::optional<AssetMeta> LoadAssetMeta(const std::filesystem::path& assetPath) {
    const std::filesystem::path metaPath = MetaPathForAsset(assetPath);
    if (metaPath.empty()) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(metaPath, bytes) || bytes.empty()) {
        return std::nullopt;
    }
    json doc;
    try {
        doc = json::parse(bytes.begin(), bytes.end());
    } catch (const json::exception&) {
        return std::nullopt;
    }
    if (!doc.is_object()) {
        return std::nullopt;
    }

    AssetMeta meta;
    meta.version = doc.contains("version") && doc.at("version").is_number_integer() ? doc.at("version").get<int>() : 1;
    if (doc.contains("guid") && doc.at("guid").is_string()) {
        meta.guid = doc.at("guid").get<std::string>();
    }
    if (doc.contains("type") && doc.at("type").is_string()) {
        meta.type = AssetTypeFromName(doc.at("type").get<std::string>());
    }
    if (meta.type == AssetType::Unknown) {
        meta.type = DetectAssetType(assetPath);
    }
    ReadImporterJson(doc, meta);
    return meta;
}

bool SaveAssetMeta(const std::filesystem::path& assetPath, const AssetMeta& meta) {
    const std::filesystem::path metaPath = MetaPathForAsset(assetPath);
    if (metaPath.empty()) {
        return false;
    }

    json doc = json::object();
    // Preserve any existing custom keys in the .meta file.
    if (std::ifstream in(metaPath); in) {
        try {
            json existing = json::parse(in);
            if (existing.is_object()) {
                doc = std::move(existing);
            }
        } catch (const json::exception&) {
        }
    }

    doc["version"] = meta.version;
    doc["guid"] = meta.guid;
    doc["type"] = AssetTypeName(meta.type);
    const json importer = WriteImporterJson(meta);
    if (!importer.empty()) {
        doc["importer"] = importer;
    }

    std::ofstream out(metaPath);
    if (!out) {
        Error("Could not write {}", metaPath.generic_string());
        return false;
    }
    out << doc.dump(2) << '\n';
    return static_cast<bool>(out);
}

AssetMeta EnsureAssetMeta(const std::filesystem::path& assetPath) {
    if (std::optional<AssetMeta> existing = LoadAssetMeta(assetPath)) {
        if (IsValidGuid(existing->guid)) {
            return *existing;
        }
        existing->guid = GenerateGuid();
        if (existing->type == AssetType::Unknown) {
            existing->type = DetectAssetType(assetPath);
        }
        SaveAssetMeta(assetPath, *existing);
        return *existing;
    }

    AssetMeta meta;
    meta.version = 1;
    meta.guid = GenerateGuid();
    meta.type = DetectAssetType(assetPath);
    SaveAssetMeta(assetPath, meta);
    return meta;
}

void AssetDatabase::Clear() {
    m_Root.clear();
    m_GuidToRel.clear();
    m_RelToGuid.clear();
    m_LastPoll = {};
}

std::string AssetDatabase::NormalizeRelative(const std::filesystem::path& path) const {
    if (m_Root.empty() || path.empty()) {
        return {};
    }
    std::error_code error;
    std::filesystem::path rel = path.is_absolute() ? std::filesystem::relative(path, m_Root, error) : path;
    if (error || rel.empty()) {
        return {};
    }
    std::string generic = rel.lexically_normal().generic_string();
    if (generic.rfind("./", 0) == 0) {
        generic.erase(0, 2);
    }
    return generic;
}

void AssetDatabase::IndexFile(const std::filesystem::path& file, bool createMissingMeta) {
    if (ShouldIgnoreFile(file)) {
        return;
    }
    const std::string rel = NormalizeRelative(file);
    if (rel.empty() || rel.find("..") == 0) {
        return;
    }

    std::string guid;
    if (createMissingMeta) {
        guid = EnsureAssetMeta(file).guid;
    } else if (std::optional<AssetMeta> meta = LoadAssetMeta(file); meta && IsValidGuid(meta->guid)) {
        guid = meta->guid;
    }
    if (!IsValidGuid(guid)) {
        return;
    }

    // Handle duplicate GUIDs (e.g., if user copied a file + .meta externally).
    if (const auto it = m_GuidToRel.find(guid); it != m_GuidToRel.end() && it->second != rel) {
        if (createMissingMeta) {
            AssetMeta meta = LoadAssetMeta(file).value_or(AssetMeta{});
            meta.guid = GenerateGuid();
            if (meta.type == AssetType::Unknown) {
                meta.type = DetectAssetType(file);
            }
            SaveAssetMeta(file, meta);
            guid = meta.guid;
        } else {
            return;
        }
    }

    m_GuidToRel[guid] = rel;
    m_RelToGuid[rel] = guid;
}

void AssetDatabase::IndexDirectory(const std::filesystem::path& dir, bool recursive, bool createMissingMeta) {
    std::error_code error;
    if (!std::filesystem::is_directory(dir, error) || error) {
        return;
    }
    if (!recursive) {
        for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
            if (it->is_regular_file() && LowerExt(it->path()) == ".hyko") {
                IndexFile(it->path(), createMissingMeta);
            }
        }
        return;
    }
    for (std::filesystem::recursive_directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file()) {
            IndexFile(it->path(), createMissingMeta);
        }
    }
}

void AssetDatabase::Scan(const std::filesystem::path& projectRoot, bool createMissingMeta) {
    Clear();
    if (projectRoot.empty()) {
        return;
    }
    m_Root = projectRoot;
    IndexDirectory(m_Root / "assets", true, createMissingMeta);
    IndexDirectory(m_Root / "scenes", true, createMissingMeta);
    IndexDirectory(m_Root, false, createMissingMeta);
    m_LastPoll = std::chrono::steady_clock::now();
}

bool AssetDatabase::LoadIndex(const std::filesystem::path& projectRoot, const std::filesystem::path& indexPath) {
    Clear();
    m_Root = projectRoot;
    std::vector<std::uint8_t> bytes;
    if (!ReadFileBytes(indexPath, bytes) || bytes.empty()) {
        return false;
    }
    json doc;
    try {
        doc = json::parse(bytes.begin(), bytes.end());
    } catch (const json::exception&) {
        return false;
    }
    if (!doc.is_object() || !doc.contains("assets") || !doc.at("assets").is_object()) {
        return false;
    }
    for (auto it = doc.at("assets").begin(); it != doc.at("assets").end(); ++it) {
        if (!it.value().is_string()) {
            continue;
        }
        const std::string guid = it.key();
        const std::string rel = it.value().get<std::string>();
        if (IsValidGuid(guid) && !rel.empty()) {
            m_GuidToRel[guid] = rel;
            m_RelToGuid[rel] = guid;
        }
    }
    return true;
}

bool AssetDatabase::SaveIndex(const std::filesystem::path& indexPath) const {
    json assets = json::object();
    for (const auto& [guid, rel] : m_GuidToRel) {
        assets[guid] = rel;
    }
    json doc;
    doc["version"] = 1;
    doc["assets"] = std::move(assets);

    std::ofstream out(indexPath);
    if (!out) {
        Error("Could not write {}", indexPath.generic_string());
        return false;
    }
    out << doc.dump(2) << '\n';
    return static_cast<bool>(out);
}

bool AssetDatabase::PollChanges(bool createMissingMeta) {
    if (m_Root.empty()) {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (m_LastPoll != std::chrono::steady_clock::time_point{} && now - m_LastPoll < std::chrono::milliseconds(1000)) {
        return false;
    }
    m_LastPoll = now;

    const auto prevGuidToRel = m_GuidToRel;
    m_GuidToRel.clear();
    m_RelToGuid.clear();
    IndexDirectory(m_Root / "assets", true, createMissingMeta);
    IndexDirectory(m_Root / "scenes", true, createMissingMeta);
    IndexDirectory(m_Root, false, createMissingMeta);
    return m_GuidToRel != prevGuidToRel;
}

std::filesystem::path AssetDatabase::Resolve(std::string_view id) const {
    if (id.empty()) {
        return {};
    }
    if (IsValidGuid(id)) {
        if (const auto it = m_GuidToRel.find(std::string(id)); it != m_GuidToRel.end()) {
            return m_Root / std::filesystem::path(it->second);
        }
        return {};
    }

    const std::filesystem::path file{std::string(id)};
    if (file.is_absolute()) {
        return file;
    }
    if (m_Root.empty()) {
        return file;
    }

    const std::filesystem::path inAssets = m_Root / "assets" / file;
    if (FileExists(inAssets)) {
        return inAssets;
    }
    const std::filesystem::path inRoot = m_Root / file;
    if (FileExists(inRoot)) {
        return inRoot;
    }
    return inAssets;
}

std::string AssetDatabase::GuidForPath(const std::filesystem::path& path) const {
    if (path.empty()) {
        return {};
    }
    const std::string rel = NormalizeRelative(path);
    if (!rel.empty()) {
        if (const auto it = m_RelToGuid.find(rel); it != m_RelToGuid.end()) {
            return it->second;
        }
        if (const auto it = m_RelToGuid.find("assets/" + rel); it != m_RelToGuid.end()) {
            return it->second;
        }
    }
    return {};
}

std::string AssetDatabase::RelativePathForGuid(std::string_view guid) const {
    if (const auto it = m_GuidToRel.find(std::string(guid)); it != m_GuidToRel.end()) {
        return it->second;
    }
    return {};
}

std::string AssetDatabase::CanonicalId(std::string_view id) const {
    if (id.empty()) {
        return {};
    }
    if (IsValidGuid(id)) {
        return std::string(id);
    }
    const std::string guid = GuidForPath(std::filesystem::path(std::string(id)));
    return guid.empty() ? std::string(id) : guid;
}

std::string AssetDatabase::RegisterAsset(const std::filesystem::path& assetPath, bool createMissingMeta) {
    IndexFile(assetPath, createMissingMeta);
    return GuidForPath(assetPath);
}

void AssetDatabase::NotifyMoved(const std::filesystem::path& oldPath, const std::filesystem::path& newPath) {
    const std::string oldRel = NormalizeRelative(oldPath);
    const std::string newRel = NormalizeRelative(newPath);
    if (oldRel.empty() || newRel.empty()) {
        return;
    }
    const auto it = m_RelToGuid.find(oldRel);
    if (it != m_RelToGuid.end()) {
        const std::string guid = it->second;
        m_RelToGuid.erase(it);
        m_RelToGuid[newRel] = guid;
        m_GuidToRel[guid] = newRel;
        return;
    }
    // If a directory was moved, update any entries under oldRel/.
    const std::string prefix = oldRel + "/";
    std::vector<std::pair<std::string, std::string>> updates;
    for (const auto& [rel, guid] : m_RelToGuid) {
        if (rel.rfind(prefix, 0) == 0) {
            updates.emplace_back(rel, guid);
        }
    }
    for (const auto& [rel, guid] : updates) {
        const std::string updated = newRel + rel.substr(oldRel.size());
        m_RelToGuid.erase(rel);
        m_RelToGuid[updated] = guid;
        m_GuidToRel[guid] = updated;
    }
}

void AssetDatabase::NotifyDeleted(const std::filesystem::path& assetPath) {
    const std::string rel = NormalizeRelative(assetPath);
    if (rel.empty()) {
        return;
    }
    if (const auto it = m_RelToGuid.find(rel); it != m_RelToGuid.end()) {
        m_GuidToRel.erase(it->second);
        m_RelToGuid.erase(it);
        return;
    }
    const std::string prefix = rel + "/";
    std::vector<std::string> toRemove;
    for (const auto& [key, guid] : m_RelToGuid) {
        if (key.rfind(prefix, 0) == 0) {
            toRemove.push_back(key);
        }
    }
    for (const std::string& key : toRemove) {
        m_GuidToRel.erase(m_RelToGuid[key]);
        m_RelToGuid.erase(key);
    }
}

std::vector<std::pair<std::string, std::string>> AssetDatabase::AllEntries() const {
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(m_GuidToRel.size());
    for (const auto& [guid, rel] : m_GuidToRel) {
        out.emplace_back(guid, rel);
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return out;
}

}  // namespace hyko

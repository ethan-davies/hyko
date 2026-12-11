#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hyko {

enum class AssetType {
    Unknown,
    Texture,
    Mesh,
    Audio,
    Sprite,
    Shader,
    Prefab,
    Scene,
    Font,
    DataAsset,
};

enum class TextureFilterMode {
    Linear,
    Nearest,
};

enum class TextureWrapMode {
    ClampToEdge,
    Repeat,
    MirroredRepeat,
};

struct TextureImportSettings {
    TextureFilterMode filter = TextureFilterMode::Linear;
    TextureWrapMode wrap = TextureWrapMode::ClampToEdge;
    bool mipmaps = false;
    bool srgb = false;

    bool operator==(const TextureImportSettings&) const = default;
};

enum class MeshUpAxis {
    Y,
    Z,
};

struct MeshImportSettings {
    float scale = 1.0f;
    MeshUpAxis upAxis = MeshUpAxis::Y;

    bool operator==(const MeshImportSettings&) const = default;
};

enum class AudioCompressionHint {
    None,
    Vorbis,
    Adpcm,
};

struct AudioImportSettings {
    bool streaming = false;
    AudioCompressionHint compression = AudioCompressionHint::None;

    bool operator==(const AudioImportSettings&) const = default;
};

struct SpriteImportSettings {
    float pixelsPerUnit = 16.0f;
    TextureFilterMode filter = TextureFilterMode::Nearest;

    bool operator==(const SpriteImportSettings&) const = default;
};

struct AssetMeta {
    int version = 1;
    std::string guid;
    AssetType type = AssetType::Unknown;
    TextureImportSettings texture;
    MeshImportSettings mesh;
    AudioImportSettings audio;
    SpriteImportSettings sprite;
};

// Generates a lowercase UUIDv4 string ("xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx").
std::string GenerateGuid();
bool IsValidGuid(std::string_view value);

// Returns `<assetPath>.meta` (e.g. `hero.png.meta`).
std::filesystem::path MetaPathForAsset(const std::filesystem::path& assetPath);
// Classifies an asset from its file extension.
AssetType DetectAssetType(const std::filesystem::path& assetPath);
const char* AssetTypeName(AssetType type);
AssetType AssetTypeFromName(std::string_view name);

// Reads/writes sidecar `.meta` files. When loading, preserves unknown keys if later saved
// via SaveAssetMeta, and falls back to reading legacy `<stem>.meta` for sprite settings if needed.
std::optional<AssetMeta> LoadAssetMeta(const std::filesystem::path& assetPath);
bool SaveAssetMeta(const std::filesystem::path& assetPath, const AssetMeta& meta);
// Ensures `<assetPath>.meta` exists with a valid GUID and returns the metadata.
AssetMeta EnsureAssetMeta(const std::filesystem::path& assetPath);

// Indexes GUID <-> project-relative path mappings for assets and scenes under a project root.
class AssetDatabase {
public:
    void Clear();

    // Scans `projectRoot` (assets/, scenes/, and root .hyko files), creating missing .meta files
    // when `createMissingMeta` is true.
    void Scan(const std::filesystem::path& projectRoot, bool createMissingMeta = true);

    // Loads an exported/packed `asset_database.json` index (used by hyko_runtime).
    bool LoadIndex(const std::filesystem::path& projectRoot, const std::filesystem::path& indexPath);
    // Writes a compact `asset_database.json` index for exported builds.
    bool SaveIndex(const std::filesystem::path& indexPath) const;

    // Periodically rescans `assets/` and `scenes/` to pick up externally added/removed/moved files.
    // Returns true if the index changed.
    bool PollChanges(bool createMissingMeta = true);

    const std::filesystem::path& Root() const { return m_Root; }
    bool IsLoaded() const { return !m_Root.empty(); }
    std::size_t AssetCount() const { return m_GuidToRel.size(); }

    // Resolves a GUID or legacy relative path to an absolute filesystem path under `m_Root`.
    std::filesystem::path Resolve(std::string_view id) const;

    // Returns the GUID for an asset (by absolute path, relative path, or existing GUID).
    std::string GuidForPath(const std::filesystem::path& path) const;
    // Returns the project-relative generic path (e.g. "assets/sprites/hero.png") for a GUID.
    std::string RelativePathForGuid(std::string_view guid) const;
    // Converts a legacy path or GUID into its canonical GUID if indexed; otherwise returns `id`.
    std::string CanonicalId(std::string_view id) const;

    // Updates the in-memory index after an asset is created, moved/renamed, or deleted.
    std::string RegisterAsset(const std::filesystem::path& assetPath, bool createMissingMeta = true);
    void NotifyMoved(const std::filesystem::path& oldPath, const std::filesystem::path& newPath);
    void NotifyDeleted(const std::filesystem::path& assetPath);

    std::vector<std::pair<std::string, std::string>> AllEntries() const;

private:
    std::string NormalizeRelative(const std::filesystem::path& path) const;
    void IndexDirectory(const std::filesystem::path& dir, bool recursive, bool createMissingMeta);
    void IndexFile(const std::filesystem::path& file, bool createMissingMeta);

    std::filesystem::path m_Root;
    std::unordered_map<std::string, std::string> m_GuidToRel;
    std::unordered_map<std::string, std::string> m_RelToGuid;
    std::chrono::steady_clock::time_point m_LastPoll{};
};

}  // namespace hyko

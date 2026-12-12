#pragma once

#include "hyko/Handle.h"
#include "hyko/Mesh.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hyko {

class Font;
class Shader;
class Sound;
class SpriteAsset;
class Texture;

// Owns textures, shaders, sounds, sprites, meshes, and fonts. Callers keep handles.
// Get returns null when the handle is null or the asset has been unloaded.
// That pointer is valid only until Unload of the same slot.
class ResourceManager {
public:
    ResourceManager();
    ~ResourceManager();

    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    TextureHandle LoadTexture(const std::filesystem::path& path);
    Texture* Get(TextureHandle handle);
    const Texture* Get(TextureHandle handle) const;
    // The path passed to the LoadTexture that created this object.
    std::optional<std::filesystem::path> TexturePath(TextureHandle handle) const;

    SpriteHandle LoadSprite(const std::filesystem::path& path);
    SpriteHandle CreateSprite(int frameWidth, int frameHeight);
    // Keeps this sprite and records `path` as its cache key. A different sprite
    // already cached at that path is unloaded.
    void BindSprite(SpriteHandle handle, const std::filesystem::path& path);
    SpriteAsset* Get(SpriteHandle handle);
    const SpriteAsset* Get(SpriteHandle handle) const;

    ShaderHandle LoadShader(const std::filesystem::path& vertexPath, const std::filesystem::path& fragmentPath);
    Shader* Get(ShaderHandle handle);
    const Shader* Get(ShaderHandle handle) const;

    SoundHandle LoadSound(const std::filesystem::path& path);
    Sound* Get(SoundHandle handle);
    const Sound* Get(SoundHandle handle) const;

    FontHandle LoadFont(const std::filesystem::path& path);
    Font* Get(FontHandle handle);
    const Font* Get(FontHandle handle) const;

    MeshHandle LoadMesh(const std::filesystem::path& path);
    // Cached built-in. The same primitive always returns the same handle.
    MeshHandle Primitive(MeshPrimitive kind);
    Mesh* Get(MeshHandle handle);
    const Mesh* Get(MeshHandle handle) const;

    void Unload(TextureHandle handle);
    void Unload(ShaderHandle handle);
    void Unload(SoundHandle handle);
    void Unload(SpriteHandle handle);
    void Unload(MeshHandle handle);
    void Unload(FontHandle handle);

    struct ResourceCounts {
        std::size_t textures = 0;
        std::size_t sprites = 0;
        std::size_t shaders = 0;
        std::size_t sounds = 0;
        std::size_t meshes = 0;
        std::size_t fonts = 0;
    };

    ResourceCounts Counts() const;
    std::uint64_t EstimatedVramBytes() const;

    // Reloads loaded textures, shaders, sprites, sounds, and meshes whose files or .meta changed.
    // Polls about twice a second. A write newer than about 100ms waits so a
    // file mid-save is not read half-written. `skip` is left as it is.
    // Returned sprites were reloaded in place; their handles stay valid.
    std::vector<SpriteHandle> ReloadChanged(SpriteHandle skip = {});

    // Immediately reloads any cached texture, mesh, sound, or sprite matching `path`.
    void ReloadAsset(const std::filesystem::path& path);

private:
    static std::string Key(const std::filesystem::path& path);
    void AdoptMeshMaps(Mesh& mesh, const MeshData& data, const std::string& key);

    struct Caches;
    std::unique_ptr<Caches> m_Caches;
};

}  // namespace hyko

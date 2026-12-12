#include "hyko/ResourceManager.h"

#include "hyko/AssetDatabase.h"
#include "hyko/Font.h"
#include "hyko/Log.h"
#include "hyko/Mesh.h"
#include "hyko/Shader.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Texture.h"

#include <chrono>
#include <initializer_list>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hyko {
namespace {

template <typename Tag, typename T>
class ResourceCache {
public:
    using Id = Handle<Tag>;

    ResourceCache() { m_Slots.emplace_back(); }

    Id Insert(std::unique_ptr<T> asset, std::string key, std::filesystem::path path) {
        if (asset == nullptr) {
            return {};
        }

        std::uint32_t index = 0;
        if (!m_Free.empty()) {
            index = m_Free.back();
            m_Free.pop_back();
        } else {
            index = static_cast<std::uint32_t>(m_Slots.size());
            m_Slots.push_back({});
            m_Slots.back().generation = 1;
        }

        if (!key.empty()) {
            if (const auto it = m_ByKey.find(key); it != m_ByKey.end()) {
                Unload(it->second);
            }
        }

        Slot& slot = m_Slots[index];
        slot.asset = std::move(asset);
        slot.key = key;
        slot.path = std::move(path);
        Id handle{index, slot.generation};
        if (!key.empty()) {
            m_ByKey[key] = handle;
        }
        return handle;
    }

    T* Get(Id handle) {
        return const_cast<T*>(static_cast<const ResourceCache*>(this)->Get(handle));
    }

    const T* Get(Id handle) const {
        if (handle.index == 0 || handle.index >= m_Slots.size()) {
            return nullptr;
        }
        const Slot& slot = m_Slots[handle.index];
        if (slot.generation != handle.generation) {
            return nullptr;
        }
        return slot.asset.get();
    }

    void Unload(Id handle) {
        if (handle.index == 0 || handle.index >= m_Slots.size()) {
            return;
        }
        Slot& slot = m_Slots[handle.index];
        if (slot.generation != handle.generation || slot.asset == nullptr) {
            return;
        }
        if (!slot.key.empty()) {
            m_ByKey.erase(slot.key);
        }
        slot.asset.reset();
        slot.key.clear();
        slot.path.clear();
        slot.stamp = {};
        slot.attempt = {};
        slot.generation = slot.generation == 0xffffffffu ? 1u : slot.generation + 1u;
        m_Free.push_back(handle.index);
    }

    Id Find(const std::string& key) const {
        const auto it = m_ByKey.find(key);
        if (it == m_ByKey.end() || Get(it->second) == nullptr) {
            return {};
        }
        return it->second;
    }

    std::optional<std::filesystem::path> PathOf(Id handle) const {
        if (Get(handle) == nullptr) {
            return std::nullopt;
        }
        const std::filesystem::path& path = m_Slots[handle.index].path;
        if (path.empty()) {
            return std::nullopt;
        }
        return path;
    }

    void BindKey(Id handle, std::string key, std::filesystem::path path) {
        if (Get(handle) == nullptr) {
            return;
        }
        Slot& slot = m_Slots[handle.index];
        if (slot.key == key) {
            slot.path = std::move(path);
            return;
        }
        if (!slot.key.empty()) {
            m_ByKey.erase(slot.key);
            slot.key.clear();
        }
        if (!key.empty()) {
            if (const auto it = m_ByKey.find(key); it != m_ByKey.end() && it->second != handle) {
                Unload(it->second);
            }
            m_ByKey[key] = handle;
        }
        slot.key = std::move(key);
        slot.path = std::move(path);
    }

    void SetStamp(Id handle, std::filesystem::file_time_type time) {
        if (Get(handle) == nullptr) {
            return;
        }
        Slot& slot = m_Slots[handle.index];
        slot.stamp = time;
        slot.attempt = time;
    }

    std::size_t Count() const {
        return m_Slots.size() > 1 + m_Free.size() ? m_Slots.size() - 1 - m_Free.size() : 0;
    }

    template <typename Fn>
    void ForEach(Fn&& visit) {
        for (std::uint32_t index = 1; index < m_Slots.size(); ++index) {
            Slot& slot = m_Slots[index];
            if (slot.asset == nullptr) {
                continue;
            }
            visit(Id{index, slot.generation}, *slot.asset, slot.path, slot.stamp, slot.attempt);
        }
    }

private:
    struct Slot {
        std::uint32_t generation = 0;
        std::unique_ptr<T> asset;
        std::string key;
        std::filesystem::path path;
        std::filesystem::file_time_type stamp{};
        std::filesystem::file_time_type attempt{};
    };

    std::vector<Slot> m_Slots;
    std::vector<std::uint32_t> m_Free;
    std::unordered_map<std::string, Id> m_ByKey;
};

}  // namespace

struct ResourceManager::Caches {
    ResourceCache<TextureTag, Texture> textures;
    ResourceCache<ShaderTag, Shader> shaders;
    ResourceCache<SoundTag, Sound> sounds;
    ResourceCache<SpriteTag, SpriteAsset> sprites;
    ResourceCache<MeshTag, Mesh> meshes;
    ResourceCache<FontTag, Font> fonts;
    std::chrono::steady_clock::time_point lastPoll{};
};

std::string ResourceManager::Key(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    if (error) {
        return path.lexically_normal().generic_string();
    }
    return canonical.generic_string();
}

namespace {

std::filesystem::file_time_type LatestWrite(std::initializer_list<std::filesystem::path> paths) {
    std::filesystem::file_time_type latest{};
    bool any = false;
    for (const std::filesystem::path& path : paths) {
        if (path.empty()) {
            continue;
        }
        std::error_code error;
        const auto time = std::filesystem::last_write_time(path, error);
        if (error) {
            continue;
        }
        if (!any || time > latest) {
            latest = time;
            any = true;
        }
    }
    return latest;
}

bool TooFresh(std::filesystem::file_time_type time) {
    using clock = std::filesystem::file_time_type::clock;
    const auto now = clock::now();
    if (time > now) {
        return true;
    }
    return now - time < std::chrono::milliseconds(100);
}

}  // namespace

ResourceManager::ResourceManager()
    : m_Caches(std::make_unique<Caches>()) {}

ResourceManager::~ResourceManager() = default;

TextureHandle ResourceManager::LoadTexture(const std::filesystem::path& path) {
    const std::string key = Key(path);
    if (const TextureHandle existing = m_Caches->textures.Find(key); !existing.IsNull()) {
        return existing;
    }

    const TextureImportSettings settings = LoadAssetMeta(path).value_or(AssetMeta{}).texture;
    std::optional<Texture> loaded = Texture::TryLoad(path, settings);
    if (!loaded) {
        return {};
    }
    const TextureHandle handle = m_Caches->textures.Insert(std::make_unique<Texture>(std::move(*loaded)), key, path);
    m_Caches->textures.SetStamp(handle, LatestWrite({path, MetaPathForAsset(path)}));
    return handle;
}

Texture* ResourceManager::Get(TextureHandle handle) {
    return m_Caches->textures.Get(handle);
}

const Texture* ResourceManager::Get(TextureHandle handle) const {
    return m_Caches->textures.Get(handle);
}

std::optional<std::filesystem::path> ResourceManager::TexturePath(TextureHandle handle) const {
    return m_Caches->textures.PathOf(handle);
}

SpriteHandle ResourceManager::LoadSprite(const std::filesystem::path& path) {
    const std::string key = Key(path);
    if (const SpriteHandle existing = m_Caches->sprites.Find(key); !existing.IsNull()) {
        return existing;
    }

    std::unique_ptr<SpriteAsset> sprite = SpriteAsset::TryLoad(path);
    if (sprite == nullptr) {
        return {};
    }
    const SpriteHandle handle = m_Caches->sprites.Insert(std::move(sprite), key, path);
    std::filesystem::path meta = path;
    meta.replace_extension(".meta");
    m_Caches->sprites.SetStamp(handle, LatestWrite({path, meta}));
    return handle;
}

SpriteHandle ResourceManager::CreateSprite(int frameWidth, int frameHeight) {
    return m_Caches->sprites.Insert(SpriteAsset::CreateBlank(frameWidth, frameHeight), {}, {});
}

void ResourceManager::BindSprite(SpriteHandle handle, const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
    m_Caches->sprites.BindKey(handle, Key(path), path);
    std::filesystem::path meta = path;
    meta.replace_extension(".meta");
    m_Caches->sprites.SetStamp(handle, LatestWrite({path, meta}));
}

SpriteAsset* ResourceManager::Get(SpriteHandle handle) {
    return m_Caches->sprites.Get(handle);
}

const SpriteAsset* ResourceManager::Get(SpriteHandle handle) const {
    return m_Caches->sprites.Get(handle);
}

ShaderHandle ResourceManager::LoadShader(
    const std::filesystem::path& vertexPath,
    const std::filesystem::path& fragmentPath) {
    const std::string key = Key(vertexPath) + "\n" + Key(fragmentPath);
    if (const ShaderHandle existing = m_Caches->shaders.Find(key); !existing.IsNull()) {
        return existing;
    }

    auto shader = std::make_unique<Shader>(vertexPath, fragmentPath);
    if (!shader->IsValid()) {
        return {};
    }
    const ShaderHandle handle = m_Caches->shaders.Insert(std::move(shader), key, vertexPath);
    m_Caches->shaders.SetStamp(handle, LatestWrite({vertexPath, fragmentPath}));
    return handle;
}

Shader* ResourceManager::Get(ShaderHandle handle) {
    return m_Caches->shaders.Get(handle);
}

const Shader* ResourceManager::Get(ShaderHandle handle) const {
    return m_Caches->shaders.Get(handle);
}

SoundHandle ResourceManager::LoadSound(const std::filesystem::path& path) {
    const std::string key = Key(path);
    if (const SoundHandle existing = m_Caches->sounds.Find(key); !existing.IsNull()) {
        return existing;
    }

    std::unique_ptr<Sound> sound = Sound::TryLoad(path);
    if (sound == nullptr) {
        return {};
    }
    const SoundHandle handle = m_Caches->sounds.Insert(std::move(sound), key, path);
    m_Caches->sounds.SetStamp(handle, LatestWrite({path, MetaPathForAsset(path)}));
    return handle;
}

Sound* ResourceManager::Get(SoundHandle handle) {
    return m_Caches->sounds.Get(handle);
}

FontHandle ResourceManager::LoadFont(const std::filesystem::path& path) {
    const std::string key = Key(path);
    if (const FontHandle existing = m_Caches->fonts.Find(key); !existing.IsNull()) {
        return existing;
    }
    std::unique_ptr<Font> font = Font::TryLoad(path);
    if (font == nullptr) {
        return {};
    }
    return m_Caches->fonts.Insert(std::move(font), key, path);
}

Font* ResourceManager::Get(FontHandle handle) {
    return m_Caches->fonts.Get(handle);
}

const Font* ResourceManager::Get(FontHandle handle) const {
    return m_Caches->fonts.Get(handle);
}

void ResourceManager::Unload(FontHandle handle) {
    m_Caches->fonts.Unload(handle);
}

const Sound* ResourceManager::Get(SoundHandle handle) const {
    return m_Caches->sounds.Get(handle);
}

void ResourceManager::Unload(TextureHandle handle) {
    m_Caches->textures.Unload(handle);
}

void ResourceManager::Unload(ShaderHandle handle) {
    m_Caches->shaders.Unload(handle);
}

void ResourceManager::Unload(SoundHandle handle) {
    m_Caches->sounds.Unload(handle);
}

void ResourceManager::Unload(SpriteHandle handle) {
    m_Caches->sprites.Unload(handle);
}

void ResourceManager::AdoptMeshMaps(Mesh& mesh, const MeshData& data, const std::string& key) {
    const auto adopt = [&](MeshMap slot, const std::string& path, const std::optional<MeshImage>& image, const char* suffix) {
        mesh.SetDefaultMap(slot, {});
        if (!path.empty()) {
            mesh.SetDefaultMap(slot, LoadTexture(path));
            return;
        }
        if (!image || image->width <= 0 || image->height <= 0 || image->rgba.empty()) {
            return;
        }
        const std::string imageKey = key + "\n#" + suffix;
        if (const TextureHandle existing = m_Caches->textures.Find(imageKey); !existing.IsNull()) {
            if (Texture* texture = m_Caches->textures.Get(existing)) {
                texture->SetPixels(image->width, image->height, image->rgba.data());
            }
            mesh.SetDefaultMap(slot, existing);
            return;
        }
        Texture created = Texture::Create(image->width, image->height, image->rgba.data());
        const TextureHandle handle = m_Caches->textures.Insert(std::make_unique<Texture>(std::move(created)), imageKey, {});
        mesh.SetDefaultMap(slot, handle);
    };
    adopt(MeshMap::Albedo, data.albedoPath, data.embeddedAlbedo, "albedo");
    adopt(MeshMap::Normal, data.normalPath, data.embeddedNormal, "normal");
    adopt(MeshMap::MetallicRoughness, data.metallicRoughnessPath, data.embeddedMetallicRoughness, "metallicRoughness");
    adopt(MeshMap::Occlusion, data.occlusionPath, data.embeddedOcclusion, "occlusion");
    adopt(MeshMap::Emissive, data.emissivePath, data.embeddedEmissive, "emissive");
}

MeshHandle ResourceManager::LoadMesh(const std::filesystem::path& path) {
    const std::string key = Key(path);
    if (const MeshHandle existing = m_Caches->meshes.Find(key); !existing.IsNull()) {
        return existing;
    }
    const MeshImportSettings settings = LoadAssetMeta(path).value_or(AssetMeta{}).mesh;
    const std::optional<MeshData> loaded = MeshData::TryLoad(path, settings);
    if (!loaded) {
        return {};
    }
    auto mesh = std::make_unique<Mesh>(*loaded);
    if (mesh->IndexCount() == 0) {
        return {};
    }
    Mesh* raw = mesh.get();
    const MeshHandle handle = m_Caches->meshes.Insert(std::move(mesh), key, path);
    if (handle.IsNull()) {
        return {};
    }
    AdoptMeshMaps(*raw, *loaded, key);
    m_Caches->meshes.SetStamp(handle, LatestWrite({path, MetaPathForAsset(path)}));
    return handle;
}

MeshHandle ResourceManager::Primitive(MeshPrimitive kind) {
    const std::string key = std::string("primitive:") + MeshPrimitiveName(kind);
    if (const MeshHandle existing = m_Caches->meshes.Find(key); !existing.IsNull()) {
        return existing;
    }
    const MeshData data = MeshData::Primitive(kind);
    auto mesh = std::make_unique<Mesh>(data);
    return m_Caches->meshes.Insert(std::move(mesh), key, {});
}

Mesh* ResourceManager::Get(MeshHandle handle) {
    return m_Caches->meshes.Get(handle);
}

const Mesh* ResourceManager::Get(MeshHandle handle) const {
    return m_Caches->meshes.Get(handle);
}

void ResourceManager::Unload(MeshHandle handle) {
    m_Caches->meshes.Unload(handle);
}

ResourceManager::ResourceCounts ResourceManager::Counts() const {
    ResourceCounts counts;
    counts.textures = m_Caches->textures.Count();
    counts.sprites = m_Caches->sprites.Count();
    counts.shaders = m_Caches->shaders.Count();
    counts.sounds = m_Caches->sounds.Count();
    counts.meshes = m_Caches->meshes.Count();
    counts.fonts = m_Caches->fonts.Count();
    return counts;
}

std::uint64_t ResourceManager::EstimatedVramBytes() const {
    std::uint64_t total = 0;
    m_Caches->textures.ForEach([&](TextureHandle, Texture& texture, const std::filesystem::path&, auto&, auto&) {
        const std::uint64_t w = static_cast<std::uint64_t>(std::max(0, texture.Width()));
        const std::uint64_t h = static_cast<std::uint64_t>(std::max(0, texture.Height()));
        // RGBA8 + ~33% mipmap chain estimate
        total += (w * h * 4ULL * 4ULL) / 3ULL;
    });
    m_Caches->meshes.ForEach([&](MeshHandle, Mesh& mesh, const std::filesystem::path&, auto&, auto&) {
        total += static_cast<std::uint64_t>(mesh.VertexCount()) * sizeof(MeshVertex);
        total += static_cast<std::uint64_t>(mesh.IndexCount()) * sizeof(std::uint32_t);
    });
    return total;
}

std::vector<SpriteHandle> ResourceManager::ReloadChanged(SpriteHandle skip) {
    using clock = std::chrono::steady_clock;
    const auto now = clock::now();
    if (m_Caches->lastPoll != clock::time_point{} && now - m_Caches->lastPoll < std::chrono::milliseconds(500)) {
        return {};
    }
    m_Caches->lastPoll = now;

    m_Caches->textures.ForEach([&](TextureHandle, Texture& texture, const std::filesystem::path& path, auto& stamp, auto& attempt) {
        if (path.empty()) {
            return;
        }
        const auto newest = LatestWrite({path, MetaPathForAsset(path)});
        if (newest == std::filesystem::file_time_type{} || newest == stamp || newest == attempt || TooFresh(newest)) {
            return;
        }
        const TextureImportSettings settings = LoadAssetMeta(path).value_or(AssetMeta{}).texture;
        if (!texture.ReloadFromFile(path, settings)) {
            attempt = newest;
            return;
        }
        stamp = newest;
        attempt = newest;
        Info("Reloaded texture {}", path.generic_string());
    });

    m_Caches->shaders.ForEach([&](ShaderHandle, Shader& shader, const std::filesystem::path&, auto& stamp, auto& attempt) {
        const std::filesystem::path& vertex = shader.VertexPath();
        const std::filesystem::path& fragment = shader.FragmentPath();
        const auto newest = LatestWrite({vertex, fragment});
        if (newest == std::filesystem::file_time_type{} || newest == stamp || newest == attempt || TooFresh(newest)) {
            return;
        }
        if (!shader.Reload()) {
            attempt = newest;
            return;
        }
        stamp = newest;
        attempt = newest;
        Info("Reloaded shader {} and {}", vertex.generic_string(), fragment.generic_string());
    });

    std::vector<SpriteHandle> sprites;
    m_Caches->sprites.ForEach([&](SpriteHandle handle, SpriteAsset& sprite, const std::filesystem::path&, auto& stamp, auto& attempt) {
        if (!skip.IsNull() && handle == skip) {
            return;
        }
        const std::filesystem::path& image = sprite.Path();
        if (image.empty()) {
            return;
        }
        std::filesystem::path meta = image;
        meta.replace_extension(".meta");
        const auto newest = LatestWrite({image, meta});
        if (newest == std::filesystem::file_time_type{} || newest == stamp || newest == attempt || TooFresh(newest)) {
            return;
        }
        if (!sprite.Reload()) {
            attempt = newest;
            return;
        }
        stamp = newest;
        attempt = newest;
        Info("Reloaded sprite {}", image.generic_string());
        sprites.push_back(handle);
    });

    m_Caches->meshes.ForEach([&](MeshHandle, Mesh& mesh, const std::filesystem::path& path, auto& stamp, auto& attempt) {
        if (path.empty()) {
            return;
        }
        const auto newest = LatestWrite({path, MetaPathForAsset(path)});
        if (newest == std::filesystem::file_time_type{} || newest == stamp || newest == attempt || TooFresh(newest)) {
            return;
        }
        const MeshImportSettings settings = LoadAssetMeta(path).value_or(AssetMeta{}).mesh;
        const std::optional<MeshData> loaded = MeshData::TryLoad(path, settings);
        if (!loaded || !mesh.Upload(*loaded)) {
            attempt = newest;
            return;
        }
        AdoptMeshMaps(mesh, *loaded, Key(path));
        stamp = newest;
        attempt = newest;
        Info("Reloaded mesh {}", path.generic_string());
    });

    m_Caches->sounds.ForEach([&](SoundHandle, Sound& sound, const std::filesystem::path& path, auto& stamp, auto& attempt) {
        if (path.empty()) {
            return;
        }
        const auto newest = LatestWrite({path, MetaPathForAsset(path)});
        if (newest == std::filesystem::file_time_type{} || newest == stamp || newest == attempt || TooFresh(newest)) {
            return;
        }
        if (!sound.ReloadFromFile(path)) {
            attempt = newest;
            return;
        }
        stamp = newest;
        attempt = newest;
        Info("Reloaded sound {}", path.generic_string());
    });
    return sprites;
}

void ResourceManager::ReloadAsset(const std::filesystem::path& path) {
    if (path.empty()) {
        return;
    }
    const std::string key = Key(path);
    if (const TextureHandle handle = m_Caches->textures.Find(key); !handle.IsNull()) {
        if (Texture* tex = m_Caches->textures.Get(handle)) {
            const TextureImportSettings settings = LoadAssetMeta(path).value_or(AssetMeta{}).texture;
            if (tex->ReloadFromFile(path, settings)) {
                m_Caches->textures.SetStamp(handle, LatestWrite({path, MetaPathForAsset(path)}));
                Info("Reloaded texture {}", path.generic_string());
            }
        }
    }
    if (const MeshHandle handle = m_Caches->meshes.Find(key); !handle.IsNull()) {
        if (Mesh* mesh = m_Caches->meshes.Get(handle)) {
            const MeshImportSettings settings = LoadAssetMeta(path).value_or(AssetMeta{}).mesh;
            if (const std::optional<MeshData> loaded = MeshData::TryLoad(path, settings); loaded && mesh->Upload(*loaded)) {
                AdoptMeshMaps(*mesh, *loaded, key);
                m_Caches->meshes.SetStamp(handle, LatestWrite({path, MetaPathForAsset(path)}));
                Info("Reloaded mesh {}", path.generic_string());
            }
        }
    }
    if (const SoundHandle handle = m_Caches->sounds.Find(key); !handle.IsNull()) {
        if (Sound* sound = m_Caches->sounds.Get(handle)) {
            if (sound->ReloadFromFile(path)) {
                m_Caches->sounds.SetStamp(handle, LatestWrite({path, MetaPathForAsset(path)}));
                Info("Reloaded sound {}", path.generic_string());
            }
        }
    }
    if (const SpriteHandle handle = m_Caches->sprites.Find(key); !handle.IsNull()) {
        if (SpriteAsset* sprite = m_Caches->sprites.Get(handle)) {
            if (sprite->Reload()) {
                std::filesystem::path legacyMeta = path;
                legacyMeta.replace_extension(".meta");
                m_Caches->sprites.SetStamp(handle, LatestWrite({path, legacyMeta, MetaPathForAsset(path)}));
                Info("Reloaded sprite {}", path.generic_string());
            }
        }
    }
}

}  // namespace hyko

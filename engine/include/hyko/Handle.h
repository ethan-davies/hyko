#pragma once

#include <cstdint>

namespace hyko {

// Index plus generation. Index 0 is null. A stale handle keeps its index and
// fails ResourceManager::Get after the slot is unloaded and reused.
template <typename Tag>
struct Handle {
    std::uint32_t index = 0;
    std::uint32_t generation = 0;

    constexpr bool IsNull() const { return index == 0; }

    friend constexpr bool operator==(Handle, Handle) = default;
};

struct TextureTag;
struct ShaderTag;
struct SoundTag;
struct SpriteTag;
struct MeshTag;
struct FontTag;

using TextureHandle = Handle<TextureTag>;
using ShaderHandle = Handle<ShaderTag>;
using SoundHandle = Handle<SoundTag>;
using SpriteHandle = Handle<SpriteTag>;
using MeshHandle = Handle<MeshTag>;
using FontHandle = Handle<FontTag>;

}  // namespace hyko

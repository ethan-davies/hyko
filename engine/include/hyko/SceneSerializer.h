#pragma once

#include "hyko/Scene.h"

#include <glm/vec4.hpp>

#include <filesystem>
#include <functional>
#include <string_view>

namespace hyko {

// The engine stores asset paths on the components. The editor resolves those
// paths to handles while a scene is loading.
struct SceneAssetLookup {
    std::function<SpriteHandle(std::string_view)> spriteFromId;
    std::function<MeshHandle(std::string_view)> meshFromId;
    std::function<TextureHandle(std::string_view)> textureFromId;
    std::function<std::filesystem::path(std::string_view)> pathFromId;
    std::function<ShaderHandle(std::string_view vertex, std::string_view fragment)> shaderFromPaths;
    std::function<SoundHandle(std::string_view)> soundFromId;
    std::function<FontHandle(std::string_view)> fontFromId;
    // Optional: converts a legacy relative path or asset id into a canonical GUID on save.
    std::function<std::string(std::string_view)> serializeId;
};

// Writes a versioned .hyko file. Refreshes prefab overrides before writing.
// False when the file cannot be written.
bool SaveScene(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec4& clearColor);

// Replaces `scene` only after the file parses. False leaves it unchanged.
bool LoadScene(
    Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    glm::vec4& clearColor);

}  // namespace hyko

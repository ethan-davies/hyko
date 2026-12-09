#pragma once

#include "hyko/Scene.h"

#include <glm/vec4.hpp>

#include <filesystem>
#include <functional>
#include <string_view>

namespace hyko {

// The engine stores sprite paths on the components. The editor resolves those
// paths to sprite handles while a scene is loading.
struct SceneAssetLookup {
    std::function<SpriteHandle(std::string_view)> spriteFromId;
};

// Writes a versioned .hyko file. False when the file cannot be written.
bool SaveScene(
    const Scene& scene,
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

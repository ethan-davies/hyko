#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyko {

// Files a scene pulls in, plus shader pairs named together on one material.
struct SceneDependencies {
    std::vector<std::filesystem::path> files;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> shaders;
};

// `resolve` turns an asset id from JSON into a file. Missing ids are skipped.
SceneDependencies CollectSceneDependencies(
    const std::filesystem::path& entryFile,
    const std::function<std::filesystem::path(std::string_view id)>& resolve);

// Project-relative paths of every scene plus the assets those scenes name.
// Does not upload GPU resources.
std::vector<std::string> CollectReferencedAssets(const std::filesystem::path& projectRoot);

}  // namespace hyko

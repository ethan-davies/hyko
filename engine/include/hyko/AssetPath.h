#pragma once

#include <filesystem>
#include <string_view>

namespace hyko {

// Directory containing the running executable, or empty on failure.
std::filesystem::path ExecutableDir();

// Overrides the root directory used by AssetPath(). Pass an empty path to clear.
void SetAssetRoot(const std::filesystem::path& root);

// Resolves a built-in engine asset path:
// 1. Explicit SetAssetRoot() if set.
// 2. <exe_dir>/engine_assets/<relative> when bundled alongside the executable.
// 3. Compile-time HYKO_ASSET_DIR/<relative> fallback for development builds.
std::filesystem::path AssetPath(std::string_view relative);

}  // namespace hyko

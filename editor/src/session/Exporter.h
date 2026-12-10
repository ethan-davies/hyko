#pragma once

#include "session/Project.h"

#include <filesystem>
#include <functional>
#include <string>

struct ExportOptions {
    std::string appName;
    std::string windowTitle;
    int windowWidth = 1280;
    int windowHeight = 720;
    std::filesystem::path startScene;
    std::filesystem::path outputParent;
    // When set, copy only assets named by scenes, plus `includeDirectories`.
    bool pruneAssets = true;
    // When set, write assets and scenes into game.pak instead of loose folders.
    bool packAssets = false;
    // Newline-separated folders relative to assets/. Copied whole.
    std::string includeDirectories;
};

struct ExportResult {
    bool ok = false;
    std::filesystem::path outputDir;
    std::string error;
};

using ExportProgressCallback = std::function<void(float progress, const std::string& status)>;

// Packages `project` into `options.outputParent / options.appName` as a standalone runnable folder.
ExportResult ExportGameProject(
    const Project& project,
    const ExportOptions& options,
    const ExportProgressCallback& onProgress = {});

// Opens a directory in the OS file manager (Explorer, Finder, xdg-open).
void OpenFolderInFileManager(const std::filesystem::path& folder);

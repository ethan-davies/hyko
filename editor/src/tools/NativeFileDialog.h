#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hyko {

struct FileFilter {
    std::string label;
    std::string pattern;
};

std::optional<std::filesystem::path> OpenNativeFile(
    std::vector<FileFilter> filters,
    const std::filesystem::path& startDirectory);

std::optional<std::filesystem::path> SaveNativeFile(
    std::vector<FileFilter> filters,
    const std::filesystem::path& startDirectory,
    const std::string& defaultName);

// Returns a directory the user picked. Cancelled dialogs return nullopt.
std::optional<std::filesystem::path> PickNativeFolder(const std::filesystem::path& startDirectory);

// Parent for native dialogs. On Windows this is the main HWND. Null uses the foreground window.
void SetNativeDialogOwner(void* owner);

void RevealNativePath(const std::filesystem::path& path);

// Opens a file or folder with the application the operating system associates with it.
void OpenNativePath(const std::filesystem::path& path);

}  // namespace hyko

#pragma once

#include <filesystem>
#include <string_view>

namespace hyko {

enum class UserDataPlatform {
    Windows,
    MacOS,
    Linux,
};

// Environment values used to build a user-data path. Null or empty means unset.
struct UserDataEnv {
    const char* appData = nullptr;
    const char* home = nullptr;
    const char* xdgDataHome = nullptr;
};

// Windows: %APPDATA%/Hyko/<app>/
// macOS: ~/Library/Application Support/Hyko/<app>/
// Linux: $XDG_DATA_HOME/Hyko/<app>/, or ~/.local/share/Hyko/<app>/
// Empty when the home or data directory is missing, or the app name is empty.
// Slashes in the app name are removed so it stays a single path component.
std::filesystem::path UserDataDirectoryFor(std::string_view appName, UserDataPlatform platform, const UserDataEnv& env);

// Same paths, using the current process environment and the host platform.
std::filesystem::path UserDataDirectory(std::string_view appName);

}  // namespace hyko

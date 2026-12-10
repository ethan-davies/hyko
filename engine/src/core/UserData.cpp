#include "hyko/UserData.h"

#include <cstdlib>

namespace hyko {
namespace {

bool Present(const char* value) {
    return value != nullptr && value[0] != '\0';
}

std::string SanitizeAppName(std::string_view appName) {
    std::string out;
    out.reserve(appName.size());
    for (const char character : appName) {
        if (character == '/' || character == '\\') {
            continue;
        }
        out.push_back(character);
    }
    if (out.empty() || out == "." || out == "..") {
        return {};
    }
    return out;
}

}  // namespace

std::filesystem::path UserDataDirectoryFor(std::string_view appName, UserDataPlatform platform, const UserDataEnv& env) {
    const std::string app = SanitizeAppName(appName);
    if (app.empty()) {
        return {};
    }

    if (platform == UserDataPlatform::Windows) {
        if (!Present(env.appData)) {
            return {};
        }
        return std::filesystem::path(env.appData) / "Hyko" / app;
    }

    if (platform == UserDataPlatform::MacOS) {
        if (!Present(env.home)) {
            return {};
        }
        return std::filesystem::path(env.home) / "Library" / "Application Support" / "Hyko" / app;
    }

    if (Present(env.xdgDataHome)) {
        return std::filesystem::path(env.xdgDataHome) / "Hyko" / app;
    }
    if (!Present(env.home)) {
        return {};
    }
    return std::filesystem::path(env.home) / ".local" / "share" / "Hyko" / app;
}

std::filesystem::path UserDataDirectory(std::string_view appName) {
    UserDataEnv env;
    env.appData = std::getenv("APPDATA");
    env.home = std::getenv("HOME");
    env.xdgDataHome = std::getenv("XDG_DATA_HOME");
#if defined(_WIN32)
    constexpr UserDataPlatform platform = UserDataPlatform::Windows;
#elif defined(__APPLE__)
    constexpr UserDataPlatform platform = UserDataPlatform::MacOS;
#else
    constexpr UserDataPlatform platform = UserDataPlatform::Linux;
#endif
    return UserDataDirectoryFor(appName, platform, env);
}

}  // namespace hyko

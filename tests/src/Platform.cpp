#include "hyko/UserData.h"

#include <filesystem>
#include <iostream>
#include <string>

namespace {

int g_Failures = 0;

void Expect(bool condition, const char* expression) {
    if (condition) {
        return;
    }
    std::cerr << "FAIL " << expression << '\n';
    ++g_Failures;
}

#define CHECK(condition) Expect(static_cast<bool>(condition), #condition)

std::string Generic(const std::filesystem::path& path) {
    return path.generic_string();
}

void CheckUserData() {
    hyko::UserDataEnv env;
    env.appData = "C:/Users/me/AppData/Roaming";
    env.home = "/home/me";
    env.xdgDataHome = "/home/me/data";

    const std::filesystem::path windows =
        hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Windows, env);
    CHECK(Generic(windows) == "C:/Users/me/AppData/Roaming/Hyko/Demo");

    const std::filesystem::path mac = hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::MacOS, env);
    CHECK(Generic(mac) == "/home/me/Library/Application Support/Hyko/Demo");

    const std::filesystem::path linuxXdg = hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Linux, env);
    CHECK(Generic(linuxXdg) == "/home/me/data/Hyko/Demo");

    env.xdgDataHome = nullptr;
    const std::filesystem::path linuxHome = hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Linux, env);
    CHECK(Generic(linuxHome) == "/home/me/.local/share/Hyko/Demo");

    env.xdgDataHome = "";
    const std::filesystem::path linuxEmptyXdg = hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Linux, env);
    CHECK(Generic(linuxEmptyXdg) == "/home/me/.local/share/Hyko/Demo");

    env.home = nullptr;
    CHECK(hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Linux, env).empty());
    CHECK(hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::MacOS, env).empty());

    env.appData = nullptr;
    CHECK(hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Windows, env).empty());
    env.appData = "";
    CHECK(hyko::UserDataDirectoryFor("Demo", hyko::UserDataPlatform::Windows, env).empty());

    env.appData = "C:/Users/me/AppData/Roaming";
    const std::filesystem::path stripped =
        hyko::UserDataDirectoryFor("foo/bar\\baz", hyko::UserDataPlatform::Windows, env);
    CHECK(Generic(stripped) == "C:/Users/me/AppData/Roaming/Hyko/foobarbaz");

    const std::filesystem::path dotted =
        hyko::UserDataDirectoryFor("Quest/../Other", hyko::UserDataPlatform::Windows, env);
    CHECK(Generic(dotted) == "C:/Users/me/AppData/Roaming/Hyko/Quest..Other");

    CHECK(hyko::UserDataDirectoryFor("..", hyko::UserDataPlatform::Windows, env).empty());
    CHECK(hyko::UserDataDirectoryFor(".", hyko::UserDataPlatform::Windows, env).empty());
    CHECK(hyko::UserDataDirectoryFor("", hyko::UserDataPlatform::Linux, env).empty());
    CHECK(hyko::UserDataDirectoryFor("///", hyko::UserDataPlatform::MacOS, env).empty());
}

}  // namespace

int main() {
    CheckUserData();
    if (g_Failures != 0) {
        std::cerr << g_Failures << " failure(s)\n";
        return 1;
    }
    std::cout << "platform ok\n";
    return 0;
}

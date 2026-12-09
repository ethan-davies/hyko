#include "hyko/AssetPath.h"

#include <mutex>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace hyko {

namespace {

std::mutex g_AssetRootMutex;
std::filesystem::path g_AssetRoot;

}  // namespace

std::filesystem::path ExecutableDir() {
#if defined(_WIN32)
    std::wstring buffer(260, L'\0');
    while (true) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return {};
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path();
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    if (size == 0) {
        return {};
    }
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return {};
    }
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(buffer.c_str(), error);
    return (error ? std::filesystem::path(buffer.c_str()) : canonical).parent_path();
#else
    std::error_code error;
    const std::filesystem::path exe = std::filesystem::read_symlink("/proc/self/exe", error);
    if (error || exe.empty()) {
        return {};
    }
    return exe.parent_path();
#endif
}

void SetAssetRoot(const std::filesystem::path& root) {
    std::lock_guard lock(g_AssetRootMutex);
    g_AssetRoot = root;
}

std::filesystem::path AssetPath(std::string_view relative) {
    const std::filesystem::path rel(relative);
    {
        std::lock_guard lock(g_AssetRootMutex);
        if (!g_AssetRoot.empty()) {
            return g_AssetRoot / rel;
        }
    }

    const std::filesystem::path exeDir = ExecutableDir();
    if (!exeDir.empty()) {
        std::error_code error;
        const std::filesystem::path bundled = exeDir / "engine_assets";
        if (std::filesystem::is_directory(bundled, error) && !error) {
            return bundled / rel;
        }
    }

    return std::filesystem::path(HYKO_ASSET_DIR) / rel;
}

}  // namespace hyko

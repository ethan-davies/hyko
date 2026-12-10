#pragma once

#include <cctype>
#include <filesystem>
#include <string>

inline constexpr const char* kAssetPayload = "HYKO_ASSET_PATH";
inline constexpr const char* kPrefabPayload = "HYKO_PREFAB_PATH";
inline constexpr const char* kScriptPayload = "HYKO_SCRIPT_PATH";

inline std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

inline bool IsSpritePath(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".png" || extension == ".sprite";
}

inline bool IsImagePath(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".bmp" ||
        extension == ".hdr";
}

inline std::string LowerCopy(std::string text) {
    for (char& character : text) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return text;
}

inline bool PathEscapes(const std::filesystem::path& relative) {
    for (const std::filesystem::path& part : relative) {
        if (part == "..") {
            return true;
        }
    }
    return false;
}

inline bool IsPrefabPath(const std::filesystem::path& path) {
    return LowerExtension(path) == ".prefab";
}

inline bool IsScenePath(const std::filesystem::path& path) {
    return LowerExtension(path) == ".hyko";
}

inline bool IsModelPath(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".gltf" || extension == ".glb";
}

inline bool IsScriptSource(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    if (extension == ".cpp" || extension == ".h" || extension == ".hpp" || extension == ".cxx" || extension == ".cc" || extension == ".c") {
        return true;
    }
    return LowerCopy(path.filename().string()) == "cmakelists.txt";
}

inline bool IsShaderPath(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".vert" || extension == ".frag";
}

inline bool IsSoundPath(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".wav" || extension == ".ogg" || extension == ".mp3" || extension == ".flac";
}

inline std::string DisplayPath(const std::filesystem::path& path) {
    return path.generic_string();
}

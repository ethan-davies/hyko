#include "hyko/AssetRefs.h"

#include "hyko/AssetDatabase.h"

#include <cgltf.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <unordered_set>

namespace hyko {
namespace {

using json = nlohmann::json;

bool IsPathKey(std::string_view key) {
    static constexpr std::string_view kKeys[] = {
        "sprite",
        "normalMap",
        "shaderVertex",
        "shaderFragment",
        "texture",
        "mesh",
        "albedoTexture",
        "normalTexture",
        "metallicRoughnessTexture",
        "aoTexture",
        "emissiveTexture",
        "hdri",
        "sound",
        "font",
        "lut",
        "prefab",
        "path",
    };
    return std::find(std::begin(kKeys), std::end(kKeys), key) != std::end(kKeys);
}

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

void AddSidecars(
    const std::filesystem::path& file,
    std::vector<std::filesystem::path>& files,
    std::unordered_set<std::string>& seen) {
    auto add = [&](const std::filesystem::path& extra) {
        std::error_code error;
        if (extra.empty() || !std::filesystem::is_regular_file(extra, error) || error) {
            return;
        }
        const std::string key = extra.lexically_normal().generic_string();
        if (!seen.insert(key).second) {
            return;
        }
        files.push_back(extra);
    };

    const std::string extension = LowerExtension(file);
    if (extension == ".sprite") {
        std::ifstream in(file);
        if (!in) {
            return;
        }
        try {
            const json doc = json::parse(in);
            if (doc.is_object() && doc.contains("image") && doc.at("image").is_string()) {
                const std::filesystem::path image = file.parent_path() / doc.at("image").get<std::string>();
                add(image);
                std::filesystem::path meta = image;
                meta.replace_extension(".meta");
                add(meta);
            }
        } catch (const json::exception&) {
        }
        return;
    }

    std::filesystem::path meta = file;
    meta.replace_extension(".meta");
    add(meta);
    add(MetaPathForAsset(file));

    if (extension != ".gltf" && extension != ".glb") {
        return;
    }
    cgltf_options options{};
    cgltf_data* data = nullptr;
    const std::string native = file.string();
    if (cgltf_parse_file(&options, native.c_str(), &data) != cgltf_result_success || data == nullptr) {
        return;
    }
    const std::filesystem::path directory = file.parent_path();
    auto addUri = [&](const char* uri) {
        if (uri == nullptr || uri[0] == '\0' || std::strncmp(uri, "data:", 5) == 0) {
            return;
        }
        std::string text = uri;
        cgltf_decode_uri(text.data());
        text.resize(std::strlen(text.c_str()));
        const std::filesystem::path relative(text);
        add(relative.is_absolute() ? relative : directory / relative);
    };
    for (cgltf_size index = 0; index < data->buffers_count; ++index) {
        addUri(data->buffers[index].uri);
    }
    for (cgltf_size index = 0; index < data->images_count; ++index) {
        addUri(data->images[index].uri);
    }
    cgltf_free(data);
}

void WalkJson(
    const json& node,
    const std::function<std::filesystem::path(std::string_view)>& resolve,
    std::vector<std::filesystem::path>& files,
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& shaders,
    std::unordered_set<std::string>& seen,
    std::vector<std::filesystem::path>& pending) {
    if (node.is_array()) {
        for (const json& child : node) {
            WalkJson(child, resolve, files, shaders, seen, pending);
        }
        return;
    }
    if (!node.is_object()) {
        return;
    }
    if (node.contains("shaderVertex") && node.at("shaderVertex").is_string() && node.contains("shaderFragment") &&
        node.at("shaderFragment").is_string()) {
        const auto vertex = resolve(node.at("shaderVertex").get<std::string>());
        const auto fragment = resolve(node.at("shaderFragment").get<std::string>());
        if (!vertex.empty() && !fragment.empty()) {
            shaders.emplace_back(vertex, fragment);
        }
    }
    for (auto it = node.begin(); it != node.end(); ++it) {
        if (it.value().is_string() && IsPathKey(it.key())) {
            const std::string id = it.value().get<std::string>();
            if (!id.empty() && resolve) {
                const std::filesystem::path file = resolve(id);
                std::error_code error;
                if (!file.empty() && std::filesystem::is_regular_file(file, error) && !error) {
                    const std::string key = file.lexically_normal().generic_string();
                    if (seen.insert(key).second) {
                        files.push_back(file);
                        AddSidecars(file, files, seen);
                        const std::string extension = LowerExtension(file);
                        if (extension == ".prefab" || extension == ".hyko") {
                            pending.push_back(file);
                        }
                    }
                }
            }
        }
        WalkJson(it.value(), resolve, files, shaders, seen, pending);
    }
}

SceneDependencies ScanFile(
    const std::filesystem::path& entryFile,
    const std::function<std::filesystem::path(std::string_view)>& resolve,
    std::unordered_set<std::string>& seen) {
    SceneDependencies result;
    std::vector<std::filesystem::path> pending;
    std::error_code error;
    if (std::filesystem::is_regular_file(entryFile, error) && !error) {
        const std::string key = entryFile.lexically_normal().generic_string();
        if (seen.insert(key).second) {
            result.files.push_back(entryFile);
        }
        pending.push_back(entryFile);
    }
    while (!pending.empty()) {
        const std::filesystem::path file = pending.back();
        pending.pop_back();
        std::ifstream in(file);
        if (!in) {
            continue;
        }
        json doc;
        try {
            doc = json::parse(in);
        } catch (const json::exception&) {
            continue;
        }
        std::vector<std::filesystem::path> found;
        std::vector<std::pair<std::filesystem::path, std::filesystem::path>> shaders;
        std::vector<std::filesystem::path> more;
        WalkJson(doc, resolve, found, shaders, seen, more);
        result.files.insert(result.files.end(), found.begin(), found.end());
        result.shaders.insert(result.shaders.end(), shaders.begin(), shaders.end());
        pending.insert(pending.end(), more.begin(), more.end());
    }
    return result;
}

std::filesystem::path ResolveInProject(const std::filesystem::path& root, std::string_view id) {
    if (id.empty()) {
        return {};
    }
    const std::filesystem::path file{std::string(id)};
    if (file.is_absolute()) {
        return file;
    }
    std::error_code error;
    const std::filesystem::path inAssets = root / "assets" / file;
    if (std::filesystem::is_regular_file(inAssets, error) && !error) {
        return inAssets;
    }
    error.clear();
    const std::filesystem::path inRoot = root / file;
    if (std::filesystem::is_regular_file(inRoot, error) && !error) {
        return inRoot;
    }
    return {};
}

void CollectScenes(const std::filesystem::path& directory, bool recursive, std::vector<std::filesystem::path>& out) {
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error) || error) {
        return;
    }
    if (!recursive) {
        for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
            if (it->is_regular_file() && it->path().extension() == ".hyko") {
                out.push_back(it->path());
            }
        }
        return;
    }
    for (std::filesystem::recursive_directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file() && it->path().extension() == ".hyko") {
            out.push_back(it->path());
        }
    }
}

}  // namespace

SceneDependencies CollectSceneDependencies(
    const std::filesystem::path& entryFile,
    const std::function<std::filesystem::path(std::string_view id)>& resolve) {
    std::unordered_set<std::string> seen;
    return ScanFile(entryFile, resolve, seen);
}

std::vector<std::string> CollectReferencedAssets(const std::filesystem::path& projectRoot) {
    std::vector<std::filesystem::path> scenes;
    CollectScenes(projectRoot, false, scenes);
    CollectScenes(projectRoot / "scenes", true, scenes);

    AssetDatabase db;
    db.Scan(projectRoot, false);

    std::unordered_set<std::string> seen;
    std::unordered_set<std::string> relative;
    const auto resolve = [&](std::string_view id) {
        if (IsValidGuid(id)) {
            const std::filesystem::path resolved = db.Resolve(id);
            if (!resolved.empty()) {
                return resolved;
            }
        }
        return ResolveInProject(projectRoot, id);
    };
    for (const std::filesystem::path& scene : scenes) {
        const SceneDependencies deps = ScanFile(scene, resolve, seen);
        for (const std::filesystem::path& file : deps.files) {
            std::error_code error;
            const std::filesystem::path rel = std::filesystem::relative(file, projectRoot, error);
            if (!error && !rel.empty()) {
                relative.insert(rel.generic_string());
            }
        }
        for (const auto& shader : deps.shaders) {
            for (const std::filesystem::path& file : {shader.first, shader.second}) {
                std::error_code error;
                const std::filesystem::path rel = std::filesystem::relative(file, projectRoot, error);
                if (!error && !rel.empty() && rel.generic_string().find("..") == std::string::npos) {
                    relative.insert(rel.generic_string());
                }
            }
        }
    }
    std::vector<std::string> out(relative.begin(), relative.end());
    std::sort(out.begin(), out.end());
    return out;
}

}  // namespace hyko

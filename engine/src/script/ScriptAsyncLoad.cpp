#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/AssetPack.h"
#include "hyko/AssetRefs.h"
#include "hyko/Font.h"
#include "hyko/Mesh.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"
#include "hyko/Texture.h"

#include <algorithm>
#include <cctype>

namespace hyko {
namespace {

std::string LowerExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().string();
    for (char& character : extension) {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return extension;
}

AsyncSceneLoad::Kind KindFor(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    if (extension == ".sprite") {
        return AsyncSceneLoad::Kind::Sprite;
    }
    if (extension == ".gltf" || extension == ".glb") {
        return AsyncSceneLoad::Kind::Mesh;
    }
    if (extension == ".wav" || extension == ".ogg" || extension == ".mp3" || extension == ".flac") {
        return AsyncSceneLoad::Kind::Sound;
    }
    if (extension == ".ttf" || extension == ".otf") {
        return AsyncSceneLoad::Kind::Font;
    }
    return AsyncSceneLoad::Kind::Texture;
}

bool IsWarmable(const std::filesystem::path& path) {
    const std::string extension = LowerExtension(path);
    return extension == ".sprite" || extension == ".gltf" || extension == ".glb" || extension == ".wav" ||
        extension == ".ogg" || extension == ".mp3" || extension == ".flac" || extension == ".ttf" || extension == ".otf" ||
        extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga" || extension == ".bmp" ||
        extension == ".psd";
}

void ReadDependencies(AsyncSceneLoad& job) {
    if (!job.resolve) {
        return;
    }
    const SceneDependencies deps = CollectSceneDependencies(job.scenePath, job.resolve);
    const std::size_t total = std::max<std::size_t>(deps.files.size(), 1);
    std::size_t done = 0;
    for (const std::filesystem::path& file : deps.files) {
        if (job.cancel) {
            return;
        }
        std::vector<std::uint8_t> bytes;
        if (ReadFileBytes(file, bytes)) {
            PreloadFileBytes(file.generic_string(), bytes);
        }
        if (IsWarmable(file)) {
            AsyncSceneLoad::Item item;
            item.kind = KindFor(file);
            item.path = file;
            std::lock_guard lock(job.mutex);
            job.warm.push_back(std::move(item));
        }
        ++done;
        std::lock_guard lock(job.mutex);
        job.progress = 0.7f * static_cast<float>(done) / static_cast<float>(total);
        job.status = "Reading " + file.filename().string();
    }
    for (const auto& shader : deps.shaders) {
        std::vector<std::uint8_t> vertex;
        std::vector<std::uint8_t> fragment;
        if (ReadFileBytes(shader.first, vertex)) {
            PreloadFileBytes(shader.first.generic_string(), std::move(vertex));
        }
        if (ReadFileBytes(shader.second, fragment)) {
            PreloadFileBytes(shader.second.generic_string(), std::move(fragment));
        }
        AsyncSceneLoad::Item item;
        item.kind = AsyncSceneLoad::Kind::Shader;
        item.path = shader.first;
        item.fragment = shader.second;
        std::lock_guard lock(job.mutex);
        job.warm.push_back(std::move(item));
    }
}

}  // namespace

ScriptRuntime::Impl::~Impl() {
    if (asyncLoad != nullptr) {
        asyncLoad->cancel = true;
        if (asyncLoad->worker.joinable()) {
            asyncLoad->worker.join();
        }
    }
}

int ScriptRuntime::Impl::LoadSceneAsync(const char* id) {
    if (!playing || services.scene == nullptr || services.resolve == nullptr || id == nullptr || id[0] == '\0') {
        return 0;
    }
    if (asyncLoad != nullptr && (asyncLoad->running || asyncLoad->warmed < asyncLoad->warm.size())) {
        std::lock_guard lock(asyncLoad->mutex);
        asyncLoad->nextId = id;
        asyncLoad->restart = true;
        asyncLoad->cancel = true;
        return 1;
    }
    if (asyncLoad != nullptr && asyncLoad->worker.joinable()) {
        asyncLoad->worker.join();
    }
    auto job = std::make_unique<AsyncSceneLoad>();
    job->id = id;
    job->scenePath = services.resolve(id);
    job->resolve = services.resolve;
    job->running = true;
    asyncProgress = 0.0f;
    job->status = "Reading scene";
    job->progress = 0.0f;
    AsyncSceneLoad* raw = job.get();
    raw->worker = std::thread([raw]() {
        ReadDependencies(*raw);
        std::lock_guard lock(raw->mutex);
        if (!raw->cancel) {
            raw->progress = 0.7f;
            raw->status = "Loading assets";
            raw->failed = false;
        } else {
            raw->failed = true;
        }
        raw->running = false;
    });
    asyncLoad = std::move(job);
    return 1;
}

void ScriptRuntime::Impl::NotifySceneLoad(float progress, const std::string& status) {
    asyncStatus = status;
    asyncProgress = progress;
    for (LiveInstance& instance : instances) {
        if (instance.object == nullptr || instance.record == nullptr || instance.record->onSceneLoadProgress == nullptr) {
            continue;
        }
        instance.record->onSceneLoadProgress(instance.object, &host, instance.entity, progress, asyncStatus.c_str());
    }
}

void ScriptRuntime::Impl::WarmAsyncAsset(const AsyncSceneLoad::Item& item) {
    if (services.resources == nullptr) {
        return;
    }
    switch (item.kind) {
    case AsyncSceneLoad::Kind::Texture:
        services.resources->LoadTexture(item.path);
        break;
    case AsyncSceneLoad::Kind::Sprite:
        services.resources->LoadSprite(item.path);
        break;
    case AsyncSceneLoad::Kind::Mesh:
        services.resources->LoadMesh(item.path);
        break;
    case AsyncSceneLoad::Kind::Sound:
        services.resources->LoadSound(item.path);
        break;
    case AsyncSceneLoad::Kind::Font:
        services.resources->LoadFont(item.path);
        break;
    case AsyncSceneLoad::Kind::Shader:
        services.resources->LoadShader(item.path, item.fragment);
        break;
    }
}

bool ScriptRuntime::Impl::PumpAsyncSceneLoad(glm::vec4& clearColor) {
    if (!playing || asyncLoad == nullptr) {
        return false;
    }
    AsyncSceneLoad& job = *asyncLoad;
    if (job.running) {
        float progress = 0.0f;
        std::string status;
        {
            std::lock_guard lock(job.mutex);
            progress = job.progress;
            status = job.status;
        }
        NotifySceneLoad( progress, status);
        return false;
    }
    if (job.worker.joinable()) {
        job.worker.join();
    }
    if (job.restart) {
        const std::string next = job.nextId;
        asyncLoad.reset();
        ClearPreloadFiles();
        LoadSceneAsync(next.c_str());
        return false;
    }
    if (job.failed || job.scenePath.empty()) {
        NotifySceneLoad( 0.0f, "Load failed");
        ClearPreloadFiles();
        asyncLoad.reset();
        return false;
    }

    constexpr int kBudget = 2;
    int loaded = 0;
    while (job.warmed < job.warm.size() && loaded < kBudget) {
        WarmAsyncAsset(job.warm[job.warmed]);
        ++job.warmed;
        ++loaded;
    }
    if (job.warmed < job.warm.size()) {
        const float span = job.warm.empty() ? 1.0f : static_cast<float>(job.warmed) / static_cast<float>(job.warm.size());
        const float progress = 0.7f + 0.25f * span;
        job.progress = progress;
        NotifySceneLoad( progress, "Loading assets");
        return false;
    }

    const bool swapped = InstallIncoming(job.scenePath, MakeLookup(true), clearColor);
    ClearPreloadFiles();
    NotifySceneLoad( swapped ? 1.0f : 0.0f, swapped ? "Ready" : "Load failed");
    asyncLoad.reset();
    return swapped;
}

float ScriptRuntime::Impl::SceneLoadProgress() const {
    if (asyncLoad == nullptr) {
        return asyncProgress;
    }
    std::lock_guard lock(asyncLoad->mutex);
    return asyncLoad->progress;
}

const char* ScriptRuntime::Impl::SceneLoadStatus() const {
    return asyncStatus.c_str();
}

}  // namespace hyko

#include "hyko/ScriptRuntime.h"

#include "script/ScriptRuntimeImpl.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/Log.h"
#include "hyko/SceneSerializer.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Progress.h"
#include "hyko/ResourceManager.h"
#include "hyko/Sound.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cstring>
#include <unordered_set>
#include <utility>

namespace hyko {
void ScriptRuntime::Impl::RebuildNames() {
    names.clear();
    names.reserve(behaviors.size());
    for (const std::unique_ptr<BehaviorRecord>& record : behaviors) {
        names.push_back(record->name);
    }
    dataAssetNames.clear();
    dataAssetNames.reserve(dataAssets.size());
    for (const std::unique_ptr<DataAssetRecord>& record : dataAssets) {
        dataAssetNames.push_back(record->name);
    }
}

const BehaviorRecord* ScriptRuntime::Impl::FindRecord(std::string_view name) const {
    for (const std::unique_ptr<BehaviorRecord>& record : behaviors) {
        if (record->name == name) {
            return record.get();
        }
    }
    return nullptr;
}

const DataAssetRecord* ScriptRuntime::Impl::FindDataAssetRecord(std::string_view name) const {
    for (const std::unique_ptr<DataAssetRecord>& record : dataAssets) {
        if (record->name == name) {
            return record.get();
        }
    }
    return nullptr;
}

void ScriptRuntime::Impl::AddRecord(const HykoBehaviorDesc& desc, bool fromLibrary) {
    std::unique_ptr<BehaviorRecord> record = MakeRecord(desc, fromLibrary);
    if (record == nullptr) {
        return;
    }
    const std::string name = record->name;
    DestroyNamed(name);
    std::erase_if(behaviors, [&](const std::unique_ptr<BehaviorRecord>& existing) { return existing->name == name; });
    missing.erase(name);
    behaviors.push_back(std::move(record));
    RebuildNames();
}

void ScriptRuntime::Impl::AddDataAssetRecord(const HykoDataAssetDesc& desc, bool fromLibrary) {
    std::unique_ptr<DataAssetRecord> record = MakeDataAssetRecord(desc, fromLibrary);
    if (record == nullptr) {
        return;
    }
    const std::string name = record->name;
    std::erase_if(dataAssets, [&](const std::unique_ptr<DataAssetRecord>& existing) { return existing->name == name; });
    dataAssets.push_back(std::move(record));
    RebuildNames();
}

void ScriptRuntime::Impl::EraseLibraryRecords() {
    std::erase_if(behaviors, [](const std::unique_ptr<BehaviorRecord>& record) { return record->fromLibrary; });
    std::erase_if(dataAssets, [](const std::unique_ptr<DataAssetRecord>& record) { return record->fromLibrary; });
    RebuildNames();
}

std::filesystem::path ScriptRuntime::Impl::StageLibrary(const std::filesystem::path& source) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(source, error) || error) {
        Error("Script library {} was not found", source.generic_string());
        return {};
    }
    const std::filesystem::path directory = source.parent_path() / "hot";
    std::filesystem::create_directories(directory, error);
    if (error) {
        Error("Could not create {}: {}", directory.generic_string(), error.message());
        return {};
    }
    ++stage;
    const std::filesystem::path dest = directory / ("game_" + std::to_string(stage) + source.extension().string());
    std::filesystem::copy_file(source, dest, std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        Error("Could not copy {}: {}", source.generic_string(), error.message());
        return {};
    }
    return dest;
}

void ScriptRuntime::Impl::DeleteStale(const std::filesystem::path& keep) const {
    const std::filesystem::path directory = keep.parent_path();
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        if (it->is_regular_file(error) && it->path() != keep) {
            std::filesystem::remove(it->path(), error);
        }
    }
}

void ScriptRuntime::Impl::CloseLibrary() {
    if (module != nullptr) {
        CloseModule(module);
        module = nullptr;
    }
    modulePath.clear();
}

bool ScriptRuntime::Impl::OpenLibrary(const std::filesystem::path& source) {
    const std::filesystem::path staged = StageLibrary(source);
    if (staged.empty()) {
        return false;
    }
    void* opened = OpenModule(staged);
    if (opened == nullptr) {
        Error("Could not load {}: {}", staged.generic_string(), ModuleError());
        return false;
    }
    void* symbol = ModuleSymbol(opened, "HykoRegister");
    if (symbol == nullptr) {
        Error("{} does not export HykoRegister", source.generic_string());
        CloseModule(opened);
        return false;
    }

    struct FreshRegister {
        std::vector<std::unique_ptr<BehaviorRecord>> behaviors;
        std::vector<std::unique_ptr<DataAssetRecord>> dataAssets;
    };
    FreshRegister fresh;
    HykoRegisterApi api;
    api.user = &fresh;
    // Libraries compiled before OnFixedUpdate only call `add`. Do not read past that layout.
    api.add = [](void* user, const HykoBehaviorDesc* desc) {
        if (desc == nullptr) {
            return;
        }
        HykoBehaviorDesc safe{};
        safe.name = desc->name;
        safe.create = desc->create;
        safe.destroy = desc->destroy;
        safe.onStart = desc->onStart;
        safe.onUpdate = desc->onUpdate;
        safe.onDestroy = desc->onDestroy;
        safe.onCollisionEnter = desc->onCollisionEnter;
        safe.onCollisionExit = desc->onCollisionExit;
        safe.fields = desc->fields;
        safe.fieldCount = desc->fieldCount;
        safe.onEvent = desc->onEvent;
        auto* reg = static_cast<FreshRegister*>(user);
        std::unique_ptr<BehaviorRecord> record = MakeRecord(safe, true);
        if (record != nullptr) {
            reg->behaviors.push_back(std::move(record));
        }
    };
    api.addSized = [](void* user, const HykoBehaviorDesc* desc, int bytes) {
        if (desc == nullptr || bytes <= 0) {
            return;
        }
        HykoBehaviorDesc safe{};
        const int copy = std::min(bytes, static_cast<int>(sizeof(HykoBehaviorDesc)));
        std::memcpy(&safe, desc, static_cast<std::size_t>(copy));
        auto* reg = static_cast<FreshRegister*>(user);
        std::unique_ptr<BehaviorRecord> record = MakeRecord(safe, true);
        if (record != nullptr) {
            reg->behaviors.push_back(std::move(record));
        }
    };
    api.addDataAsset = [](void* user, const HykoDataAssetDesc* desc) {
        if (desc == nullptr) {
            return;
        }
        auto* reg = static_cast<FreshRegister*>(user);
        std::unique_ptr<DataAssetRecord> record = MakeDataAssetRecord(*desc, true);
        if (record != nullptr) {
            reg->dataAssets.push_back(std::move(record));
        }
    };
    reinterpret_cast<void (*)(HykoRegisterApi*)>(symbol)(&api);

    EraseLibraryRecords();
    CloseLibrary();
    for (std::unique_ptr<BehaviorRecord>& record : fresh.behaviors) {
        const std::string name = record->name;
        std::erase_if(behaviors, [&](const std::unique_ptr<BehaviorRecord>& existing) { return existing->name == name; });
        behaviors.push_back(std::move(record));
    }
    for (std::unique_ptr<DataAssetRecord>& record : fresh.dataAssets) {
        const std::string name = record->name;
        std::erase_if(dataAssets, [&](const std::unique_ptr<DataAssetRecord>& existing) { return existing->name == name; });
        dataAssets.push_back(std::move(record));
    }
    module = opened;
    modulePath = staged;
    DeleteStale(staged);
    RebuildNames();
    missing.clear();
    if (names.empty()) {
        Warn("{} registered no behaviors", source.filename().string());
    } else {
        Info("Loaded {} behavior{} from {}", names.size(), names.size() == 1 ? "" : "s", source.filename().string());
    }
    return true;
}
}  // namespace hyko

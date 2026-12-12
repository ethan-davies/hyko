#pragma once

#include "hyko/ScriptRuntime.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/Input.h"
#include "hyko/Log.h"
#include "hyko/Navigation3D.h"
#include "hyko/PhysicsWorld.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Progress.h"
#include "hyko/ResourceManager.h"
#include "hyko/SceneSerializer.h"
#include "hyko/Sound.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace hyko {

inline bool ValidComponentType(int type) {
    return type >= static_cast<int>(ComponentType::Transform) &&
        type <= static_cast<int>(ComponentType::LookAtIk);
}

struct FieldRecord {
    std::string name;
    int type = HykoFieldFloat;
    void (*get)(const void*, HykoValue*) = nullptr;
    void (*set)(void*, const HykoValue*) = nullptr;
};

struct DataAssetRecord {
    std::string name;
    bool fromLibrary = false;
    void* (*create)() = nullptr;
    void (*destroy)(void*) = nullptr;
    std::vector<FieldRecord> fields;
};

struct BehaviorRecord {
    std::string name;
    bool fromLibrary = false;
    void* (*create)() = nullptr;
    void (*destroy)(void*) = nullptr;
    void (*onStart)(void*, HykoHost*, EntityId) = nullptr;
    void (*onUpdate)(void*, HykoHost*, EntityId, float) = nullptr;
    void (*onFixedUpdate)(void*, HykoHost*, EntityId, float) = nullptr;
    void (*onDestroy)(void*, HykoHost*, EntityId) = nullptr;
    void (*onCollisionEnter)(void*, HykoHost*, EntityId, EntityId) = nullptr;
    void (*onCollisionExit)(void*, HykoHost*, EntityId, EntityId) = nullptr;
    void (*onCollisionEnter2D)(void*, HykoHost*, EntityId, const HykoContact2D*) = nullptr;
    void (*onCollisionExit2D)(void*, HykoHost*, EntityId, const HykoContact2D*) = nullptr;
    void (*onTriggerEnter2D)(void*, HykoHost*, EntityId, EntityId) = nullptr;
    void (*onTriggerExit2D)(void*, HykoHost*, EntityId, EntityId) = nullptr;
    void (*onCollisionEnter3D)(void*, HykoHost*, EntityId, const HykoContact3D*) = nullptr;
    void (*onCollisionExit3D)(void*, HykoHost*, EntityId, const HykoContact3D*) = nullptr;
    void (*onTriggerEnter3D)(void*, HykoHost*, EntityId, EntityId) = nullptr;
    void (*onTriggerExit3D)(void*, HykoHost*, EntityId, EntityId) = nullptr;
    void (*onEvent)(void*, HykoHost*, EntityId, const char*, const char*) = nullptr;
    void (*onAnimationEvent)(void*, HykoHost*, EntityId, const char*) = nullptr;
    void (*onSceneLoadProgress)(void*, HykoHost*, EntityId, float, const char*) = nullptr;
    std::vector<FieldRecord> fields;
};

struct LiveInstance {
    EntityId entity = kNullEntity;
    std::string behavior;
    void* object = nullptr;
    const BehaviorRecord* record = nullptr;
    bool started = false;
};

struct Pair {
    EntityId a = kNullEntity;
    EntityId b = kNullEntity;
    friend bool operator==(const Pair&, const Pair&) = default;
};

struct PairHash {
    std::size_t operator()(const Pair& pair) const noexcept {
        return std::hash<EntityId>{}(pair.a) ^ (std::hash<EntityId>{}(pair.b) << 1);
    }
};

inline Pair MakePair(EntityId first, EntityId second) {
    if (second < first) {
        std::swap(first, second);
    }
    return Pair{first, second};
}

inline std::unique_ptr<DataAssetRecord> MakeDataAssetRecord(const HykoDataAssetDesc& desc, bool fromLibrary) {
    if (desc.name == nullptr || desc.name[0] == '\0' || desc.create == nullptr || desc.destroy == nullptr) {
        return nullptr;
    }
    auto record = std::make_unique<DataAssetRecord>();
    record->name = desc.name;
    record->fromLibrary = fromLibrary;
    record->create = desc.create;
    record->destroy = desc.destroy;
    const int count = std::max(0, desc.fieldCount);
    if (desc.fields != nullptr) {
        for (int index = 0; index < count; ++index) {
            const HykoFieldDesc& field = desc.fields[index];
            FieldRecord stored;
            stored.name = field.name != nullptr ? field.name : "";
            stored.type = field.type;
            stored.get = field.get;
            stored.set = field.set;
            if (!stored.name.empty() && stored.get != nullptr && stored.set != nullptr) {
                record->fields.push_back(std::move(stored));
            }
        }
    }
    return record;
}

inline std::unique_ptr<BehaviorRecord> MakeRecord(const HykoBehaviorDesc& desc, bool fromLibrary) {
    if (desc.name == nullptr || desc.name[0] == '\0' || desc.create == nullptr || desc.destroy == nullptr) {
        Warn("Ignored a behavior with no name");
        return nullptr;
    }
    auto record = std::make_unique<BehaviorRecord>();
    record->name = desc.name;
    record->fromLibrary = fromLibrary;
    record->create = desc.create;
    record->destroy = desc.destroy;
    record->onStart = desc.onStart;
    record->onUpdate = desc.onUpdate;
    record->onFixedUpdate = desc.onFixedUpdate;
    record->onDestroy = desc.onDestroy;
    record->onCollisionEnter = desc.onCollisionEnter;
    record->onCollisionExit = desc.onCollisionExit;
    record->onCollisionEnter2D = desc.onCollisionEnter2D;
    record->onCollisionExit2D = desc.onCollisionExit2D;
    record->onTriggerEnter2D = desc.onTriggerEnter2D;
    record->onTriggerExit2D = desc.onTriggerExit2D;
    record->onCollisionEnter3D = desc.onCollisionEnter3D;
    record->onCollisionExit3D = desc.onCollisionExit3D;
    record->onTriggerEnter3D = desc.onTriggerEnter3D;
    record->onTriggerExit3D = desc.onTriggerExit3D;
    record->onEvent = desc.onEvent;
    record->onAnimationEvent = desc.onAnimationEvent;
    record->onSceneLoadProgress = desc.onSceneLoadProgress;
    const int count = std::max(0, desc.fieldCount);
    if (desc.fields != nullptr) {
        for (int index = 0; index < count; ++index) {
            const HykoFieldDesc& field = desc.fields[index];
            FieldRecord stored;
            stored.name = field.name != nullptr ? field.name : "";
            stored.type = field.type;
            stored.get = field.get;
            stored.set = field.set;
            if (!stored.name.empty() && stored.get != nullptr && stored.set != nullptr) {
                record->fields.push_back(std::move(stored));
            }
        }
    }
    return record;
}

inline std::string& FieldBlob() {
    thread_local std::string buffer;
    return buffer;
}

inline std::string& FieldNames() {
    thread_local std::string buffer;
    return buffer;
}

inline std::string JoinNames(const std::vector<std::string>& names) {
    std::string joined;
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (index != 0) {
            joined.push_back('\n');
        }
        joined += names[index];
    }
    return joined;
}

inline void AppendFieldElement(std::string& out, const ScriptField& field) {
    switch (field.type) {
    case ScriptFieldType::Bool:
        detail::AppendI32(out, field.boolean ? 1 : 0);
        break;
    case ScriptFieldType::Int:
    case ScriptFieldType::Enum:
        detail::AppendI32(out, field.integer);
        break;
    case ScriptFieldType::Float:
        detail::AppendF32(out, field.number);
        break;
    case ScriptFieldType::Vec2:
        detail::AppendF32(out, field.vec.x);
        detail::AppendF32(out, field.vec.y);
        break;
    case ScriptFieldType::Vec3:
        detail::AppendF32(out, field.vec3.x);
        detail::AppendF32(out, field.vec3.y);
        detail::AppendF32(out, field.vec3.z);
        break;
    case ScriptFieldType::Color:
        detail::AppendF32(out, field.color.x);
        detail::AppendF32(out, field.color.y);
        detail::AppendF32(out, field.color.z);
        detail::AppendF32(out, field.color.w);
        break;
    case ScriptFieldType::String:
        detail::AppendString(out, field.text);
        break;
    case ScriptFieldType::Entity:
        detail::AppendU64(out, field.entity);
        break;
    case ScriptFieldType::Asset:
        detail::AppendI32(out, field.assetKind);
        detail::AppendString(out, field.text);
        break;
    case ScriptFieldType::Vector:
        break;
    }
}

inline bool ReadFieldElement(detail::ByteReader& reader, ScriptField& field) {
    switch (field.type) {
    case ScriptFieldType::Bool:
        field.boolean = reader.I32() != 0;
        break;
    case ScriptFieldType::Int:
    case ScriptFieldType::Enum:
        field.integer = reader.I32();
        break;
    case ScriptFieldType::Float:
        field.number = reader.F32();
        break;
    case ScriptFieldType::Vec2:
        field.vec.x = reader.F32();
        field.vec.y = reader.F32();
        break;
    case ScriptFieldType::Vec3:
        field.vec3.x = reader.F32();
        field.vec3.y = reader.F32();
        field.vec3.z = reader.F32();
        break;
    case ScriptFieldType::Color:
        field.color.x = reader.F32();
        field.color.y = reader.F32();
        field.color.z = reader.F32();
        field.color.w = reader.F32();
        break;
    case ScriptFieldType::String:
        field.text = reader.String();
        break;
    case ScriptFieldType::Entity:
        field.entity = reader.U64();
        break;
    case ScriptFieldType::Asset:
        field.assetKind = reader.I32();
        field.text = reader.String();
        break;
    case ScriptFieldType::Vector:
        reader.ok = false;
        break;
    }
    return reader.ok;
}

inline bool UnpackElements(const char* data, int size, int elementType, std::vector<ScriptField>& out) {
    out.clear();
    if (data == nullptr || size <= 0) {
        return true;
    }
    detail::ByteReader reader{data, size, 0, true};
    const int count = reader.I32();
    if (!reader.ok || count < 0 || count > 1000000) {
        return false;
    }
    out.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        ScriptField element;
        element.type = static_cast<ScriptFieldType>(elementType);
        if (!ReadFieldElement(reader, element)) {
            out.clear();
            return false;
        }
        out.push_back(std::move(element));
    }
    if (!reader.ok || reader.pos != reader.size) {
        out.clear();
        return false;
    }
    return true;
}

inline HykoValue ToValue(const ScriptField& field) {
    HykoValue value{};
    value.type = static_cast<int>(field.type);
    switch (field.type) {
    case ScriptFieldType::Bool:
        value.boolean = field.boolean ? 1 : 0;
        break;
    case ScriptFieldType::Int:
        value.integer = field.integer;
        break;
    case ScriptFieldType::Float:
        value.number = field.number;
        break;
    case ScriptFieldType::Vec2:
        value.x = field.vec.x;
        value.y = field.vec.y;
        break;
    case ScriptFieldType::Vec3:
        value.x = field.vec3.x;
        value.y = field.vec3.y;
        value.z = field.vec3.z;
        break;
    case ScriptFieldType::Color:
        value.x = field.color.x;
        value.y = field.color.y;
        value.z = field.color.z;
        value.w = field.color.w;
        break;
    case ScriptFieldType::String:
        value.string = field.text.c_str();
        break;
    case ScriptFieldType::Entity:
        value.entity = field.entity;
        break;
    case ScriptFieldType::Asset:
        value.extra = field.assetKind;
        value.string = field.text.c_str();
        break;
    case ScriptFieldType::Enum: {
        value.integer = field.integer;
        value.extra = static_cast<int>(field.enumNames.size());
        std::string& joined = FieldNames();
        joined = JoinNames(field.enumNames);
        value.list = joined.data();
        value.listLength = static_cast<int>(joined.size());
        break;
    }
    case ScriptFieldType::Vector: {
        value.extra = field.elementType;
        std::string& blob = FieldBlob();
        blob.clear();
        detail::AppendI32(blob, static_cast<std::int32_t>(field.elements.size()));
        for (const ScriptField& element : field.elements) {
            AppendFieldElement(blob, element);
        }
        value.list = blob.data();
        value.listLength = static_cast<int>(blob.size());
        if (field.elementType == static_cast<int>(ScriptFieldType::Enum)) {
            std::string& joined = FieldNames();
            joined = JoinNames(field.enumNames);
            value.string = joined.c_str();
        }
        break;
    }
    }
    return value;
}

inline ScriptField FromValue(const std::string& name, const HykoValue& value) {
    ScriptField field;
    field.name = name;
    field.type = static_cast<ScriptFieldType>(value.type);
    switch (field.type) {
    case ScriptFieldType::Bool:
        field.boolean = value.boolean != 0;
        break;
    case ScriptFieldType::Int:
        field.integer = value.integer;
        break;
    case ScriptFieldType::Float:
        field.number = value.number;
        break;
    case ScriptFieldType::Vec2:
        field.vec = glm::vec2(value.x, value.y);
        break;
    case ScriptFieldType::Vec3:
        field.vec3 = glm::vec3(value.x, value.y, value.z);
        break;
    case ScriptFieldType::Color:
        field.color = glm::vec4(value.x, value.y, value.z, value.w);
        break;
    case ScriptFieldType::String:
        field.text = value.string != nullptr ? value.string : "";
        break;
    case ScriptFieldType::Entity:
        field.entity = value.entity;
        break;
    case ScriptFieldType::Asset:
        field.assetKind = value.extra;
        field.text = value.string != nullptr ? value.string : "";
        break;
    case ScriptFieldType::Enum:
        field.integer = value.integer;
        field.enumNames = detail::SplitLines(value.list, value.listLength);
        break;
    case ScriptFieldType::Vector:
        field.elementType = value.extra;
        if (field.elementType == static_cast<int>(ScriptFieldType::Enum) && value.string != nullptr) {
            field.enumNames = detail::SplitLines(value.string, static_cast<int>(std::char_traits<char>::length(value.string)));
        }
        UnpackElements(value.list, value.listLength, value.extra, field.elements);
        break;
    }
    return field;
}

inline const ScriptComponent* FindScript(const Entity& entity, std::string_view behavior) {
    for (const ScriptComponent& script : entity.scripts) {
        if (script.behavior == behavior) {
            return &script;
        }
    }
    return nullptr;
}

inline ScriptComponent* FindScript(Entity& entity, std::string_view behavior) {
    for (ScriptComponent& script : entity.scripts) {
        if (script.behavior == behavior) {
            return &script;
        }
    }
    return nullptr;
}

inline void CollectSubtree(const Scene& scene, EntityId id, std::vector<EntityId>& out) {
    if (scene.Find(id) == nullptr) {
        return;
    }
    out.push_back(id);
    for (EntityId child : scene.Children(id)) {
        CollectSubtree(scene, child, out);
    }
}

inline void* OpenModule(const std::filesystem::path& path) {
#if defined(_WIN32)
    return LoadLibraryW(path.wstring().c_str());
#else
    return dlopen(path.c_str(), RTLD_NOW);
#endif
}

inline void* ModuleSymbol(void* module, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
#else
    return dlsym(module, name);
#endif
}

inline void CloseModule(void* module) {
    if (module == nullptr) {
        return;
    }
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(module));
#else
    dlclose(module);
#endif
}

inline std::string ModuleError() {
#if defined(_WIN32)
    const DWORD code = GetLastError();
    char* buffer = nullptr;
    const DWORD length = FormatMessageA(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr,
        code,
        0,
        reinterpret_cast<char*>(&buffer),
        0,
        nullptr);
    std::string message = length != 0 && buffer != nullptr ? std::string(buffer, length) : "unknown error";
    if (buffer != nullptr) {
        LocalFree(buffer);
    }
    while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' ')) {
        message.pop_back();
    }
    return message;
#else
    const char* message = dlerror();
    return message != nullptr ? message : "unknown error";
#endif
}

inline glm::vec4 OverlayColor(const HykoColor* color) {
    if (color == nullptr) {
        return glm::vec4(kDebugColor.r, kDebugColor.g, kDebugColor.b, kDebugColor.a);
    }
    return glm::vec4(color->r, color->g, color->b, color->a);
}

inline glm::vec3 OverlayPoint(const HykoVec3& value) {
    return glm::vec3(value.x, value.y, value.z);
}

struct AsyncSceneLoad {
    enum class Kind { Texture, Sprite, Mesh, Sound, Font, Shader };
    struct Item {
        Kind kind = Kind::Texture;
        std::filesystem::path path;
        std::filesystem::path fragment;
    };

    std::atomic<bool> cancel{false};
    std::thread worker;
    std::mutex mutex;
    std::atomic<bool> running{false};
    bool failed = false;
    bool restart = false;
    float progress = 0.0f;
    std::string status;
    std::string id;
    std::string nextId;
    std::filesystem::path scenePath;
    std::vector<Item> warm;
    std::size_t warmed = 0;
    std::function<std::filesystem::path(std::string_view)> resolve;
};

struct ScriptRuntime::Impl {
    HykoHost host{};
    Services services;
    std::unique_ptr<Navigation3D> navigation3D = std::make_unique<Navigation3D>();
    std::vector<std::unique_ptr<BehaviorRecord>> behaviors;
    std::vector<std::string> names;
    std::vector<std::unique_ptr<DataAssetRecord>> dataAssets;
    std::vector<std::string> dataAssetNames;
    std::vector<LiveInstance> instances;
    std::unordered_set<Pair, PairHash> overlaps;
    struct QueuedEvent {
        std::string name;
        std::string payload;
    };
    struct PendingSceneOp {
        enum class Kind { Replace, Additive, Unload };
        Kind kind = Kind::Replace;
        std::string id;
    };

    std::vector<EntityId> pendingDestroy;
    std::vector<QueuedEvent> pendingEvents;
    std::unordered_set<std::string> missing;
    std::vector<PendingSceneOp> pendingSceneSwitches;
    std::string scratch;
    Progress progress;
    void* module = nullptr;
    std::filesystem::path modulePath;
    std::uint64_t stage = 0;
    float elapsedTime = 0.0f;
    float lastDt = 0.0f;
    float unscaledDt = 0.0f;
    float timeScale = 1.0f;
    float fixedAccumulator = 0.0f;
    int depth = 0;
    bool playing = false;
    std::unique_ptr<AsyncSceneLoad> asyncLoad;
    std::string asyncStatus;
    float asyncProgress = 0.0f;
    DebugDraw debugOverlay;
    bool rebindListening = false;
    std::string rebindAction;
    InputSnapshot rebindBaseline{};

    Impl() { BuildHost(); }
    ~Impl();

    void BuildHost();
    void RebuildNames();
    const BehaviorRecord* FindRecord(std::string_view name) const;
    const DataAssetRecord* FindDataAssetRecord(std::string_view name) const;
    void AddRecord(const HykoBehaviorDesc& desc, bool fromLibrary);
    void AddDataAssetRecord(const HykoDataAssetDesc& desc, bool fromLibrary);
    void EraseLibraryRecords();
    bool OpenLibrary(const std::filesystem::path& source);
    void CloseLibrary();
    std::filesystem::path StageLibrary(const std::filesystem::path& source);
    void DeleteStale(const std::filesystem::path& keep) const;

    void Apply(const LiveInstance& instance, const ScriptComponent& component) const;
    void PullInstance(LiveInstance& instance);
    void PullAll();
    void CreateMissing();
    void Release(std::vector<LiveInstance> doomed, bool callOnDestroy);
    void DestroyInstancesOf(EntityId id, bool callOnDestroy);
    void DestroyNamed(std::string_view behavior);
    void DestroyLibraryInstances();
    void DestroyAll();
    bool Pending(EntityId id) const;
    void ForgetOverlaps(EntityId id);
    void DestroyNow(EntityId id);
    void Flush();
    void Notify(EntityId self, EntityId other, bool enter);
    void DispatchCollisions();
    void DispatchPhysicsContacts();
    void FixedTick(float fixedDt);
    void ResetClock();
    static void FixedStepBridge(void* user, float fixedDt);

    void WriteLog(int level, const char* message);
    int LoadScene(const char* id);
    int LoadSceneAdditive(const char* id);
    int UnloadScene(const char* id);
    int LoadedSceneCount() const;
    const char* LoadedSceneAt(int index);
    int IsSceneLoaded(const char* id) const;
    int IsPersistent(EntityId id) const;
    int LoadDataAsset(
        const char* id,
        const char* expectedType,
        void* object,
        const HykoFieldDesc* fields,
        int fieldCount);
    int LoadSceneAsync(const char* id);
    bool PumpAsyncSceneLoad(glm::vec4& clearColor);
    void NotifySceneLoad(float progress, const std::string& status);
    void WarmAsyncAsset(const AsyncSceneLoad::Item& item);
    float SceneLoadProgress() const;
    const char* SceneLoadStatus() const;
    void DontDestroy(EntityId id);
    std::size_t ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor);
    SceneAssetLookup MakeLookup(bool includeAudioAndPaths) const;
    bool InstallIncoming(const std::filesystem::path& path, const SceneAssetLookup& assets, glm::vec4& clearColor);

    void SetProgressBool(const char* key, int value);
    void SetProgressInt(const char* key, int value);
    void SetProgressFloat(const char* key, float value);
    void SetProgressVec2(const char* key, const HykoVec2* value);
    void SetProgressString(const char* key, const char* value);

    int GetProgressBool(const char* key, int fallback) const;
    int GetProgressInt(const char* key, int fallback) const;
    float GetProgressFloat(const char* key, float fallback) const;
    void GetProgressVec2(const char* key, HykoVec2* out, const HykoVec2* fallback) const;
    const char* GetProgressString(const char* key, const char* fallback);

    int SaveGame(const char* slot);
    int LoadGame(const char* slot);
    EntityId CreateEntity(const char* name, EntityId parent);
    void DestroyEntity(EntityId id);
    EntityId FindEntity(const char* name);
    const char* EntityName(EntityId id);
    void SetEntityName(EntityId id, const char* name);
    int GetPosition(EntityId id, HykoVec2* out);
    void SetPosition(EntityId id, const HykoVec2* value);
    int GetRotation(EntityId id, float* out);
    void SetRotation(EntityId id, float radians);
    int GetScale(EntityId id, HykoVec2* out);
    void SetScale(EntityId id, const HykoVec2* value);
    int GetWorldPosition(EntityId id, HykoVec2* out);
    int GetPosition3D(EntityId id, HykoVec3* out) const;
    void SetPosition3D(EntityId id, const HykoVec3* value);
    int GetRotation3D(EntityId id, HykoQuat* out) const;
    void SetRotation3D(EntityId id, const HykoQuat* value);
    int GetScale3D(EntityId id, HykoVec3* out) const;
    void SetScale3D(EntityId id, const HykoVec3* value);
    int GetWorldPosition3D(EntityId id, HykoVec3* out) const;
    int GetWorldRotation3D(EntityId id, HykoQuat* out) const;
    int GetWorldScale3D(EntityId id, HykoVec3* out) const;
    const char* SpritePath(EntityId id);
    void SetSpritePath(EntityId id, const char* path);
    int ActionHeld(const char* name) const;
    int ActionPressed(const char* name) const;
    int ActionReleased(const char* name) const;
    float ActionValue(const char* name) const;
    int ClearActionBindings(const char* name);
    int BindActionKey(const char* name, int key, float scale);
    int BindActionPadButton(const char* name, int button, int padSlot, float scale);
    int BindActionPadAxis(const char* name, int axis, int padSlot, float scale, float deadzone);
    int SaveInputOverrides();
    int LoadInputOverrides();
    void BeginRebind(const char* name);
    int PollRebind();
    void CancelRebind();
    void SetGamepadRumble(int slot, float lowFreq, float highFreq, float durationSec);
    int SetLanguage(const char* language);
    const char* Language();
    const char* Localize(const char* id, const char* fallback);
    void SetUiDisabled(EntityId id, int disabled);
    int UiDisabled(EntityId id) const;
    int SaveGameBinary(const char* slot);
    int LoadGameBinary(const char* slot);
    int FindPath2D(
        const HykoVec2* start,
        const HykoVec2* goal,
        int allowDiagonal,
        HykoVec2* out,
        int capacity);
    int SetNavDestination2D(EntityId id, const HykoVec2* goal);
    void ClearNavDestination2D(EntityId id);
    int NavAgentHasPath2D(EntityId id) const;
    int FindPath3D(const HykoVec3* start, const HykoVec3* goal, HykoVec3* out, int capacity);
    int SetNavDestination3D(EntityId id, const HykoVec3* goal);
    void ClearNavDestination3D(EntityId id);
    int NavAgentHasPath3D(EntityId id) const;
    int BakeNavMesh3D();
    void ReadPointer(HykoPointer* out) const;
    EntityId Instantiate(const char* path, const HykoVec2* position);
    std::filesystem::path ResolveAssetPath(const char* path) const;
    void PlaySound(const char* path, float volume);
    std::uint64_t PlayMusic(const char* path, float volume, int loop);
    std::uint64_t CrossfadeMusic(const char* path, float seconds, float volume);
    void FadeOutVoice(std::uint64_t voice, float seconds);
    void StopVoice(std::uint64_t voice);
    void PauseVoice(std::uint64_t voice);
    void ResumeVoice(std::uint64_t voice);
    void SetVoiceVolume(std::uint64_t voice, float volume);
    void SetVoicePitch(std::uint64_t voice, float pitch);
    void SetVoicePan(std::uint64_t voice, float pan);
    void SetVoiceLooping(std::uint64_t voice, int loop);
    void SetAudioBusVolume(int bus, float volume);
    float AudioBusVolume(int bus) const;
    void SetAudioBusMuted(int bus, int muted);
    int AudioBusMuted(int bus) const;
    int SaveAudioSettings();
    int LoadAudioSettings();
    void SetBool(EntityId id, const char* name, int value);
    void SetFloat(EntityId id, const char* name, float value);
    void SetTrigger(EntityId id, const char* name);
    int GetBool(EntityId id, const char* name);
    float GetFloat(EntityId id, const char* name);
    const char* AnimatorState(EntityId id);
    void SetApplyRootMotion(EntityId id, int enabled);
    int GetApplyRootMotion(EntityId id) const;
    int RootMotionDelta(EntityId id, HykoVec3* out) const;
    int RootMotionRotation(EntityId id, HykoQuat* out) const;
    void SetTwoBoneIkTarget(EntityId id, EntityId targetEntity, const HykoVec3* targetPosition, float weight);
    void SetLookAtIkTarget(EntityId id, EntityId targetEntity, const HykoVec3* targetPosition, float weight);
    void SetVelocity(EntityId id, const HykoVec2* value);
    int GetVelocity(EntityId id, HykoVec2* out);
    void Raycast(const HykoVec2* origin, const HykoVec2* translation, HykoRayHit* out) const;
    void SetGravity2D(const HykoVec2* gravity);
    void AddCameraShake(EntityId camera, float trauma);
    void SetCameraFollowTarget(EntityId camera, EntityId target);
    void SetCameraBounds(EntityId camera, const HykoVec2* min, const HykoVec2* max, int enabled);
    void SetCameraPixelPerfect(EntityId camera, int enabled, float pixelsPerUnit);
    void SetLight2DColor(EntityId id, const HykoVec3* color);
    void SetLight2DIntensity(EntityId id, float intensity);
    void SetLight2DRadius(EntityId id, float radius);
    void SetAmbientLight2D(const HykoVec3* color, float intensity, int enabled);
    int GetGravity2D(HykoVec2* out) const;
    void RaycastMasked2D(const HykoVec2* origin, const HykoVec2* translation, std::uint64_t maskBits, HykoRayHit* out) const;
    int RaycastAll2D(const HykoVec2* origin, const HykoVec2* translation, std::uint64_t maskBits, HykoRayHit* out, int capacity) const;
    int OverlapCircle2D(const HykoVec2* center, float radius, std::uint64_t maskBits, EntityId* out, int capacity) const;
    int OverlapBox2D(const HykoVec2* center, const HykoVec2* halfExtents, float angleRadians, std::uint64_t maskBits, EntityId* out, int capacity) const;
    void NotifyPhysics2D(EntityId self, EntityId other, bool enter, const glm::vec2& normal, const glm::vec2& point, bool isSensor);
    void NotifyPhysics3D(EntityId self, EntityId other, bool enter, const glm::vec3& normal, const glm::vec3& point, bool isSensor);
    void DispatchPhysics3DContacts();
    void SetVelocity3D(EntityId id, const HykoVec3* value);
    int GetVelocity3D(EntityId id, HykoVec3* out) const;
    void ApplyForce3D(EntityId id, const HykoVec3* force);
    void ApplyImpulse3D(EntityId id, const HykoVec3* impulse);
    float GetGravityScale3D(EntityId id) const;
    void SetGravityScale3D(EntityId id, float scale);
    int GetAngularVelocity3D(EntityId id, HykoVec3* out) const;
    void SetAngularVelocity3D(EntityId id, const HykoVec3* omega);
    void Raycast3D(const HykoVec3* origin, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out) const;
    int RaycastAll3D(const HykoVec3* origin, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out, int capacity) const;
    void SphereCast3D(const HykoVec3* origin, float radius, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out) const;
    int OverlapSphere3D(const HykoVec3* center, float radius, std::uint32_t maskBits, EntityId* out, int capacity) const;
    int OverlapBox3D(const HykoVec3* center, const HykoVec3* halfExtents, const HykoQuat* rotation, std::uint32_t maskBits, EntityId* out, int capacity) const;
    void SetGravity3D(const HykoVec3* gravity);
    int GetGravity3D(HykoVec3* out) const;
    void SetCharacterVelocity3D(EntityId id, const HykoVec3* velocity);
    int CharacterGrounded3D(EntityId id) const;
    int CharacterGroundNormal3D(EntityId id, HykoVec3* out) const;
    void TouchBodies(EntityId id);
    int UiClicked(EntityId id) const;
    void SetUiText(EntityId id, const char* text);
    void SetText(EntityId id, const char* text);
    const char* GetText(EntityId id);
    void DebugLine(const HykoVec3* start, const HykoVec3* end, const HykoColor* color, float duration);
    void DebugRect(
        const HykoVec2* center,
        const HykoVec2* halfExtents,
        float rotationRadians,
        const HykoColor* color,
        float duration);
    void DebugCircle(const HykoVec3* center, float radius, const HykoColor* color, float duration);
    void DebugBox(
        const HykoVec3* center,
        const HykoVec3* halfExtents,
        const HykoQuat* rotation,
        const HykoColor* color,
        float duration);
    void DebugSphere(const HykoVec3* center, float radius, const HykoColor* color, float duration);
    void SetUiValue(EntityId id, float value);
    const char* GetUiText(EntityId id);
    float GetUiValue(EntityId id) const;
    int UiHovered(EntityId id) const;
    int UiFocused(EntityId id) const;
    void SetUiColor(EntityId id, const HykoColor* color);
    void SetUiFill(EntityId id, const HykoColor* color);
    void SetUiVisible(EntityId id, int visible);
    int UiVisible(EntityId id) const;
    void SetUiTextColor(EntityId id, const HykoColor* color);
    int UiChecked(EntityId id) const;
    void SetUiChecked(EntityId id, int checked);
    void GetUiScroll(EntityId id, HykoVec2* out) const;
    void SetUiScroll(EntityId id, const HykoVec2* value);

    float Time() const { return elapsedTime; }
    float DeltaTime() const { return lastDt; }
    float UnscaledDeltaTime() const { return unscaledDt; }
    float TimeScale() const { return timeScale; }
    void SetTimeScale(float scale);
    void FadeOut(float seconds, const HykoVec3* color);
    void FadeIn(float seconds, const HykoVec3* color);
    void WipeOut(float seconds, const HykoVec2* direction, const HykoVec3* color);
    void WipeIn(float seconds, const HykoVec2* direction, const HykoVec3* color);

    int EntityExists(EntityId id) const;
    bool IsEntityActive(EntityId id) const;
    void SetActive(EntityId id, int active);
    int IsActiveSelf(EntityId id) const;
    int IsActive(EntityId id) const;
    const char* EntityTag(EntityId id);
    void SetEntityTag(EntityId id, const char* tag);
    int HasTag(EntityId id, const char* tag) const;
    int FindByTagCount(const char* tag) const;
    EntityId FindByTagAt(const char* tag, int index) const;
    EntityId GetParent(EntityId id) const;
    int SetParent(EntityId id, EntityId parent);
    int ChildCount(EntityId id) const;
    EntityId ChildAt(EntityId id, int index) const;
    int FindEntitiesCount(const char* name) const;
    EntityId FindEntitiesAt(const char* name, int index) const;
    int GetWorldRotation(EntityId id, float* out) const;
    int GetWorldScale(EntityId id, HykoVec2* out) const;

    int HasComponent(EntityId id, int type) const;
    int AddComponent(EntityId id, int type);
    int RemoveComponent(EntityId id, int type);
    int HasBehaviorOn(EntityId id, const char* name) const;
    int AddBehaviorOn(EntityId id, const char* name);
    int RemoveBehaviorOn(EntityId id, const char* name);

    int GetSpriteTint(EntityId id, HykoColor* out) const;
    void SetSpriteTint(EntityId id, const HykoColor* color);
    int GetSpriteFrame(EntityId id) const;
    void SetSpriteFrame(EntityId id, int frame);
    const char* GetSpriteAnimation(EntityId id);
    void SetSpriteAnimation(EntityId id, const char* clip);
    int GetSpriteFlipX(EntityId id);
    void SetSpriteFlipX(EntityId id, int flip);
    int GetSpriteFlipY(EntityId id);
    void SetSpriteFlipY(EntityId id, int flip);
    const char* GetSortingLayer(EntityId id);
    void SetSortingLayer(EntityId id, const char* layer);
    int GetOrderInLayer(EntityId id) const;
    void SetOrderInLayer(EntityId id, int order);

    void ApplyForce(EntityId id, const HykoVec2* force);
    void ApplyImpulse(EntityId id, const HykoVec2* impulse);
    float GetGravityScale(EntityId id) const;
    void SetGravityScale(EntityId id, float scale);
    float GetAngularVelocity(EntityId id) const;
    void SetAngularVelocity(EntityId id, float omega);

    EntityId PrimaryCamera() const;
    void SetPrimaryCamera(EntityId id);
    float GetCameraSize(EntityId id) const;
    void SetCameraSize(EntityId id, float size);

    int TileAt(EntityId id, int x, int y) const;
    void SetTile(EntityId id, int x, int y, int frame);

    float GetParticleRate(EntityId id) const;
    void SetParticleRate(EntityId id, float rate);
    int ParticleCount(EntityId id) const;
    void SetParticleColors(EntityId id, const HykoColor* start, const HykoColor* end);
    void PlayParticles(EntityId id);
    void StopParticles(EntityId id);
    void BurstParticles(EntityId id, int count);

    void SetDisplayMode(int mode);
    int DisplayModeValue() const;
    void SetResolution(int width, int height);
    int WindowWidth() const;
    int WindowHeight() const;
    int SetWindowIcon(const char* path);
    void SetCursorVisible(int visible);
    int CursorVisible() const;
    void SetCursorLocked(int locked);
    int CursorLocked() const;

    void EmitEvent(const char* name, const char* payload);
    int GetScriptField(EntityId id, const char* behavior, const char* field, HykoValue* out);
    int SetScriptField(EntityId id, const char* behavior, const char* field, const HykoValue* value);
    void DispatchEvent(const QueuedEvent& event);
    void DispatchAnimationEvents();
};

}  // namespace hyko

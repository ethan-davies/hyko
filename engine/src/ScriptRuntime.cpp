#include "hyko/ScriptRuntime.h"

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
namespace {

static_assert(static_cast<int>(ScriptFieldType::Bool) == HykoFieldBool);
static_assert(static_cast<int>(ScriptFieldType::Int) == HykoFieldInt);
static_assert(static_cast<int>(ScriptFieldType::Float) == HykoFieldFloat);
static_assert(static_cast<int>(ScriptFieldType::Vec2) == HykoFieldVec2);
static_assert(static_cast<int>(ScriptFieldType::String) == HykoFieldString);
static_assert(static_cast<int>(ScriptFieldType::Entity) == HykoFieldEntity);

static_assert(static_cast<int>(ComponentType::Transform) == HykoComponentTransform);
static_assert(static_cast<int>(ComponentType::Sprite) == HykoComponentSprite);
static_assert(static_cast<int>(ComponentType::Tilemap) == HykoComponentTilemap);
static_assert(static_cast<int>(ComponentType::BoxCollider) == HykoComponentBoxCollider);
static_assert(static_cast<int>(ComponentType::Rigidbody) == HykoComponentRigidbody);
static_assert(static_cast<int>(ComponentType::Animator) == HykoComponentAnimator);
static_assert(static_cast<int>(ComponentType::Ui) == HykoComponentUi);
static_assert(static_cast<int>(ComponentType::Camera) == HykoComponentCamera);
static_assert(static_cast<int>(ComponentType::ParticleEmitter) == HykoComponentParticleEmitter);
static_assert(static_cast<int>(ComponentType::Shape) == HykoComponentShape);

bool ValidComponentType(int type) {
    return type >= HykoComponentTransform && type <= HykoComponentShape;
}

struct FieldRecord {
    std::string name;
    int type = HykoFieldFloat;
    void (*get)(const void*, HykoValue*) = nullptr;
    void (*set)(void*, const HykoValue*) = nullptr;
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

Pair MakePair(EntityId first, EntityId second) {
    if (second < first) {
        std::swap(first, second);
    }
    return Pair{first, second};
}

std::unique_ptr<BehaviorRecord> MakeRecord(const HykoBehaviorDesc& desc, bool fromLibrary) {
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

HykoValue ToValue(const ScriptField& field) {
    HykoValue value{};
    value.type = static_cast<int>(field.type);
    value.boolean = field.boolean ? 1 : 0;
    value.integer = field.integer;
    value.number = field.number;
    value.x = field.vec.x;
    value.y = field.vec.y;
    value.entity = field.entity;
    value.string = field.text.c_str();
    return value;
}

ScriptField FromValue(const std::string& name, const HykoValue& value) {
    ScriptField field;
    field.name = name;
    field.type = static_cast<ScriptFieldType>(value.type);
    field.boolean = value.boolean != 0;
    field.integer = value.integer;
    field.number = value.number;
    field.vec = glm::vec2(value.x, value.y);
    field.text = value.string != nullptr ? value.string : "";
    field.entity = value.entity;
    return field;
}

const ScriptComponent* FindScript(const Entity& entity, std::string_view behavior) {
    for (const ScriptComponent& script : entity.scripts) {
        if (script.behavior == behavior) {
            return &script;
        }
    }
    return nullptr;
}

ScriptComponent* FindScript(Entity& entity, std::string_view behavior) {
    for (ScriptComponent& script : entity.scripts) {
        if (script.behavior == behavior) {
            return &script;
        }
    }
    return nullptr;
}

void CollectSubtree(const Scene& scene, EntityId id, std::vector<EntityId>& out) {
    if (scene.Find(id) == nullptr) {
        return;
    }
    out.push_back(id);
    for (EntityId child : scene.Children(id)) {
        CollectSubtree(scene, child, out);
    }
}

void* OpenModule(const std::filesystem::path& path) {
#if defined(_WIN32)
    return LoadLibraryW(path.wstring().c_str());
#else
    return dlopen(path.c_str(), RTLD_NOW);
#endif
}

void* ModuleSymbol(void* module, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module), name));
#else
    return dlsym(module, name);
#endif
}

void CloseModule(void* module) {
    if (module == nullptr) {
        return;
    }
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(module));
#else
    dlclose(module);
#endif
}

std::string ModuleError() {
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

glm::vec4 OverlayColor(const HykoColor* color) {
    if (color == nullptr) {
        return glm::vec4(kDebugColor.r, kDebugColor.g, kDebugColor.b, kDebugColor.a);
    }
    return glm::vec4(color->r, color->g, color->b, color->a);
}

glm::vec3 OverlayPoint(const HykoVec3& value) {
    return glm::vec3(value.x, value.y, value.z);
}

}  // namespace

struct ScriptRuntime::Impl {
    HykoHost host{};
    Services services;
    std::vector<std::unique_ptr<BehaviorRecord>> behaviors;
    std::vector<std::string> names;
    std::vector<LiveInstance> instances;
    std::unordered_set<Pair, PairHash> overlaps;
    struct QueuedEvent {
        std::string name;
        std::string payload;
    };

    std::vector<EntityId> pendingDestroy;
    std::vector<QueuedEvent> pendingEvents;
    std::unordered_set<std::string> missing;
    std::vector<std::string> pendingSceneSwitches;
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
    DebugDraw debugOverlay;

    Impl() { BuildHost(); }

    void BuildHost();
    void RebuildNames();
    const BehaviorRecord* FindRecord(std::string_view name) const;
    void AddRecord(const HykoBehaviorDesc& desc, bool fromLibrary);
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
    void DontDestroy(EntityId id);
    std::size_t ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor);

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

    void EmitEvent(const char* name, const char* payload);
    void DispatchEvent(const QueuedEvent& event);
};

void ScriptRuntime::Impl::BuildHost() {
    host = {};
    host.user = this;
    host.log = [](void* user, int level, const char* message) {
        static_cast<Impl*>(user)->WriteLog(level, message);
    };
    host.createEntity = [](void* user, const char* name, EntityId parent) {
        return static_cast<Impl*>(user)->CreateEntity(name, parent);
    };
    host.destroyEntity = [](void* user, EntityId id) { static_cast<Impl*>(user)->DestroyEntity(id); };
    host.findEntity = [](void* user, const char* name) { return static_cast<Impl*>(user)->FindEntity(name); };
    host.entityName = [](void* user, EntityId id) { return static_cast<Impl*>(user)->EntityName(id); };
    host.setEntityName = [](void* user, EntityId id, const char* name) {
        static_cast<Impl*>(user)->SetEntityName(id, name);
    };
    host.getPosition = [](void* user, EntityId id, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetPosition(id, out);
    };
    host.setPosition = [](void* user, EntityId id, const HykoVec2* value) {
        static_cast<Impl*>(user)->SetPosition(id, value);
    };
    host.getRotation = [](void* user, EntityId id, float* out) {
        return static_cast<Impl*>(user)->GetRotation(id, out);
    };
    host.setRotation = [](void* user, EntityId id, float radians) { static_cast<Impl*>(user)->SetRotation(id, radians); };
    host.getScale = [](void* user, EntityId id, HykoVec2* out) { return static_cast<Impl*>(user)->GetScale(id, out); };
    host.setScale = [](void* user, EntityId id, const HykoVec2* value) { static_cast<Impl*>(user)->SetScale(id, value); };
    host.getWorldPosition = [](void* user, EntityId id, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetWorldPosition(id, out);
    };
    host.spritePath = [](void* user, EntityId id) { return static_cast<Impl*>(user)->SpritePath(id); };
    host.setSpritePath = [](void* user, EntityId id, const char* path) { static_cast<Impl*>(user)->SetSpritePath(id, path); };
    host.isActionHeld = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionHeld(name); };
    host.isActionPressed = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionPressed(name); };
    host.isActionReleased = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionReleased(name); };
    host.actionValue = [](void* user, const char* name) { return static_cast<Impl*>(user)->ActionValue(name); };
    host.pointer = [](void* user, HykoPointer* out) { static_cast<Impl*>(user)->ReadPointer(out); };
    host.instantiate = [](void* user, const char* path, const HykoVec2* position) {
        return static_cast<Impl*>(user)->Instantiate(path, position);
    };
    host.loadScene = [](void* user, const char* id) { return static_cast<Impl*>(user)->LoadScene(id); };
    host.dontDestroy = [](void* user, EntityId id) { static_cast<Impl*>(user)->DontDestroy(id); };
    host.setProgressBool = [](void* user, const char* key, int value) { static_cast<Impl*>(user)->SetProgressBool(key, value); };
    host.setProgressInt = [](void* user, const char* key, int value) { static_cast<Impl*>(user)->SetProgressInt(key, value); };
    host.setProgressFloat = [](void* user, const char* key, float value) { static_cast<Impl*>(user)->SetProgressFloat(key, value); };
    host.setProgressVec2 = [](void* user, const char* key, const HykoVec2* value) { static_cast<Impl*>(user)->SetProgressVec2(key, value); };
    host.setProgressString = [](void* user, const char* key, const char* value) { static_cast<Impl*>(user)->SetProgressString(key, value); };
    host.getProgressBool = [](void* user, const char* key, int fallback) { return static_cast<Impl*>(user)->GetProgressBool(key, fallback); };
    host.getProgressInt = [](void* user, const char* key, int fallback) { return static_cast<Impl*>(user)->GetProgressInt(key, fallback); };
    host.getProgressFloat = [](void* user, const char* key, float fallback) { return static_cast<Impl*>(user)->GetProgressFloat(key, fallback); };
    host.getProgressVec2 = [](void* user, const char* key, HykoVec2* out, const HykoVec2* fallback) {
        static_cast<Impl*>(user)->GetProgressVec2(key, out, fallback);
    };
    host.getProgressString = [](void* user, const char* key, const char* fallback) { return static_cast<Impl*>(user)->GetProgressString(key, fallback); };
    host.saveGame = [](void* user, const char* slot) { return static_cast<Impl*>(user)->SaveGame(slot); };
    host.loadGame = [](void* user, const char* slot) { return static_cast<Impl*>(user)->LoadGame(slot); };
    host.playSound = [](void* user, const char* path, float volume) { static_cast<Impl*>(user)->PlaySound(path, volume); };
    host.setBool = [](void* user, EntityId id, const char* name, int value) {
        static_cast<Impl*>(user)->SetBool(id, name, value);
    };
    host.setFloat = [](void* user, EntityId id, const char* name, float value) {
        static_cast<Impl*>(user)->SetFloat(id, name, value);
    };
    host.setTrigger = [](void* user, EntityId id, const char* name) { static_cast<Impl*>(user)->SetTrigger(id, name); };
    host.getBool = [](void* user, EntityId id, const char* name) { return static_cast<Impl*>(user)->GetBool(id, name); };
    host.getFloat = [](void* user, EntityId id, const char* name) { return static_cast<Impl*>(user)->GetFloat(id, name); };
    host.animatorState = [](void* user, EntityId id) { return static_cast<Impl*>(user)->AnimatorState(id); };
    host.setVelocity = [](void* user, EntityId id, const HykoVec2* value) { static_cast<Impl*>(user)->SetVelocity(id, value); };
    host.getVelocity = [](void* user, EntityId id, HykoVec2* out) { return static_cast<Impl*>(user)->GetVelocity(id, out); };
    host.raycast = [](void* user, const HykoVec2* origin, const HykoVec2* translation, HykoRayHit* out) {
        static_cast<Impl*>(user)->Raycast(origin, translation, out);
    };
    host.setGravity2D = [](void* user, const HykoVec2* gravity) {
        static_cast<Impl*>(user)->SetGravity2D(gravity);
    };
    host.addCameraShake = [](void* user, EntityId camera, float trauma) {
        static_cast<Impl*>(user)->AddCameraShake(camera, trauma);
    };
    host.setCameraFollowTarget = [](void* user, EntityId camera, EntityId target) {
        static_cast<Impl*>(user)->SetCameraFollowTarget(camera, target);
    };
    host.setCameraBounds = [](void* user, EntityId camera, const HykoVec2* min, const HykoVec2* max, int enabled) {
        static_cast<Impl*>(user)->SetCameraBounds(camera, min, max, enabled);
    };
    host.setCameraPixelPerfect = [](void* user, EntityId camera, int enabled, float pixelsPerUnit) {
        static_cast<Impl*>(user)->SetCameraPixelPerfect(camera, enabled, pixelsPerUnit);
    };
    host.setLight2DColor = [](void* user, EntityId id, const HykoVec3* color) {
        static_cast<Impl*>(user)->SetLight2DColor(id, color);
    };
    host.setLight2DIntensity = [](void* user, EntityId id, float intensity) {
        static_cast<Impl*>(user)->SetLight2DIntensity(id, intensity);
    };
    host.setLight2DRadius = [](void* user, EntityId id, float radius) {
        static_cast<Impl*>(user)->SetLight2DRadius(id, radius);
    };
    host.setAmbientLight2D = [](void* user, const HykoVec3* color, float intensity, int enabled) {
        static_cast<Impl*>(user)->SetAmbientLight2D(color, intensity, enabled);
    };
    host.getGravity2D = [](void* user, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetGravity2D(out);
    };
    host.raycastMasked2D = [](void* user, const HykoVec2* origin, const HykoVec2* translation, std::uint64_t maskBits, HykoRayHit* out) {
        static_cast<Impl*>(user)->RaycastMasked2D(origin, translation, maskBits, out);
    };
    host.raycastAll2D = [](void* user, const HykoVec2* origin, const HykoVec2* translation, std::uint64_t maskBits, HykoRayHit* out, int capacity) {
        return static_cast<Impl*>(user)->RaycastAll2D(origin, translation, maskBits, out, capacity);
    };
    host.overlapCircle2D = [](void* user, const HykoVec2* center, float radius, std::uint64_t maskBits, EntityId* out, int capacity) {
        return static_cast<Impl*>(user)->OverlapCircle2D(center, radius, maskBits, out, capacity);
    };
    host.overlapBox2D = [](void* user, const HykoVec2* center, const HykoVec2* halfExtents, float angleRadians, std::uint64_t maskBits, EntityId* out, int capacity) {
        return static_cast<Impl*>(user)->OverlapBox2D(center, halfExtents, angleRadians, maskBits, out, capacity);
    };
    host.uiClicked = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiClicked(id); };
    host.setUiText = [](void* user, EntityId id, const char* text) { static_cast<Impl*>(user)->SetUiText(id, text); };
    host.setUiValue = [](void* user, EntityId id, float value) { static_cast<Impl*>(user)->SetUiValue(id, value); };
    host.time = [](void* user) { return static_cast<Impl*>(user)->Time(); };
    host.deltaTime = [](void* user) { return static_cast<Impl*>(user)->DeltaTime(); };
    host.timeScale = [](void* user) { return static_cast<Impl*>(user)->TimeScale(); };
    host.setTimeScale = [](void* user, float scale) { static_cast<Impl*>(user)->SetTimeScale(scale); };
    host.unscaledDeltaTime = [](void* user) { return static_cast<Impl*>(user)->UnscaledDeltaTime(); };
    host.entityExists = [](void* user, EntityId id) { return static_cast<Impl*>(user)->EntityExists(id); };
    host.getParent = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetParent(id); };
    host.setParent = [](void* user, EntityId id, EntityId parent) { return static_cast<Impl*>(user)->SetParent(id, parent); };
    host.childCount = [](void* user, EntityId id) { return static_cast<Impl*>(user)->ChildCount(id); };
    host.childAt = [](void* user, EntityId id, int index) { return static_cast<Impl*>(user)->ChildAt(id, index); };
    host.findEntitiesCount = [](void* user, const char* name) { return static_cast<Impl*>(user)->FindEntitiesCount(name); };
    host.findEntitiesAt = [](void* user, const char* name, int index) {
        return static_cast<Impl*>(user)->FindEntitiesAt(name, index);
    };
    host.getWorldRotation = [](void* user, EntityId id, float* out) {
        return static_cast<Impl*>(user)->GetWorldRotation(id, out);
    };
    host.getWorldScale = [](void* user, EntityId id, HykoVec2* out) {
        return static_cast<Impl*>(user)->GetWorldScale(id, out);
    };
    host.hasComponent = [](void* user, EntityId id, int type) { return static_cast<Impl*>(user)->HasComponent(id, type); };
    host.addComponent = [](void* user, EntityId id, int type) { return static_cast<Impl*>(user)->AddComponent(id, type); };
    host.removeComponent = [](void* user, EntityId id, int type) {
        return static_cast<Impl*>(user)->RemoveComponent(id, type);
    };
    host.hasBehavior = [](void* user, EntityId id, const char* name) {
        return static_cast<Impl*>(user)->HasBehaviorOn(id, name);
    };
    host.addBehavior = [](void* user, EntityId id, const char* name) {
        return static_cast<Impl*>(user)->AddBehaviorOn(id, name);
    };
    host.removeBehavior = [](void* user, EntityId id, const char* name) {
        return static_cast<Impl*>(user)->RemoveBehaviorOn(id, name);
    };
    host.getSpriteTint = [](void* user, EntityId id, HykoColor* out) {
        return static_cast<Impl*>(user)->GetSpriteTint(id, out);
    };
    host.setSpriteTint = [](void* user, EntityId id, const HykoColor* color) {
        static_cast<Impl*>(user)->SetSpriteTint(id, color);
    };
    host.getSpriteFrame = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteFrame(id); };
    host.setSpriteFrame = [](void* user, EntityId id, int frame) { static_cast<Impl*>(user)->SetSpriteFrame(id, frame); };
    host.getSpriteAnimation = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteAnimation(id); };
    host.setSpriteAnimation = [](void* user, EntityId id, const char* clip) {
        static_cast<Impl*>(user)->SetSpriteAnimation(id, clip);
    };
    host.getSpriteFlipX = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteFlipX(id); };
    host.setSpriteFlipX = [](void* user, EntityId id, int flip) { static_cast<Impl*>(user)->SetSpriteFlipX(id, flip); };
    host.getSpriteFlipY = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSpriteFlipY(id); };
    host.setSpriteFlipY = [](void* user, EntityId id, int flip) { static_cast<Impl*>(user)->SetSpriteFlipY(id, flip); };
    host.getSortingLayer = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetSortingLayer(id); };
    host.setSortingLayer = [](void* user, EntityId id, const char* layer) {
        static_cast<Impl*>(user)->SetSortingLayer(id, layer);
    };
    host.getOrderInLayer = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetOrderInLayer(id); };
    host.setOrderInLayer = [](void* user, EntityId id, int order) { static_cast<Impl*>(user)->SetOrderInLayer(id, order); };
    host.applyForce = [](void* user, EntityId id, const HykoVec2* force) { static_cast<Impl*>(user)->ApplyForce(id, force); };
    host.applyImpulse = [](void* user, EntityId id, const HykoVec2* impulse) {
        static_cast<Impl*>(user)->ApplyImpulse(id, impulse);
    };
    host.getGravityScale = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetGravityScale(id); };
    host.setGravityScale = [](void* user, EntityId id, float scale) {
        static_cast<Impl*>(user)->SetGravityScale(id, scale);
    };
    host.getAngularVelocity = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetAngularVelocity(id); };
    host.setAngularVelocity = [](void* user, EntityId id, float omega) {
        static_cast<Impl*>(user)->SetAngularVelocity(id, omega);
    };
    host.primaryCamera = [](void* user) { return static_cast<Impl*>(user)->PrimaryCamera(); };
    host.setPrimaryCamera = [](void* user, EntityId id) { static_cast<Impl*>(user)->SetPrimaryCamera(id); };
    host.getCameraSize = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetCameraSize(id); };
    host.setCameraSize = [](void* user, EntityId id, float size) { static_cast<Impl*>(user)->SetCameraSize(id, size); };
    host.tileAt = [](void* user, EntityId id, int x, int y) { return static_cast<Impl*>(user)->TileAt(id, x, y); };
    host.setTile = [](void* user, EntityId id, int x, int y, int frame) {
        static_cast<Impl*>(user)->SetTile(id, x, y, frame);
    };
    host.getParticleRate = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetParticleRate(id); };
    host.setParticleRate = [](void* user, EntityId id, float rate) { static_cast<Impl*>(user)->SetParticleRate(id, rate); };
    host.particleCount = [](void* user, EntityId id) { return static_cast<Impl*>(user)->ParticleCount(id); };
    host.setParticleColors = [](void* user, EntityId id, const HykoColor* start, const HykoColor* end) {
        static_cast<Impl*>(user)->SetParticleColors(id, start, end);
    };
    host.getUiText = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetUiText(id); };
    host.getUiValue = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetUiValue(id); };
    host.uiHovered = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiHovered(id); };
    host.uiFocused = [](void* user, EntityId id) { return static_cast<Impl*>(user)->UiFocused(id); };
    host.setUiColor = [](void* user, EntityId id, const HykoColor* color) { static_cast<Impl*>(user)->SetUiColor(id, color); };
    host.setUiFill = [](void* user, EntityId id, const HykoColor* color) { static_cast<Impl*>(user)->SetUiFill(id, color); };
    host.setUiVisible = [](void* user, EntityId id, int visible) { static_cast<Impl*>(user)->SetUiVisible(id, visible); };
    host.uiVisible = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->UiVisible(id); };
    host.setUiTextColor = [](void* user, EntityId id, const HykoColor* color) { static_cast<Impl*>(user)->SetUiTextColor(id, color); };
    host.emitEvent = [](void* user, const char* name, const char* payload) {
        static_cast<Impl*>(user)->EmitEvent(name, payload);
    };
    host.setActive = [](void* user, EntityId id, int active) { static_cast<Impl*>(user)->SetActive(id, active); };
    host.isActiveSelf = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->IsActiveSelf(id); };
    host.isActive = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->IsActive(id); };
    host.entityTag = [](void* user, EntityId id) { return static_cast<Impl*>(user)->EntityTag(id); };
    host.setEntityTag = [](void* user, EntityId id, const char* tag) { static_cast<Impl*>(user)->SetEntityTag(id, tag); };
    host.hasTag = [](void* user, EntityId id, const char* tag) { return static_cast<const Impl*>(user)->HasTag(id, tag); };
    host.findByTagCount = [](void* user, const char* tag) { return static_cast<const Impl*>(user)->FindByTagCount(tag); };
    host.findByTagAt = [](void* user, const char* tag, int index) {
        return static_cast<const Impl*>(user)->FindByTagAt(tag, index);
    };
    host.playMusic = [](void* user, const char* path, float volume, int loop) {
        return static_cast<Impl*>(user)->PlayMusic(path, volume, loop);
    };
    host.crossfadeMusic = [](void* user, const char* path, float seconds, float volume) {
        return static_cast<Impl*>(user)->CrossfadeMusic(path, seconds, volume);
    };
    host.fadeOutVoice = [](void* user, std::uint64_t voice, float seconds) {
        static_cast<Impl*>(user)->FadeOutVoice(voice, seconds);
    };
    host.stopVoice = [](void* user, std::uint64_t voice) { static_cast<Impl*>(user)->StopVoice(voice); };
    host.pauseVoice = [](void* user, std::uint64_t voice) { static_cast<Impl*>(user)->PauseVoice(voice); };
    host.resumeVoice = [](void* user, std::uint64_t voice) { static_cast<Impl*>(user)->ResumeVoice(voice); };
    host.setVoiceVolume = [](void* user, std::uint64_t voice, float volume) {
        static_cast<Impl*>(user)->SetVoiceVolume(voice, volume);
    };
    host.setVoicePitch = [](void* user, std::uint64_t voice, float pitch) {
        static_cast<Impl*>(user)->SetVoicePitch(voice, pitch);
    };
    host.setVoicePan = [](void* user, std::uint64_t voice, float pan) { static_cast<Impl*>(user)->SetVoicePan(voice, pan); };
    host.setVoiceLooping = [](void* user, std::uint64_t voice, int loop) {
        static_cast<Impl*>(user)->SetVoiceLooping(voice, loop);
    };
    host.setAudioBusVolume = [](void* user, int bus, float volume) {
        static_cast<Impl*>(user)->SetAudioBusVolume(bus, volume);
    };
    host.audioBusVolume = [](void* user, int bus) { return static_cast<const Impl*>(user)->AudioBusVolume(bus); };
    host.setAudioBusMuted = [](void* user, int bus, int muted) { static_cast<Impl*>(user)->SetAudioBusMuted(bus, muted); };
    host.audioBusMuted = [](void* user, int bus) { return static_cast<const Impl*>(user)->AudioBusMuted(bus); };
    host.saveAudioSettings = [](void* user) { return static_cast<Impl*>(user)->SaveAudioSettings(); };
    host.loadAudioSettings = [](void* user) { return static_cast<Impl*>(user)->LoadAudioSettings(); };
    host.getPosition3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetPosition3D(id, out);
    };
    host.setPosition3D = [](void* user, EntityId id, const HykoVec3* value) {
        static_cast<Impl*>(user)->SetPosition3D(id, value);
    };
    host.getRotation3D = [](void* user, EntityId id, HykoQuat* out) {
        return static_cast<const Impl*>(user)->GetRotation3D(id, out);
    };
    host.setRotation3D = [](void* user, EntityId id, const HykoQuat* value) {
        static_cast<Impl*>(user)->SetRotation3D(id, value);
    };
    host.getScale3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetScale3D(id, out);
    };
    host.setScale3D = [](void* user, EntityId id, const HykoVec3* value) {
        static_cast<Impl*>(user)->SetScale3D(id, value);
    };
    host.getWorldPosition3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetWorldPosition3D(id, out);
    };
    host.getWorldRotation3D = [](void* user, EntityId id, HykoQuat* out) {
        return static_cast<const Impl*>(user)->GetWorldRotation3D(id, out);
    };
    host.getWorldScale3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetWorldScale3D(id, out);
    };
    host.setVelocity3D = [](void* user, EntityId id, const HykoVec3* value) {
        static_cast<Impl*>(user)->SetVelocity3D(id, value);
    };
    host.getVelocity3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetVelocity3D(id, out);
    };
    host.applyForce3D = [](void* user, EntityId id, const HykoVec3* force) {
        static_cast<Impl*>(user)->ApplyForce3D(id, force);
    };
    host.applyImpulse3D = [](void* user, EntityId id, const HykoVec3* impulse) {
        static_cast<Impl*>(user)->ApplyImpulse3D(id, impulse);
    };
    host.getGravityScale3D = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->GetGravityScale3D(id); };
    host.setGravityScale3D = [](void* user, EntityId id, float scale) {
        static_cast<Impl*>(user)->SetGravityScale3D(id, scale);
    };
    host.getAngularVelocity3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->GetAngularVelocity3D(id, out);
    };
    host.setAngularVelocity3D = [](void* user, EntityId id, const HykoVec3* omega) {
        static_cast<Impl*>(user)->SetAngularVelocity3D(id, omega);
    };
    host.raycast3D = [](void* user, const HykoVec3* origin, const HykoVec3* translation, HykoRayHit3D* out) {
        static_cast<const Impl*>(user)->Raycast3D(origin, translation, 0xFFFFFFFFu, out);
    };
    host.setGravity3D = [](void* user, const HykoVec3* gravity) { static_cast<Impl*>(user)->SetGravity3D(gravity); };
    host.getGravity3D = [](void* user, HykoVec3* out) { return static_cast<const Impl*>(user)->GetGravity3D(out); };
    host.raycastMasked3D = [](void* user, const HykoVec3* origin, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out) {
        static_cast<const Impl*>(user)->Raycast3D(origin, translation, maskBits, out);
    };
    host.raycastAll3D = [](void* user, const HykoVec3* origin, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out, int capacity) {
        return static_cast<const Impl*>(user)->RaycastAll3D(origin, translation, maskBits, out, capacity);
    };
    host.sphereCast3D = [](void* user, const HykoVec3* origin, float radius, const HykoVec3* translation, std::uint32_t maskBits, HykoRayHit3D* out) {
        static_cast<const Impl*>(user)->SphereCast3D(origin, radius, translation, maskBits, out);
    };
    host.overlapSphere3D = [](void* user, const HykoVec3* center, float radius, std::uint32_t maskBits, EntityId* out, int capacity) {
        return static_cast<const Impl*>(user)->OverlapSphere3D(center, radius, maskBits, out, capacity);
    };
    host.overlapBox3D = [](void* user, const HykoVec3* center, const HykoVec3* halfExtents, const HykoQuat* rotation, std::uint32_t maskBits, EntityId* out, int capacity) {
        return static_cast<const Impl*>(user)->OverlapBox3D(center, halfExtents, rotation, maskBits, out, capacity);
    };
    host.setCharacterVelocity3D = [](void* user, EntityId id, const HykoVec3* velocity) {
        static_cast<Impl*>(user)->SetCharacterVelocity3D(id, velocity);
    };
    host.characterGrounded3D = [](void* user, EntityId id) { return static_cast<const Impl*>(user)->CharacterGrounded3D(id); };
    host.characterGroundNormal3D = [](void* user, EntityId id, HykoVec3* out) {
        return static_cast<const Impl*>(user)->CharacterGroundNormal3D(id, out);
    };
    host.fadeOut = [](void* user, float seconds, const HykoVec3* color) {
        static_cast<Impl*>(user)->FadeOut(seconds, color);
    };
    host.fadeIn = [](void* user, float seconds, const HykoVec3* color) {
        static_cast<Impl*>(user)->FadeIn(seconds, color);
    };
    host.wipeOut = [](void* user, float seconds, const HykoVec2* direction, const HykoVec3* color) {
        static_cast<Impl*>(user)->WipeOut(seconds, direction, color);
    };
    host.wipeIn = [](void* user, float seconds, const HykoVec2* direction, const HykoVec3* color) {
        static_cast<Impl*>(user)->WipeIn(seconds, direction, color);
    };
    host.playParticles = [](void* user, EntityId id) { static_cast<Impl*>(user)->PlayParticles(id); };
    host.stopParticles = [](void* user, EntityId id) { static_cast<Impl*>(user)->StopParticles(id); };
    host.burstParticles = [](void* user, EntityId id, int count) { static_cast<Impl*>(user)->BurstParticles(id, count); };
    host.setText = [](void* user, EntityId id, const char* text) { static_cast<Impl*>(user)->SetText(id, text); };
    host.getText = [](void* user, EntityId id) { return static_cast<Impl*>(user)->GetText(id); };
    host.debugLine = [](void* user, const HykoVec3* start, const HykoVec3* end, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugLine(start, end, color, duration);
    };
    host.debugRect = [](void* user, const HykoVec2* center, const HykoVec2* halfExtents, float rotationRadians, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugRect(center, halfExtents, rotationRadians, color, duration);
    };
    host.debugCircle = [](void* user, const HykoVec3* center, float radius, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugCircle(center, radius, color, duration);
    };
    host.debugBox = [](void* user, const HykoVec3* center, const HykoVec3* halfExtents, const HykoQuat* rotation, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugBox(center, halfExtents, rotation, color, duration);
    };
    host.debugSphere = [](void* user, const HykoVec3* center, float radius, const HykoColor* color, float duration) {
        static_cast<Impl*>(user)->DebugSphere(center, radius, color, duration);
    };
}

void ScriptRuntime::Impl::RebuildNames() {
    names.clear();
    names.reserve(behaviors.size());
    for (const std::unique_ptr<BehaviorRecord>& record : behaviors) {
        names.push_back(record->name);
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

void ScriptRuntime::Impl::EraseLibraryRecords() {
    std::erase_if(behaviors, [](const std::unique_ptr<BehaviorRecord>& record) { return record->fromLibrary; });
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

    std::vector<std::unique_ptr<BehaviorRecord>> fresh;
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
        auto* list = static_cast<std::vector<std::unique_ptr<BehaviorRecord>>*>(user);
        std::unique_ptr<BehaviorRecord> record = MakeRecord(safe, true);
        if (record != nullptr) {
            list->push_back(std::move(record));
        }
    };
    api.addSized = [](void* user, const HykoBehaviorDesc* desc, int bytes) {
        if (desc == nullptr || bytes <= 0) {
            return;
        }
        HykoBehaviorDesc safe{};
        const int copy = std::min(bytes, static_cast<int>(sizeof(HykoBehaviorDesc)));
        std::memcpy(&safe, desc, static_cast<std::size_t>(copy));
        auto* list = static_cast<std::vector<std::unique_ptr<BehaviorRecord>>*>(user);
        std::unique_ptr<BehaviorRecord> record = MakeRecord(safe, true);
        if (record != nullptr) {
            list->push_back(std::move(record));
        }
    };
    reinterpret_cast<void (*)(HykoRegisterApi*)>(symbol)(&api);

    EraseLibraryRecords();
    CloseLibrary();
    for (std::unique_ptr<BehaviorRecord>& record : fresh) {
        const std::string name = record->name;
        std::erase_if(behaviors, [&](const std::unique_ptr<BehaviorRecord>& existing) { return existing->name == name; });
        behaviors.push_back(std::move(record));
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

void ScriptRuntime::Impl::Apply(const LiveInstance& instance, const ScriptComponent& component) const {
    if (instance.object == nullptr || instance.record == nullptr) {
        return;
    }
    for (const ScriptField& field : component.fields) {
        const FieldRecord* record = nullptr;
        for (const FieldRecord& candidate : instance.record->fields) {
            if (candidate.name == field.name) {
                record = &candidate;
                break;
            }
        }
        if (record == nullptr || record->type != static_cast<int>(field.type) || record->set == nullptr) {
            continue;
        }
        const HykoValue value = ToValue(field);
        record->set(instance.object, &value);
    }
}

void ScriptRuntime::Impl::PullInstance(LiveInstance& instance) {
    if (services.scene == nullptr || instance.object == nullptr || instance.record == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(instance.entity);
    if (entity == nullptr) {
        return;
    }
    ScriptComponent* component = FindScript(*entity, instance.behavior);
    if (component == nullptr) {
        return;
    }
    for (const FieldRecord& field : instance.record->fields) {
        if (field.get == nullptr) {
            continue;
        }
        HykoValue value{};
        field.get(instance.object, &value);
        value.type = field.type;
        ScriptField stored = FromValue(field.name, value);
        bool replaced = false;
        for (ScriptField& existing : component->fields) {
            if (existing.name == field.name) {
                existing = std::move(stored);
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            component->fields.push_back(std::move(stored));
        }
    }
}

void ScriptRuntime::Impl::PullAll() {
    for (LiveInstance& instance : instances) {
        PullInstance(instance);
    }
}

void ScriptRuntime::Impl::CreateMissing() {
    if (services.scene == nullptr) {
        return;
    }
    for (const Entity& entity : services.scene->Entities()) {
        for (const ScriptComponent& script : entity.scripts) {
            const bool exists = std::any_of(instances.begin(), instances.end(), [&](const LiveInstance& instance) {
                return instance.entity == entity.id && instance.behavior == script.behavior;
            });
            if (exists) {
                continue;
            }
            const BehaviorRecord* record = FindRecord(script.behavior);
            if (record == nullptr) {
                if (missing.insert(script.behavior).second) {
                    Warn("Behavior '{}' is not registered", script.behavior);
                }
                continue;
            }
            LiveInstance instance;
            instance.entity = entity.id;
            instance.behavior = script.behavior;
            instance.record = record;
            instance.object = record->create();
            instance.started = false;
            if (instance.object == nullptr) {
                continue;
            }
            Apply(instance, script);
            instances.push_back(instance);
        }
    }
}

void ScriptRuntime::Impl::Release(std::vector<LiveInstance> doomed, bool callOnDestroy) {
    ++depth;
    for (LiveInstance& instance : doomed) {
        if (callOnDestroy && instance.started && instance.object != nullptr && instance.record != nullptr &&
            instance.record->onDestroy != nullptr) {
            instance.record->onDestroy(instance.object, &host, instance.entity);
        }
        if (instance.object != nullptr && instance.record != nullptr && instance.record->destroy != nullptr) {
            instance.record->destroy(instance.object);
        }
        instance.object = nullptr;
    }
    --depth;
}

void ScriptRuntime::Impl::DestroyInstancesOf(EntityId id, bool callOnDestroy) {
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->entity == id) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), callOnDestroy);
}

void ScriptRuntime::Impl::DestroyNamed(std::string_view behavior) {
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->behavior == behavior) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), true);
}

void ScriptRuntime::Impl::DestroyLibraryInstances() {
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->record != nullptr && it->record->fromLibrary) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), true);
    Flush();
}

void ScriptRuntime::Impl::DestroyAll() {
    std::vector<LiveInstance> doomed;
    doomed.swap(instances);
    Release(std::move(doomed), true);
    pendingDestroy.clear();
}

bool ScriptRuntime::Impl::Pending(EntityId id) const {
    return std::find(pendingDestroy.begin(), pendingDestroy.end(), id) != pendingDestroy.end();
}

void ScriptRuntime::Impl::ForgetOverlaps(EntityId id) {
    for (auto it = overlaps.begin(); it != overlaps.end();) {
        if (it->a == id || it->b == id) {
            it = overlaps.erase(it);
        } else {
            ++it;
        }
    }
}

void ScriptRuntime::Impl::DestroyNow(EntityId id) {
    if (services.scene == nullptr || services.scene->Find(id) == nullptr) {
        DestroyInstancesOf(id, false);
        return;
    }
    std::vector<EntityId> subtree;
    CollectSubtree(*services.scene, id, subtree);
    for (EntityId each : subtree) {
        ForgetOverlaps(each);
        if (services.physics != nullptr) {
            services.physics->Forget(each);
        }
        if (services.physics3D != nullptr) {
            services.physics3D->Forget(each);
        }
        DestroyInstancesOf(each, true);
    }
    services.scene->DestroyEntity(id);
}

void ScriptRuntime::Impl::Flush() {
    for (int guard = 0; guard < 32; ++guard) {
        const bool unstarted = std::any_of(instances.begin(), instances.end(), [&](const LiveInstance& instance) {
            return !instance.started && instance.object != nullptr && IsEntityActive(instance.entity);
        });
        if (pendingDestroy.empty() && !unstarted && pendingEvents.empty()) {
            return;
        }
        std::vector<EntityId> queued;
        queued.swap(pendingDestroy);
        for (EntityId id : queued) {
            if (!Pending(id)) {
                DestroyNow(id);
            }
        }
        std::vector<std::size_t> starts;
        for (std::size_t index = 0; index < instances.size(); ++index) {
            if (!instances[index].started && instances[index].object != nullptr &&
                !Pending(instances[index].entity) && IsEntityActive(instances[index].entity)) {
                starts.push_back(index);
            }
        }
        ++depth;
        for (std::size_t index : starts) {
            if (index >= instances.size()) {
                continue;
            }
            LiveInstance& instance = instances[index];
            if (instance.started || instance.object == nullptr || instance.record == nullptr ||
                Pending(instance.entity) || !IsEntityActive(instance.entity)) {
                continue;
            }
            instance.started = true;
            void* object = instance.object;
            auto* onStart = instance.record->onStart;
            const EntityId entity = instance.entity;
            if (onStart != nullptr) {
                onStart(object, &host, entity);
            }
        }
        --depth;
        if (!pendingEvents.empty()) {
            std::vector<QueuedEvent> events;
            events.swap(pendingEvents);
            for (const QueuedEvent& event : events) {
                DispatchEvent(event);
            }
        }
    }
    if (!pendingDestroy.empty()) {
        Error("Script callbacks kept destroying entities");
        pendingDestroy.clear();
    }
    if (!pendingEvents.empty()) {
        Error("Script callbacks kept emitting events");
        pendingEvents.clear();
    }
}

void ScriptRuntime::Impl::Notify(EntityId self, EntityId other, bool enter) {
    struct Hit {
        void* object = nullptr;
        void (*fn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Hit> hits;
    for (const LiveInstance& instance : instances) {
        if (instance.entity != self || !instance.started || instance.object == nullptr || instance.record == nullptr ||
            !IsEntityActive(instance.entity)) {
            continue;
        }
        Hit hit;
        hit.object = instance.object;
        hit.fn = enter ? instance.record->onCollisionEnter : instance.record->onCollisionExit;
        hit.entity = instance.entity;
        hits.push_back(hit);
    }
    ++depth;
    for (const Hit& hit : hits) {
        if (hit.fn == nullptr || Pending(hit.entity)) {
            continue;
        }
        hit.fn(hit.object, &host, hit.entity, other);
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchCollisions() {
    if (services.scene == nullptr) {
        return;
    }
    const std::vector<Contact> contacts = services.scene->OverlapContacts();
    std::unordered_set<Pair, PairHash> current;
    current.reserve(contacts.size());
    for (const Contact& contact : contacts) {
        const Pair pair = MakePair(contact.a, contact.b);
        current.insert(pair);
        if (!overlaps.contains(pair)) {
            Notify(pair.a, pair.b, true);
            Notify(pair.b, pair.a, true);
        }
    }
    for (const Pair& pair : overlaps) {
        if (!current.contains(pair)) {
            Notify(pair.a, pair.b, false);
            Notify(pair.b, pair.a, false);
        }
    }
    overlaps = std::move(current);
}

void ScriptRuntime::Impl::NotifyPhysics2D(
    EntityId self,
    EntityId other,
    bool enter,
    const glm::vec2& normal,
    const glm::vec2& point,
    bool isSensor) {
    struct Hit {
        void* object = nullptr;
        void (*legacyFn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        void (*contactFn)(void*, HykoHost*, EntityId, const HykoContact2D*) = nullptr;
        void (*triggerFn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Hit> hits;
    for (const LiveInstance& instance : instances) {
        if (instance.entity != self || !instance.started || instance.object == nullptr || instance.record == nullptr ||
            !IsEntityActive(instance.entity)) {
            continue;
        }
        Hit hit;
        hit.object = instance.object;
        hit.legacyFn = enter ? instance.record->onCollisionEnter : instance.record->onCollisionExit;
        hit.contactFn = enter ? instance.record->onCollisionEnter2D : instance.record->onCollisionExit2D;
        if (isSensor) {
            hit.triggerFn = enter ? instance.record->onTriggerEnter2D : instance.record->onTriggerExit2D;
        }
        hit.entity = instance.entity;
        hits.push_back(hit);
    }
    HykoContact2D contact;
    contact.other = other;
    contact.nx = normal.x;
    contact.ny = normal.y;
    contact.px = point.x;
    contact.py = point.y;
    contact.isSensor = isSensor ? 1 : 0;

    ++depth;
    for (const Hit& hit : hits) {
        if (Pending(hit.entity)) {
            continue;
        }
        if (hit.legacyFn != nullptr) {
            hit.legacyFn(hit.object, &host, hit.entity, other);
        }
        if (hit.contactFn != nullptr && !Pending(hit.entity)) {
            hit.contactFn(hit.object, &host, hit.entity, &contact);
        }
        if (hit.triggerFn != nullptr && !Pending(hit.entity)) {
            hit.triggerFn(hit.object, &host, hit.entity, other);
        }
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchPhysicsContacts() {
    if (services.physics == nullptr) {
        return;
    }
    for (const PhysicsWorld::Touch& touch : services.physics->Contacts()) {
        NotifyPhysics2D(touch.a, touch.b, touch.enter, touch.normal, touch.point, touch.isSensor);
        NotifyPhysics2D(touch.b, touch.a, touch.enter, -touch.normal, touch.point, touch.isSensor);
    }
}

void ScriptRuntime::Impl::NotifyPhysics3D(
    EntityId self,
    EntityId other,
    bool enter,
    const glm::vec3& normal,
    const glm::vec3& point,
    bool isSensor) {
    struct Hit {
        void* object = nullptr;
        void (*contactFn)(void*, HykoHost*, EntityId, const HykoContact3D*) = nullptr;
        void (*triggerFn)(void*, HykoHost*, EntityId, EntityId) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Hit> hits;
    for (const LiveInstance& instance : instances) {
        if (instance.entity != self || !instance.started || instance.object == nullptr || instance.record == nullptr ||
            !IsEntityActive(instance.entity)) {
            continue;
        }
        Hit hit;
        hit.object = instance.object;
        if (isSensor) {
            hit.triggerFn = enter ? instance.record->onTriggerEnter3D : instance.record->onTriggerExit3D;
        } else {
            hit.contactFn = enter ? instance.record->onCollisionEnter3D : instance.record->onCollisionExit3D;
        }
        hit.entity = instance.entity;
        hits.push_back(hit);
    }
    HykoContact3D contact;
    contact.other = other;
    contact.nx = normal.x;
    contact.ny = normal.y;
    contact.nz = normal.z;
    contact.px = point.x;
    contact.py = point.y;
    contact.pz = point.z;
    contact.isSensor = isSensor ? 1 : 0;
    ++depth;
    for (const Hit& hit : hits) {
        if (Pending(hit.entity)) {
            continue;
        }
        if (hit.contactFn != nullptr) {
            hit.contactFn(hit.object, &host, hit.entity, &contact);
        }
        if (hit.triggerFn != nullptr && !Pending(hit.entity)) {
            hit.triggerFn(hit.object, &host, hit.entity, other);
        }
    }
    --depth;
}

void ScriptRuntime::Impl::DispatchPhysics3DContacts() {
    if (services.physics3D == nullptr) {
        return;
    }
    for (const PhysicsWorld3D::Touch& touch : services.physics3D->Contacts()) {
        NotifyPhysics3D(touch.a, touch.b, touch.enter, touch.normal, touch.point, touch.isSensor);
        NotifyPhysics3D(touch.b, touch.a, touch.enter, -touch.normal, touch.point, touch.isSensor);
    }
}

void ScriptRuntime::Impl::TouchBodies(EntityId id) {
    if (services.scene == nullptr) {
        return;
    }
    if (services.physics != nullptr) {
        services.physics->Teleport(*services.scene, id);
    }
    if (services.physics3D != nullptr) {
        services.physics3D->Teleport(*services.scene, id);
    }
}

void WriteRayHit3D(const PhysicsWorld3D::RayHit& hit, HykoRayHit3D* out) {
    out->hit = hit.hit ? 1 : 0;
    out->entity = hit.entity;
    out->x = hit.point.x;
    out->y = hit.point.y;
    out->z = hit.point.z;
    out->nx = hit.normal.x;
    out->ny = hit.normal.y;
    out->nz = hit.normal.z;
    out->fraction = hit.fraction;
}

void ScriptRuntime::Impl::SetVelocity3D(EntityId id, const HykoVec3* value) {
    if (value == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->SetVelocity(id, glm::vec3(value->x, value->y, value->z));
}

int ScriptRuntime::Impl::GetVelocity3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const glm::vec3 velocity = services.physics3D->Velocity(id);
    out->x = velocity.x;
    out->y = velocity.y;
    out->z = velocity.z;
    return 1;
}

void ScriptRuntime::Impl::ApplyForce3D(EntityId id, const HykoVec3* force) {
    if (force == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->ApplyForce(id, glm::vec3(force->x, force->y, force->z));
}

void ScriptRuntime::Impl::ApplyImpulse3D(EntityId id, const HykoVec3* impulse) {
    if (impulse == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->ApplyImpulse(id, glm::vec3(impulse->x, impulse->y, impulse->z));
}

float ScriptRuntime::Impl::GetGravityScale3D(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->rigidbody3D ? entity->rigidbody3D->gravityScale : 0.0f;
}

void ScriptRuntime::Impl::SetGravityScale3D(EntityId id, float scale) {
    if (services.scene != nullptr) {
        Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->rigidbody3D) {
            entity->rigidbody3D->gravityScale = scale;
        }
    }
    if (services.physics3D != nullptr) {
        services.physics3D->SetGravityScale(id, scale);
    }
}

int ScriptRuntime::Impl::GetAngularVelocity3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const glm::vec3 omega = services.physics3D->AngularVelocity(id);
    out->x = omega.x;
    out->y = omega.y;
    out->z = omega.z;
    return 1;
}

void ScriptRuntime::Impl::SetAngularVelocity3D(EntityId id, const HykoVec3* omega) {
    if (omega == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->SetAngularVelocity(id, glm::vec3(omega->x, omega->y, omega->z));
}

void ScriptRuntime::Impl::Raycast3D(
    const HykoVec3* origin,
    const HykoVec3* translation,
    std::uint32_t maskBits,
    HykoRayHit3D* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics3D == nullptr) {
        return;
    }
    const PhysicsWorld3D::RayHit hit = services.physics3D->Raycast(
        glm::vec3(origin->x, origin->y, origin->z),
        glm::vec3(translation->x, translation->y, translation->z),
        maskBits);
    WriteRayHit3D(hit, out);
}

int ScriptRuntime::Impl::RaycastAll3D(
    const HykoVec3* origin,
    const HykoVec3* translation,
    std::uint32_t maskBits,
    HykoRayHit3D* out,
    int capacity) const {
    if (origin == nullptr || translation == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const std::vector<PhysicsWorld3D::RayHit> hits = services.physics3D->RaycastAll(
        glm::vec3(origin->x, origin->y, origin->z),
        glm::vec3(translation->x, translation->y, translation->z),
        maskBits);
    const int total = static_cast<int>(hits.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int index = 0; index < count; ++index) {
        WriteRayHit3D(hits[static_cast<std::size_t>(index)], &out[index]);
    }
    return count;
}

void ScriptRuntime::Impl::SphereCast3D(
    const HykoVec3* origin,
    float radius,
    const HykoVec3* translation,
    std::uint32_t maskBits,
    HykoRayHit3D* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics3D == nullptr) {
        return;
    }
    const PhysicsWorld3D::RayHit hit = services.physics3D->SphereCast(
        glm::vec3(origin->x, origin->y, origin->z),
        radius,
        glm::vec3(translation->x, translation->y, translation->z),
        maskBits);
    WriteRayHit3D(hit, out);
}

int ScriptRuntime::Impl::OverlapSphere3D(
    const HykoVec3* center,
    float radius,
    std::uint32_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const std::vector<EntityId> entities = services.physics3D->OverlapSphere(
        glm::vec3(center->x, center->y, center->z),
        radius,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int index = 0; index < count; ++index) {
        out[index] = entities[static_cast<std::size_t>(index)];
    }
    return count;
}

int ScriptRuntime::Impl::OverlapBox3D(
    const HykoVec3* center,
    const HykoVec3* halfExtents,
    const HykoQuat* rotation,
    std::uint32_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || halfExtents == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    glm::quat quat(1.0f, 0.0f, 0.0f, 0.0f);
    if (rotation != nullptr) {
        quat = glm::quat(rotation->w, rotation->x, rotation->y, rotation->z);
    }
    const std::vector<EntityId> entities = services.physics3D->OverlapBox(
        glm::vec3(center->x, center->y, center->z),
        glm::vec3(halfExtents->x, halfExtents->y, halfExtents->z),
        quat,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int index = 0; index < count; ++index) {
        out[index] = entities[static_cast<std::size_t>(index)];
    }
    return count;
}

void ScriptRuntime::Impl::SetGravity3D(const HykoVec3* gravity) {
    if (gravity == nullptr) {
        return;
    }
    const glm::vec3 value(gravity->x, gravity->y, gravity->z);
    if (services.scene != nullptr) {
        Physics3DSettings settings = services.scene->Physics3D();
        settings.gravity = value;
        services.scene->SetPhysics3D(settings);
    }
    if (services.physics3D != nullptr) {
        services.physics3D->SetGravity(value);
    }
}

int ScriptRuntime::Impl::GetGravity3D(HykoVec3* out) const {
    if (out == nullptr) {
        return 0;
    }
    glm::vec3 gravity(0.0f, -10.0f, 0.0f);
    if (services.physics3D != nullptr) {
        gravity = services.physics3D->Gravity();
    } else if (services.scene != nullptr) {
        gravity = services.scene->Physics3D().gravity;
    }
    out->x = gravity.x;
    out->y = gravity.y;
    out->z = gravity.z;
    return 1;
}

void ScriptRuntime::Impl::SetCharacterVelocity3D(EntityId id, const HykoVec3* velocity) {
    if (velocity == nullptr || services.physics3D == nullptr) {
        return;
    }
    services.physics3D->SetCharacterVelocity(id, glm::vec3(velocity->x, velocity->y, velocity->z));
}

int ScriptRuntime::Impl::CharacterGrounded3D(EntityId id) const {
    if (services.physics3D == nullptr) {
        return 0;
    }
    return services.physics3D->CharacterGrounded(id) ? 1 : 0;
}

int ScriptRuntime::Impl::CharacterGroundNormal3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.physics3D == nullptr) {
        return 0;
    }
    const glm::vec3 normal = services.physics3D->CharacterGroundNormal(id);
    out->x = normal.x;
    out->y = normal.y;
    out->z = normal.z;
    return 1;
}

void ScriptRuntime::Impl::ResetClock() {
    elapsedTime = 0.0f;
    lastDt = 0.0f;
    unscaledDt = 0.0f;
    timeScale = 1.0f;
    fixedAccumulator = 0.0f;
}

void ScriptRuntime::Impl::SetTimeScale(float scale) {
    if (!(scale >= 0.0f)) {
        scale = 0.0f;
    }
    timeScale = scale;
}

namespace {

glm::vec3 TransitionColor(const HykoVec3* color) {
    if (color == nullptr) {
        return glm::vec3(0.0f);
    }
    return glm::vec3(color->x, color->y, color->z);
}

glm::vec2 TransitionDirection(const HykoVec2* direction) {
    if (direction == nullptr) {
        return glm::vec2(1.0f, 0.0f);
    }
    return glm::vec2(direction->x, direction->y);
}

}  // namespace

void ScriptRuntime::Impl::FadeOut(float seconds, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->FadeOut(seconds, TransitionColor(color));
}

void ScriptRuntime::Impl::FadeIn(float seconds, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->FadeIn(seconds, TransitionColor(color));
}

void ScriptRuntime::Impl::WipeOut(float seconds, const HykoVec2* direction, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->WipeOut(seconds, TransitionDirection(direction), TransitionColor(color));
}

void ScriptRuntime::Impl::WipeIn(float seconds, const HykoVec2* direction, const HykoVec3* color) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->WipeIn(seconds, TransitionDirection(direction), TransitionColor(color));
}

void ScriptRuntime::Impl::FixedTick(float fixedDt) {
    if (!playing || services.scene == nullptr || !(fixedDt > 0.0f)) {
        return;
    }
    const float savedDt = lastDt;
    lastDt = fixedDt;
    const std::size_t count = instances.size();
    ++depth;
    for (std::size_t index = 0; index < count; ++index) {
        if (index >= instances.size()) {
            break;
        }
        LiveInstance& instance = instances[index];
        if (!instance.started || instance.object == nullptr || instance.record == nullptr ||
            instance.record->onFixedUpdate == nullptr) {
            continue;
        }
        if (Pending(instance.entity) || !IsEntityActive(instance.entity)) {
            continue;
        }
        void* object = instance.object;
        auto* onFixedUpdate = instance.record->onFixedUpdate;
        const EntityId entity = instance.entity;
        onFixedUpdate(object, &host, entity, fixedDt);
    }
    --depth;
    lastDt = savedDt;
    Flush();
}

void ScriptRuntime::Impl::WriteLog(int level, const char* message) {
    const std::string text = message != nullptr ? message : "";
    switch (level) {
    case HykoLogTrace:
        Trace("{}", text);
        break;
    case HykoLogWarn:
        Warn("{}", text);
        break;
    case HykoLogError:
        Error("{}", text);
        break;
    default:
        Info("{}", text);
        break;
    }
}

int ScriptRuntime::Impl::LoadScene(const char* id) {
    if (!playing || services.scene == nullptr || id == nullptr || id[0] == '\0') {
        return 0;
    }
    pendingSceneSwitches.emplace_back(id);
    return 1;
}

void ScriptRuntime::Impl::DontDestroy(EntityId id) {
    if (!playing || services.scene == nullptr || id == kNullEntity) {
        return;
    }
    (void)services.scene->SetPersistent(id, true);
}

std::size_t ScriptRuntime::Impl::ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor) {
    if (!playing || services.scene == nullptr || pendingSceneSwitches.empty()) {
        return 0;
    }

    std::size_t applied = 0;
    maxLoads = std::max<std::size_t>(1, maxLoads);

    SceneAssetLookup assets;
    if (services.spriteFromId) {
        assets.spriteFromId = services.spriteFromId;
    }
    if (services.meshFromId) {
        assets.meshFromId = services.meshFromId;
    }
    if (services.textureFromId) {
        assets.textureFromId = services.textureFromId;
    }
    if (services.shaderFromPaths) {
        assets.shaderFromPaths = services.shaderFromPaths;
    }

    while (applied < maxLoads && !pendingSceneSwitches.empty()) {
        const std::string id = std::move(pendingSceneSwitches.front());
        pendingSceneSwitches.erase(pendingSceneSwitches.begin());

        if (!services.resolve || id.empty()) {
            continue;
        }
        const std::filesystem::path path = services.resolve(id);

        Scene incoming;
        glm::vec4 incomingClearColor = clearColor;
        if (!hyko::LoadScene(incoming, path, assets, incomingClearColor)) {
            // Keep the existing scene.
            continue;
        }

        services.scene->ReplaceKeepingPersistent(std::move(incoming));
        clearColor = incomingClearColor;
        debugOverlay.Clear();

        // Reconcile live behavior instances with the new scene.
        if (!instances.empty()) {
            std::vector<LiveInstance> doomed;
            std::vector<EntityId> removedEntities;
            doomed.reserve(instances.size());
            for (auto it = instances.begin(); it != instances.end();) {
                EntityId entity = it->entity;
                const Entity* sceneEntity = services.scene->Find(entity);
                const bool alive = sceneEntity != nullptr && FindScript(*sceneEntity, it->behavior) != nullptr;
                if (alive) {
                    ++it;
                    continue;
                }
                removedEntities.push_back(entity);
                doomed.push_back(*it);
                it = instances.erase(it);
            }
            for (EntityId entity : removedEntities) {
                ForgetOverlaps(entity);
                if (services.physics != nullptr) {
                    services.physics->Forget(entity);
                }
                if (services.physics3D != nullptr) {
                    services.physics3D->Forget(entity);
                }
            }
            if (!doomed.empty()) {
                Release(std::move(doomed), true);
            }
        }

        CreateMissing();
        Flush();
        ++applied;
    }

    return applied;
}

namespace {

bool ValidSlotName(const char* slot) {
    if (slot == nullptr || slot[0] == '\0') {
        return false;
    }
    for (const char* c = slot; *c != '\0'; ++c) {
        if (*c == '/' || *c == '\\') {
            return false;
        }
    }
    return true;
}

}  // namespace

void ScriptRuntime::Impl::SetProgressBool(const char* key, int value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    progress.SetBool(key, value != 0);
}

void ScriptRuntime::Impl::SetProgressInt(const char* key, int value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    progress.SetInt(key, value);
}

void ScriptRuntime::Impl::SetProgressFloat(const char* key, float value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    progress.SetFloat(key, value);
}

void ScriptRuntime::Impl::SetProgressVec2(const char* key, const HykoVec2* value) {
    if (key == nullptr || key[0] == '\0' || value == nullptr) {
        return;
    }
    progress.SetVec2(key, glm::vec2(value->x, value->y));
}

void ScriptRuntime::Impl::SetProgressString(const char* key, const char* value) {
    if (key == nullptr || key[0] == '\0') {
        return;
    }
    const char* text = value != nullptr ? value : "";
    progress.SetString(key, text);
}

int ScriptRuntime::Impl::GetProgressBool(const char* key, int fallback) const {
    if (key == nullptr || key[0] == '\0') {
        return fallback != 0;
    }
    return progress.GetBool(key, fallback != 0) ? 1 : 0;
}

int ScriptRuntime::Impl::GetProgressInt(const char* key, int fallback) const {
    if (key == nullptr || key[0] == '\0') {
        return fallback;
    }
    return progress.GetInt(key, fallback);
}

float ScriptRuntime::Impl::GetProgressFloat(const char* key, float fallback) const {
    if (key == nullptr || key[0] == '\0') {
        return fallback;
    }
    return progress.GetFloat(key, fallback);
}

void ScriptRuntime::Impl::GetProgressVec2(const char* key, HykoVec2* out, const HykoVec2* fallback) const {
    if (key == nullptr || key[0] == '\0' || out == nullptr) {
        return;
    }
    const glm::vec2 fb = fallback != nullptr ? glm::vec2(fallback->x, fallback->y) : glm::vec2(0.0f);
    const glm::vec2 value = progress.GetVec2(key, fb);
    out->x = value.x;
    out->y = value.y;
}

const char* ScriptRuntime::Impl::GetProgressString(const char* key, const char* fallback) {
    const std::string fallbackText = fallback != nullptr ? std::string(fallback) : std::string();
    const std::string keyText = key != nullptr ? std::string(key) : std::string();
    scratch = progress.GetString(keyText, fallbackText);
    return scratch.c_str();
}

int ScriptRuntime::Impl::SaveGame(const char* slot) {
    if (!playing || !services.saveSlotPath || !ValidSlotName(slot)) {
        return 0;
    }
    const std::filesystem::path file = services.saveSlotPath(slot);
    return progress.Save(file) ? 1 : 0;
}

int ScriptRuntime::Impl::LoadGame(const char* slot) {
    if (!playing || !services.saveSlotPath || !ValidSlotName(slot)) {
        return 0;
    }
    const std::filesystem::path file = services.saveSlotPath(slot);
    return progress.Load(file) ? 1 : 0;
}

EntityId ScriptRuntime::Impl::CreateEntity(const char* name, EntityId parent) {
    if (services.scene == nullptr) {
        return kNullEntity;
    }
    return services.scene->CreateEntity(name != nullptr ? name : "", parent);
}

void ScriptRuntime::Impl::DestroyEntity(EntityId id) {
    if (depth > 0) {
        if (!Pending(id)) {
            pendingDestroy.push_back(id);
        }
        return;
    }
    DestroyNow(id);
}

EntityId ScriptRuntime::Impl::FindEntity(const char* name) {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return kNullEntity;
    }
    const std::string_view wanted(name);
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.name == wanted) {
            return entity.id;
        }
    }
    return kNullEntity;
}

const char* ScriptRuntime::Impl::EntityName(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr) {
            scratch = entity->name;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetEntityName(EntityId id, const char* name) {
    if (services.scene != nullptr && name != nullptr) {
        services.scene->Rename(id, name);
    }
}

int ScriptRuntime::Impl::GetPosition(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->position.x;
    out->y = entity->transform->position.y;
    return 1;
}

void ScriptRuntime::Impl::SetPosition(EntityId id, const HykoVec2* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->position.x = value->x;
        entity->transform->position.y = value->y;
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetRotation(EntityId id, float* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    *out = entity->transform->ZRadians();
    return 1;
}

void ScriptRuntime::Impl::SetRotation(EntityId id, float radians) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->rotation = glm::angleAxis(radians, glm::vec3(0.0f, 0.0f, 1.0f));
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetScale(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->scale.x;
    out->y = entity->transform->scale.y;
    return 1;
}

void ScriptRuntime::Impl::SetScale(EntityId id, const HykoVec2* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->scale.x = value->x;
        entity->transform->scale.y = value->y;
    }
}

int ScriptRuntime::Impl::GetWorldPosition(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    if (services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.position.x;
    out->y = world.position.y;
    return 1;
}

int ScriptRuntime::Impl::GetPosition3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->position.x;
    out->y = entity->transform->position.y;
    out->z = entity->transform->position.z;
    return 1;
}

void ScriptRuntime::Impl::SetPosition3D(EntityId id, const HykoVec3* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->position = glm::vec3(value->x, value->y, value->z);
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetRotation3D(EntityId id, HykoQuat* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->w = entity->transform->rotation.w;
    out->x = entity->transform->rotation.x;
    out->y = entity->transform->rotation.y;
    out->z = entity->transform->rotation.z;
    return 1;
}

void ScriptRuntime::Impl::SetRotation3D(EntityId id, const HykoQuat* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        const glm::quat q(value->w, value->x, value->y, value->z);
        const float lenSq = glm::dot(q, q);
        entity->transform->rotation = lenSq > 1e-12f ? glm::normalize(q) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        TouchBodies(id);
    }
}

int ScriptRuntime::Impl::GetScale3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->transform) {
        return 0;
    }
    out->x = entity->transform->scale.x;
    out->y = entity->transform->scale.y;
    out->z = entity->transform->scale.z;
    return 1;
}

void ScriptRuntime::Impl::SetScale3D(EntityId id, const HykoVec3* value) {
    if (value == nullptr || services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->transform) {
        entity->transform->scale = glm::vec3(value->x, value->y, value->z);
    }
}

int ScriptRuntime::Impl::GetWorldPosition3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.position.x;
    out->y = world.position.y;
    out->z = world.position.z;
    return 1;
}

int ScriptRuntime::Impl::GetWorldRotation3D(EntityId id, HykoQuat* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->w = world.rotation.w;
    out->x = world.rotation.x;
    out->y = world.rotation.y;
    out->z = world.rotation.z;
    return 1;
}

int ScriptRuntime::Impl::GetWorldScale3D(EntityId id, HykoVec3* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.scale.x;
    out->y = world.scale.y;
    out->z = world.scale.z;
    return 1;
}

const char* ScriptRuntime::Impl::SpritePath(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->sprite) {
            scratch = entity->sprite->spritePath;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetSpritePath(EntityId id, const char* path) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    const std::string text = path != nullptr ? path : "";
    if (!entity->sprite && text.empty()) {
        return;
    }
    if (!entity->sprite) {
        services.scene->AddComponent(id, ComponentType::Sprite);
        entity = services.scene->Find(id);
        if (entity == nullptr || !entity->sprite) {
            return;
        }
    }
    entity->sprite->spritePath = text;
    entity->sprite->asset = {};
    if (!text.empty() && services.spriteFromId) {
        entity->sprite->asset = services.spriteFromId(text);
    }
}

int ScriptRuntime::Impl::ActionHeld(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0;
    }
    return services.actions->IsActionHeld(name) ? 1 : 0;
}

int ScriptRuntime::Impl::ActionPressed(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0;
    }
    return services.actions->IsActionPressed(name) ? 1 : 0;
}

int ScriptRuntime::Impl::ActionReleased(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0;
    }
    return services.actions->IsActionReleased(name) ? 1 : 0;
}

float ScriptRuntime::Impl::ActionValue(const char* name) const {
    if (services.actions == nullptr || name == nullptr) {
        return 0.0f;
    }
    return services.actions->ActionValue(name);
}

void ScriptRuntime::Impl::ReadPointer(HykoPointer* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (services.scene == nullptr) {
        return;
    }
    const ViewportPointer& pointer = services.scene->Pointer();
    out->over = pointer.over ? 1 : 0;
    out->worldX = pointer.world.x;
    out->worldY = pointer.world.y;
    out->left = pointer.left ? 1 : 0;
    out->right = pointer.right ? 1 : 0;
    out->middle = pointer.middle ? 1 : 0;
    out->scrollY = pointer.scrollY;
}

EntityId ScriptRuntime::Impl::Instantiate(const char* path, const HykoVec2* position) {
    if (!services.instantiate || path == nullptr || position == nullptr) {
        return kNullEntity;
    }
    const EntityId id = services.instantiate(path, Vec2{position->x, position->y});
    CreateMissing();
    return id;
}

std::filesystem::path ScriptRuntime::Impl::ResolveAssetPath(const char* path) const {
    if (path == nullptr || path[0] == '\0') {
        return {};
    }
    if (services.resolve) {
        return services.resolve(path);
    }
    return std::filesystem::path(path);
}

namespace {

bool BusFromScript(int bus, AudioBus& out) {
    switch (bus) {
    case static_cast<int>(AudioBus::Master):
        out = AudioBus::Master;
        return true;
    case static_cast<int>(AudioBus::Music):
        out = AudioBus::Music;
        return true;
    case static_cast<int>(AudioBus::Sfx):
        out = AudioBus::Sfx;
        return true;
    default:
        return false;
    }
}

}  // namespace

void ScriptRuntime::Impl::PlaySound(const char* path, float volume) {
    if (services.resources == nullptr || services.audio == nullptr) {
        return;
    }
    const std::filesystem::path file = ResolveAssetPath(path);
    if (file.empty()) {
        return;
    }
    const SoundHandle handle = services.resources->LoadSound(file);
    const Sound* sound = services.resources->Get(handle);
    if (sound != nullptr) {
        services.audio->Play(*sound, volume, path);
    }
}

std::uint64_t ScriptRuntime::Impl::PlayMusic(const char* path, float volume, int loop) {
    if (services.audio == nullptr) {
        return 0;
    }
    const std::filesystem::path file = ResolveAssetPath(path);
    if (file.empty()) {
        return 0;
    }
    return services.audio->PlayStream(file, volume, loop != 0).Pack();
}

std::uint64_t ScriptRuntime::Impl::CrossfadeMusic(const char* path, float seconds, float volume) {
    if (services.audio == nullptr) {
        return 0;
    }
    const std::filesystem::path file = ResolveAssetPath(path);
    if (file.empty()) {
        return 0;
    }
    return services.audio->CrossfadeMusic(file, seconds, volume).Pack();
}

void ScriptRuntime::Impl::FadeOutVoice(std::uint64_t voice, float seconds) {
    if (services.audio != nullptr) {
        services.audio->FadeOut(VoiceHandle::Unpack(voice), seconds);
    }
}

void ScriptRuntime::Impl::StopVoice(std::uint64_t voice) {
    if (services.audio != nullptr) {
        services.audio->Stop(VoiceHandle::Unpack(voice));
    }
}

void ScriptRuntime::Impl::PauseVoice(std::uint64_t voice) {
    if (services.audio != nullptr) {
        services.audio->Pause(VoiceHandle::Unpack(voice));
    }
}

void ScriptRuntime::Impl::ResumeVoice(std::uint64_t voice) {
    if (services.audio != nullptr) {
        services.audio->Resume(VoiceHandle::Unpack(voice));
    }
}

void ScriptRuntime::Impl::SetVoiceVolume(std::uint64_t voice, float volume) {
    if (services.audio != nullptr) {
        services.audio->SetVolume(VoiceHandle::Unpack(voice), volume);
    }
}

void ScriptRuntime::Impl::SetVoicePitch(std::uint64_t voice, float pitch) {
    if (services.audio != nullptr) {
        services.audio->SetPitch(VoiceHandle::Unpack(voice), pitch);
    }
}

void ScriptRuntime::Impl::SetVoicePan(std::uint64_t voice, float pan) {
    if (services.audio != nullptr) {
        services.audio->SetPan(VoiceHandle::Unpack(voice), pan);
    }
}

void ScriptRuntime::Impl::SetVoiceLooping(std::uint64_t voice, int loop) {
    if (services.audio != nullptr) {
        services.audio->SetLooping(VoiceHandle::Unpack(voice), loop != 0);
    }
}

void ScriptRuntime::Impl::SetAudioBusVolume(int bus, float volume) {
    AudioBus decoded;
    if (services.audio != nullptr && BusFromScript(bus, decoded)) {
        services.audio->SetBusVolume(decoded, volume);
    }
}

float ScriptRuntime::Impl::AudioBusVolume(int bus) const {
    AudioBus decoded;
    if (services.audio == nullptr || !BusFromScript(bus, decoded)) {
        return 1.0f;
    }
    return services.audio->BusVolume(decoded);
}

void ScriptRuntime::Impl::SetAudioBusMuted(int bus, int muted) {
    AudioBus decoded;
    if (services.audio != nullptr && BusFromScript(bus, decoded)) {
        services.audio->SetBusMuted(decoded, muted != 0);
    }
}

int ScriptRuntime::Impl::AudioBusMuted(int bus) const {
    AudioBus decoded;
    if (services.audio == nullptr || !BusFromScript(bus, decoded)) {
        return 0;
    }
    return services.audio->BusMuted(decoded) ? 1 : 0;
}

int ScriptRuntime::Impl::SaveAudioSettings() {
    if (services.audio == nullptr || !services.audioSettingsPath) {
        return 0;
    }
    const std::filesystem::path path = services.audioSettingsPath();
    if (path.empty()) {
        return 0;
    }
    return services.audio->SaveBuses(path) ? 1 : 0;
}

int ScriptRuntime::Impl::LoadAudioSettings() {
    if (services.audio == nullptr || !services.audioSettingsPath) {
        return 0;
    }
    const std::filesystem::path path = services.audioSettingsPath();
    if (path.empty()) {
        return 0;
    }
    return services.audio->LoadBuses(path) ? 1 : 0;
}

static AnimatorParameter* FindAnimatorParameter(Entity* entity, const char* name) {
    if (entity == nullptr || !entity->animator || name == nullptr) {
        return nullptr;
    }
    for (AnimatorParameter& parameter : entity->animator->parameters) {
        if (parameter.name == name) {
            return &parameter;
        }
    }
    return nullptr;
}

void ScriptRuntime::Impl::SetBool(EntityId id, const char* name, int value) {
    if (services.scene == nullptr) {
        return;
    }
    AnimatorParameter* parameter = FindAnimatorParameter(services.scene->Find(id), name);
    if (parameter != nullptr && parameter->type == AnimatorParamType::Bool) {
        parameter->boolean = value != 0;
    }
}

void ScriptRuntime::Impl::SetFloat(EntityId id, const char* name, float value) {
    if (services.scene == nullptr) {
        return;
    }
    AnimatorParameter* parameter = FindAnimatorParameter(services.scene->Find(id), name);
    if (parameter != nullptr && parameter->type == AnimatorParamType::Float) {
        parameter->number = value;
    }
}

void ScriptRuntime::Impl::SetTrigger(EntityId id, const char* name) {
    if (services.scene == nullptr) {
        return;
    }
    AnimatorParameter* parameter = FindAnimatorParameter(services.scene->Find(id), name);
    if (parameter != nullptr && parameter->type == AnimatorParamType::Trigger) {
        parameter->trigger = true;
    }
}

int ScriptRuntime::Impl::GetBool(EntityId id, const char* name) {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->animator || name == nullptr) {
        return 0;
    }
    for (const AnimatorParameter& parameter : entity->animator->parameters) {
        if (parameter.name == name && parameter.type == AnimatorParamType::Bool) {
            return parameter.boolean ? 1 : 0;
        }
    }
    return 0;
}

float ScriptRuntime::Impl::GetFloat(EntityId id, const char* name) {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->animator || name == nullptr) {
        return 0.0f;
    }
    for (const AnimatorParameter& parameter : entity->animator->parameters) {
        if (parameter.name == name && parameter.type == AnimatorParamType::Float) {
            return parameter.number;
        }
    }
    return 0.0f;
}

const char* ScriptRuntime::Impl::AnimatorState(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->animator) {
            scratch = entity->animator->current;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetVelocity(EntityId id, const HykoVec2* value) {
    if (value == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->SetVelocity(id, glm::vec2(value->x, value->y));
}

int ScriptRuntime::Impl::GetVelocity(EntityId id, HykoVec2* out) {
    if (out == nullptr || services.physics == nullptr) {
        return 0;
    }
    const glm::vec2 velocity = services.physics->Velocity(id);
    out->x = velocity.x;
    out->y = velocity.y;
    return 1;
}

void ScriptRuntime::Impl::Raycast(const HykoVec2* origin, const HykoVec2* translation, HykoRayHit* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics == nullptr) {
        return;
    }
    const PhysicsWorld::RayHit hit = services.physics->Raycast(
        glm::vec2(origin->x, origin->y),
        glm::vec2(translation->x, translation->y));
    out->hit = hit.hit ? 1 : 0;
    out->entity = hit.entity;
    out->x = hit.point.x;
    out->y = hit.point.y;
    out->nx = hit.normal.x;
    out->ny = hit.normal.y;
    out->fraction = hit.fraction;
}

void ScriptRuntime::Impl::SetGravity2D(const HykoVec2* gravity) {
    if (gravity == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->SetGravity(glm::vec2(gravity->x, gravity->y));
}

void ScriptRuntime::Impl::AddCameraShake(EntityId camera, float trauma) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->AddCameraShake(camera, trauma);
}

void ScriptRuntime::Impl::SetCameraFollowTarget(EntityId camera, EntityId target) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* cam = camera != kNullEntity ? services.scene->Find(camera) : nullptr;
    if (cam == nullptr) {
        if (const Entity* primary = services.scene->PrimaryCamera()) {
            cam = services.scene->Find(primary->id);
        }
    }
    if (cam == nullptr || !cam->camera2D) {
        return;
    }
    cam->camera2D->followTarget = target;
}

void ScriptRuntime::Impl::SetCameraBounds(EntityId camera, const HykoVec2* min, const HykoVec2* max, int enabled) {
    if (services.scene == nullptr || min == nullptr || max == nullptr) {
        return;
    }
    Entity* cam = camera != kNullEntity ? services.scene->Find(camera) : nullptr;
    if (cam == nullptr) {
        if (const Entity* primary = services.scene->PrimaryCamera()) {
            cam = services.scene->Find(primary->id);
        }
    }
    if (cam == nullptr || !cam->camera2D) {
        return;
    }
    cam->camera2D->clampToBounds = enabled != 0;
    cam->camera2D->boundsMin = glm::vec2(min->x, min->y);
    cam->camera2D->boundsMax = glm::vec2(max->x, max->y);
}

void ScriptRuntime::Impl::SetCameraPixelPerfect(EntityId camera, int enabled, float pixelsPerUnit) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* cam = camera != kNullEntity ? services.scene->Find(camera) : nullptr;
    if (cam == nullptr) {
        if (const Entity* primary = services.scene->PrimaryCamera()) {
            cam = services.scene->Find(primary->id);
        }
    }
    if (cam == nullptr || !cam->camera2D) {
        return;
    }
    cam->camera2D->pixelPerfect = enabled != 0;
    if (pixelsPerUnit > 0.0f) {
        cam->camera2D->pixelsPerUnit = pixelsPerUnit;
    }
}

void ScriptRuntime::Impl::SetLight2DColor(EntityId id, const HykoVec3* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->light2D) {
        return;
    }
    entity->light2D->color = glm::vec3(color->x, color->y, color->z);
}

void ScriptRuntime::Impl::SetLight2DIntensity(EntityId id, float intensity) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->light2D) {
        return;
    }
    entity->light2D->intensity = std::max(0.0f, intensity);
}

void ScriptRuntime::Impl::SetLight2DRadius(EntityId id, float radius) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->light2D) {
        return;
    }
    entity->light2D->radius = std::max(0.0f, radius);
}

void ScriptRuntime::Impl::SetAmbientLight2D(const HykoVec3* color, float intensity, int enabled) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Lighting2DSettings settings = services.scene->Lighting2D();
    settings.ambientColor = glm::vec3(color->x, color->y, color->z);
    settings.ambientIntensity = std::max(0.0f, intensity);
    settings.enabled = enabled != 0;
    services.scene->SetLighting2D(settings);
}

int ScriptRuntime::Impl::GetGravity2D(HykoVec2* out) const {
    if (out == nullptr || services.physics == nullptr) {
        return 0;
    }
    const glm::vec2 g = services.physics->Gravity();
    out->x = g.x;
    out->y = g.y;
    return 1;
}

void ScriptRuntime::Impl::RaycastMasked2D(
    const HykoVec2* origin,
    const HykoVec2* translation,
    std::uint64_t maskBits,
    HykoRayHit* out) const {
    if (out == nullptr) {
        return;
    }
    *out = {};
    if (origin == nullptr || translation == nullptr || services.physics == nullptr) {
        return;
    }
    const PhysicsWorld::RayHit hit = services.physics->Raycast(
        glm::vec2(origin->x, origin->y),
        glm::vec2(translation->x, translation->y),
        maskBits);
    out->hit = hit.hit ? 1 : 0;
    out->entity = hit.entity;
    out->x = hit.point.x;
    out->y = hit.point.y;
    out->nx = hit.normal.x;
    out->ny = hit.normal.y;
    out->fraction = hit.fraction;
}

int ScriptRuntime::Impl::RaycastAll2D(
    const HykoVec2* origin,
    const HykoVec2* translation,
    std::uint64_t maskBits,
    HykoRayHit* out,
    int capacity) const {
    if (origin == nullptr || translation == nullptr || services.physics == nullptr) {
        return 0;
    }
    const std::vector<PhysicsWorld::RayHit> hits = services.physics->RaycastAll(
        glm::vec2(origin->x, origin->y),
        glm::vec2(translation->x, translation->y),
        maskBits);
    const int total = static_cast<int>(hits.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int i = 0; i < count; ++i) {
        const PhysicsWorld::RayHit& hit = hits[static_cast<std::size_t>(i)];
        out[i].hit = hit.hit ? 1 : 0;
        out[i].entity = hit.entity;
        out[i].x = hit.point.x;
        out[i].y = hit.point.y;
        out[i].nx = hit.normal.x;
        out[i].ny = hit.normal.y;
        out[i].fraction = hit.fraction;
    }
    return count;
}

int ScriptRuntime::Impl::OverlapCircle2D(
    const HykoVec2* center,
    float radius,
    std::uint64_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || services.physics == nullptr) {
        return 0;
    }
    const std::vector<EntityId> entities = services.physics->OverlapCircle(
        glm::vec2(center->x, center->y),
        radius,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int i = 0; i < count; ++i) {
        out[i] = entities[static_cast<std::size_t>(i)];
    }
    return count;
}

int ScriptRuntime::Impl::OverlapBox2D(
    const HykoVec2* center,
    const HykoVec2* halfExtents,
    float angleRadians,
    std::uint64_t maskBits,
    EntityId* out,
    int capacity) const {
    if (center == nullptr || halfExtents == nullptr || services.physics == nullptr) {
        return 0;
    }
    const std::vector<EntityId> entities = services.physics->OverlapBox(
        glm::vec2(center->x, center->y),
        glm::vec2(halfExtents->x, halfExtents->y),
        angleRadians,
        maskBits);
    const int total = static_cast<int>(entities.size());
    if (out == nullptr || capacity <= 0) {
        return total;
    }
    const int count = std::min(total, capacity);
    for (int i = 0; i < count; ++i) {
        out[i] = entities[static_cast<std::size_t>(i)];
    }
    return count;
}

int ScriptRuntime::Impl::UiClicked(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->clicked ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiText(EntityId id, const char* text) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->text = text != nullptr ? text : "";
    }
}

void ScriptRuntime::Impl::SetText(EntityId id, const char* text) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->text) {
        entity->text->text = text != nullptr ? text : "";
    }
}

const char* ScriptRuntime::Impl::GetText(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->text) {
            scratch = entity->text->text;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::DebugLine(const HykoVec3* start, const HykoVec3* end, const HykoColor* color, float duration) {
    if (!playing || start == nullptr || end == nullptr) {
        return;
    }
    debugOverlay.Line(OverlayPoint(*start), OverlayPoint(*end), OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugRect(
    const HykoVec2* center,
    const HykoVec2* halfExtents,
    float rotationRadians,
    const HykoColor* color,
    float duration) {
    if (!playing || center == nullptr || halfExtents == nullptr) {
        return;
    }
    debugOverlay.Rect(glm::vec2(center->x, center->y), glm::vec2(halfExtents->x, halfExtents->y), rotationRadians, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugCircle(const HykoVec3* center, float radius, const HykoColor* color, float duration) {
    if (!playing || center == nullptr) {
        return;
    }
    debugOverlay.Circle(OverlayPoint(*center), radius, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugBox(
    const HykoVec3* center,
    const HykoVec3* halfExtents,
    const HykoQuat* rotation,
    const HykoColor* color,
    float duration) {
    if (!playing || center == nullptr || halfExtents == nullptr) {
        return;
    }
    glm::quat orient(1.0f, 0.0f, 0.0f, 0.0f);
    if (rotation != nullptr) {
        orient.w = rotation->w;
        orient.x = rotation->x;
        orient.y = rotation->y;
        orient.z = rotation->z;
    }
    debugOverlay.Box(OverlayPoint(*center), OverlayPoint(*halfExtents), orient, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::DebugSphere(const HykoVec3* center, float radius, const HykoColor* color, float duration) {
    if (!playing || center == nullptr) {
        return;
    }
    debugOverlay.Sphere(OverlayPoint(*center), radius, OverlayColor(color), duration);
}

void ScriptRuntime::Impl::SetUiValue(EntityId id, float value) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->value = value;
    }
}

const char* ScriptRuntime::Impl::GetUiText(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->ui) {
            scratch = entity->ui->text;
        }
    }
    return scratch.c_str();
}

float ScriptRuntime::Impl::GetUiValue(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui ? entity->ui->value : 0.0f;
}

int ScriptRuntime::Impl::UiHovered(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->hovered ? 1 : 0;
}

int ScriptRuntime::Impl::UiFocused(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->ui && entity->ui->focused ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiColor(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->color = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

void ScriptRuntime::Impl::SetUiFill(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->fill = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

void ScriptRuntime::Impl::SetUiVisible(EntityId id, int visible) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->visible = visible != 0;
    }
}

int ScriptRuntime::Impl::UiVisible(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    return services.scene->IsUiVisible(id) ? 1 : 0;
}

void ScriptRuntime::Impl::SetUiTextColor(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->ui) {
        entity->ui->textColor = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

int ScriptRuntime::Impl::EntityExists(EntityId id) const {
    if (services.scene == nullptr || id == kNullEntity) {
        return 0;
    }
    return services.scene->Find(id) != nullptr ? 1 : 0;
}

bool ScriptRuntime::Impl::IsEntityActive(EntityId id) const {
    if (services.scene == nullptr || id == kNullEntity) {
        return false;
    }
    return services.scene->IsActiveInHierarchy(id);
}

void ScriptRuntime::Impl::SetActive(EntityId id, int active) {
    if (services.scene == nullptr) {
        return;
    }
    services.scene->SetActive(id, active != 0);
    if (playing && active != 0 && depth == 0) {
        Flush();
    }
}

int ScriptRuntime::Impl::IsActiveSelf(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->active ? 1 : 0;
}

int ScriptRuntime::Impl::IsActive(EntityId id) const {
    return IsEntityActive(id) ? 1 : 0;
}

const char* ScriptRuntime::Impl::EntityTag(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr) {
            scratch = entity->tag;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetEntityTag(EntityId id, const char* tag) {
    if (services.scene != nullptr) {
        services.scene->SetTag(id, tag != nullptr ? tag : "");
    }
}

int ScriptRuntime::Impl::HasTag(EntityId id, const char* tag) const {
    if (services.scene == nullptr || tag == nullptr || tag[0] == '\0') {
        return 0;
    }
    return services.scene->HasTag(id, tag) ? 1 : 0;
}

int ScriptRuntime::Impl::FindByTagCount(const char* tag) const {
    if (services.scene == nullptr || tag == nullptr || tag[0] == '\0') {
        return 0;
    }
    const std::string_view wanted(tag);
    int count = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.tag == wanted) {
            ++count;
        }
    }
    return count;
}

EntityId ScriptRuntime::Impl::FindByTagAt(const char* tag, int index) const {
    if (services.scene == nullptr || tag == nullptr || tag[0] == '\0' || index < 0) {
        return kNullEntity;
    }
    const std::string_view wanted(tag);
    int seen = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.tag == wanted) {
            if (seen == index) {
                return entity.id;
            }
            ++seen;
        }
    }
    return kNullEntity;
}

EntityId ScriptRuntime::Impl::GetParent(EntityId id) const {
    if (services.scene == nullptr) {
        return kNullEntity;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr ? entity->parent : kNullEntity;
}

int ScriptRuntime::Impl::SetParent(EntityId id, EntityId parent) {
    if (services.scene == nullptr) {
        return 0;
    }
    return services.scene->Reparent(id, parent) ? 1 : 0;
}

int ScriptRuntime::Impl::ChildCount(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    return static_cast<int>(services.scene->Children(id).size());
}

EntityId ScriptRuntime::Impl::ChildAt(EntityId id, int index) const {
    if (services.scene == nullptr || index < 0) {
        return kNullEntity;
    }
    const std::vector<EntityId> children = services.scene->Children(id);
    const auto idx = static_cast<std::size_t>(index);
    return idx < children.size() ? children[idx] : kNullEntity;
}

int ScriptRuntime::Impl::FindEntitiesCount(const char* name) const {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    const std::string_view wanted(name);
    int count = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.name == wanted) {
            ++count;
        }
    }
    return count;
}

EntityId ScriptRuntime::Impl::FindEntitiesAt(const char* name, int index) const {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0' || index < 0) {
        return kNullEntity;
    }
    const std::string_view wanted(name);
    int seen = 0;
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.name == wanted) {
            if (seen == index) {
                return entity.id;
            }
            ++seen;
        }
    }
    return kNullEntity;
}

int ScriptRuntime::Impl::GetWorldRotation(EntityId id, float* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    *out = services.scene->GetWorldTransform(id).ZRadians();
    return 1;
}

int ScriptRuntime::Impl::GetWorldScale(EntityId id, HykoVec2* out) const {
    if (out == nullptr || services.scene == nullptr || services.scene->Find(id) == nullptr) {
        return 0;
    }
    const Scene::WorldTransform world = services.scene->GetWorldTransform(id);
    out->x = world.scale.x;
    out->y = world.scale.y;
    return 1;
}

int ScriptRuntime::Impl::HasComponent(EntityId id, int type) const {
    if (services.scene == nullptr || !ValidComponentType(type)) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    switch (static_cast<ComponentType>(type)) {
    case ComponentType::Transform:
        return entity->transform.has_value() ? 1 : 0;
    case ComponentType::Sprite:
        return entity->sprite.has_value() ? 1 : 0;
    case ComponentType::Tilemap:
        return entity->tilemap.has_value() ? 1 : 0;
    case ComponentType::BoxCollider:
        return entity->collider.has_value() ? 1 : 0;
    case ComponentType::Rigidbody:
        return entity->rigidbody.has_value() ? 1 : 0;
    case ComponentType::Animator:
        return entity->animator.has_value() ? 1 : 0;
    case ComponentType::Ui:
        return entity->ui.has_value() ? 1 : 0;
    case ComponentType::Camera:
        return entity->camera.has_value() ? 1 : 0;
    case ComponentType::ParticleEmitter:
        return entity->particles.has_value() ? 1 : 0;
    case ComponentType::Shape:
        return entity->shape.has_value() ? 1 : 0;
    case ComponentType::Mesh:
        return entity->mesh.has_value() ? 1 : 0;
    case ComponentType::Material:
        return entity->material.has_value() ? 1 : 0;
    case ComponentType::AudioSource:
        return entity->audioSource.has_value() ? 1 : 0;
    case ComponentType::CircleCollider2D:
        return entity->circleCollider.has_value() ? 1 : 0;
    case ComponentType::CapsuleCollider2D:
        return entity->capsuleCollider.has_value() ? 1 : 0;
    case ComponentType::PolygonCollider2D:
        return entity->polygonCollider.has_value() ? 1 : 0;
    case ComponentType::Joint2D:
        return entity->joint2D.has_value() ? 1 : 0;
    case ComponentType::Camera2DController:
        return entity->camera2D.has_value() ? 1 : 0;
    case ComponentType::Light2D:
        return entity->light2D.has_value() ? 1 : 0;
    case ComponentType::ShadowCaster2D:
        return entity->shadowCaster2D.has_value() ? 1 : 0;
    case ComponentType::BoxCollider3D:
        return entity->boxCollider3D.has_value() ? 1 : 0;
    case ComponentType::SphereCollider3D:
        return entity->sphereCollider3D.has_value() ? 1 : 0;
    case ComponentType::CapsuleCollider3D:
        return entity->capsuleCollider3D.has_value() ? 1 : 0;
    case ComponentType::ConvexHullCollider3D:
        return entity->convexHullCollider3D.has_value() ? 1 : 0;
    case ComponentType::MeshCollider3D:
        return entity->meshCollider3D.has_value() ? 1 : 0;
    case ComponentType::Rigidbody3D:
        return entity->rigidbody3D.has_value() ? 1 : 0;
    case ComponentType::Joint3D:
        return entity->joint3D.has_value() ? 1 : 0;
    case ComponentType::CharacterController3D:
        return entity->character3D.has_value() ? 1 : 0;
    case ComponentType::Light3D:
        return entity->light3D.has_value() ? 1 : 0;
    case ComponentType::Skybox:
        return entity->skybox.has_value() ? 1 : 0;
    case ComponentType::Camera3DController:
        return entity->camera3D.has_value() ? 1 : 0;
    case ComponentType::Text:
        return entity->text.has_value() ? 1 : 0;
    }
    return 0;
}

int ScriptRuntime::Impl::AddComponent(EntityId id, int type) {
    if (services.scene == nullptr || !ValidComponentType(type)) {
        return 0;
    }
    return services.scene->AddComponent(id, static_cast<ComponentType>(type)) ? 1 : 0;
}

int ScriptRuntime::Impl::RemoveComponent(EntityId id, int type) {
    if (services.scene == nullptr || !ValidComponentType(type)) {
        return 0;
    }
    return services.scene->RemoveComponent(id, static_cast<ComponentType>(type)) ? 1 : 0;
}

int ScriptRuntime::Impl::HasBehaviorOn(EntityId id, const char* name) const {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && FindScript(*entity, name) != nullptr ? 1 : 0;
}

int ScriptRuntime::Impl::AddBehaviorOn(EntityId id, const char* name) {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    ScriptComponent component;
    component.behavior = name;
    const BehaviorRecord* record = FindRecord(name);
    if (record != nullptr && record->create != nullptr && record->destroy != nullptr) {
        if (void* object = record->create()) {
            for (const FieldRecord& field : record->fields) {
                if (field.get == nullptr) {
                    continue;
                }
                HykoValue value{};
                field.get(object, &value);
                value.type = field.type;
                component.fields.push_back(FromValue(field.name, value));
            }
            record->destroy(object);
        }
    }
    if (!services.scene->AddScript(id, std::move(component))) {
        return 0;
    }
    if (playing) {
        CreateMissing();
        if (depth == 0) {
            Flush();
        }
    }
    return 1;
}

int ScriptRuntime::Impl::RemoveBehaviorOn(EntityId id, const char* name) {
    if (services.scene == nullptr || name == nullptr || name[0] == '\0') {
        return 0;
    }
    if (!services.scene->RemoveScript(id, name)) {
        return 0;
    }
    std::vector<LiveInstance> doomed;
    for (auto it = instances.begin(); it != instances.end();) {
        if (it->entity == id && it->behavior == name) {
            doomed.push_back(*it);
            it = instances.erase(it);
        } else {
            ++it;
        }
    }
    Release(std::move(doomed), true);
    if (depth == 0) {
        Flush();
    }
    return 1;
}

int ScriptRuntime::Impl::GetSpriteTint(EntityId id, HykoColor* out) const {
    if (out == nullptr || services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr || !entity->sprite) {
        return 0;
    }
    out->r = entity->sprite->tint.r;
    out->g = entity->sprite->tint.g;
    out->b = entity->sprite->tint.b;
    out->a = entity->sprite->tint.a;
    return 1;
}

void ScriptRuntime::Impl::SetSpriteTint(EntityId id, const HykoColor* color) {
    if (services.scene == nullptr || color == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->tint = glm::vec4(color->r, color->g, color->b, color->a);
    }
}

int ScriptRuntime::Impl::GetSpriteFrame(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->sprite ? entity->sprite->frame : 0;
}

void ScriptRuntime::Impl::SetSpriteFrame(EntityId id, int frame) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->frame = std::max(0, frame);
    }
}

const char* ScriptRuntime::Impl::GetSpriteAnimation(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->sprite) {
            scratch = entity->sprite->animation;
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetSpriteAnimation(EntityId id, const char* clip) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        const std::string next = clip != nullptr ? clip : "";
        if (entity->sprite->animation != next) {
            entity->sprite->animation = next;
            entity->sprite->frame = 0;
            entity->sprite->accumulator = 0.0f;
        }
    }
}

int ScriptRuntime::Impl::GetSpriteFlipX(EntityId id) {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return (entity != nullptr && entity->sprite && entity->sprite->flipX) ? 1 : 0;
}

void ScriptRuntime::Impl::SetSpriteFlipX(EntityId id, int flip) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->flipX = flip != 0;
    }
}

int ScriptRuntime::Impl::GetSpriteFlipY(EntityId id) {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    return (entity != nullptr && entity->sprite && entity->sprite->flipY) ? 1 : 0;
}

void ScriptRuntime::Impl::SetSpriteFlipY(EntityId id, int flip) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->sprite) {
        entity->sprite->flipY = flip != 0;
    }
}

const char* ScriptRuntime::Impl::GetSortingLayer(EntityId id) {
    scratch.clear();
    if (services.scene != nullptr) {
        const Entity* entity = services.scene->Find(id);
        if (entity != nullptr) {
            if (entity->sprite) {
                scratch = entity->sprite->sortingLayer;
            } else if (entity->tilemap) {
                scratch = entity->tilemap->sortingLayer;
            } else if (entity->particles) {
                scratch = entity->particles->sortingLayer;
            }
        }
    }
    return scratch.c_str();
}

void ScriptRuntime::Impl::SetSortingLayer(EntityId id, const char* layer) {
    if (services.scene == nullptr || layer == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    if (entity->sprite) {
        entity->sprite->sortingLayer = layer;
    }
    if (entity->tilemap) {
        entity->tilemap->sortingLayer = layer;
    }
    if (entity->particles) {
        entity->particles->sortingLayer = layer;
    }
}

int ScriptRuntime::Impl::GetOrderInLayer(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    const Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return 0;
    }
    if (entity->sprite) {
        return entity->sprite->orderInLayer;
    }
    if (entity->tilemap) {
        return entity->tilemap->orderInLayer;
    }
    if (entity->particles) {
        return entity->particles->orderInLayer;
    }
    return 0;
}

void ScriptRuntime::Impl::SetOrderInLayer(EntityId id, int order) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    if (entity->sprite) {
        entity->sprite->orderInLayer = order;
    }
    if (entity->tilemap) {
        entity->tilemap->orderInLayer = order;
    }
    if (entity->particles) {
        entity->particles->orderInLayer = order;
    }
}

void ScriptRuntime::Impl::ApplyForce(EntityId id, const HykoVec2* force) {
    if (force == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->ApplyForce(id, glm::vec2(force->x, force->y));
}

void ScriptRuntime::Impl::ApplyImpulse(EntityId id, const HykoVec2* impulse) {
    if (impulse == nullptr || services.physics == nullptr) {
        return;
    }
    services.physics->ApplyImpulse(id, glm::vec2(impulse->x, impulse->y));
}

float ScriptRuntime::Impl::GetGravityScale(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->rigidbody ? entity->rigidbody->gravityScale : 0.0f;
}

void ScriptRuntime::Impl::SetGravityScale(EntityId id, float scale) {
    if (services.scene != nullptr) {
        Entity* entity = services.scene->Find(id);
        if (entity != nullptr && entity->rigidbody) {
            entity->rigidbody->gravityScale = scale;
        }
    }
    if (services.physics != nullptr) {
        services.physics->SetGravityScale(id, scale);
    }
}

float ScriptRuntime::Impl::GetAngularVelocity(EntityId id) const {
    if (services.physics == nullptr) {
        return 0.0f;
    }
    return services.physics->AngularVelocity(id);
}

void ScriptRuntime::Impl::SetAngularVelocity(EntityId id, float omega) {
    if (services.physics == nullptr) {
        return;
    }
    services.physics->SetAngularVelocity(id, omega);
}

EntityId ScriptRuntime::Impl::PrimaryCamera() const {
    if (services.scene == nullptr) {
        return kNullEntity;
    }
    const Entity* camera = services.scene->PrimaryCamera();
    return camera != nullptr ? camera->id : kNullEntity;
}

void ScriptRuntime::Impl::SetPrimaryCamera(EntityId id) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* target = services.scene->Find(id);
    if (target == nullptr || !target->camera) {
        return;
    }
    std::vector<EntityId> ids;
    ids.reserve(services.scene->Entities().size());
    for (const Entity& entity : services.scene->Entities()) {
        if (entity.camera) {
            ids.push_back(entity.id);
        }
    }
    for (EntityId camId : ids) {
        if (Entity* entity = services.scene->Find(camId); entity != nullptr && entity->camera) {
            entity->camera->primary = (camId == id);
        }
    }
}

float ScriptRuntime::Impl::GetCameraSize(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->camera ? entity->camera->orthographicSize : 0.0f;
}

void ScriptRuntime::Impl::SetCameraSize(EntityId id, float size) {
    if (services.scene == nullptr || size <= 0.0f) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->camera) {
        entity->camera->orthographicSize = size;
    }
}

int ScriptRuntime::Impl::TileAt(EntityId id, int x, int y) const {
    if (services.scene == nullptr) {
        return -1;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->tilemap ? entity->tilemap->Get(x, y) : -1;
}

void ScriptRuntime::Impl::SetTile(EntityId id, int x, int y, int frame) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->tilemap) {
        entity->tilemap->Set(x, y, frame);
    }
}

float ScriptRuntime::Impl::GetParticleRate(EntityId id) const {
    if (services.scene == nullptr) {
        return 0.0f;
    }
    const Entity* entity = services.scene->Find(id);
    return entity != nullptr && entity->particles ? entity->particles->spawnRate : 0.0f;
}

void ScriptRuntime::Impl::SetParticleRate(EntityId id, float rate) {
    if (services.scene == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->particles) {
        entity->particles->spawnRate = std::max(0.0f, rate);
    }
}

int ScriptRuntime::Impl::ParticleCount(EntityId id) const {
    if (services.scene == nullptr) {
        return 0;
    }
    return static_cast<int>(services.scene->ActiveParticleCount(id));
}

void ScriptRuntime::Impl::PlayParticles(EntityId id) {
    if (services.scene != nullptr) {
        services.scene->PlayParticles(id);
    }
}

void ScriptRuntime::Impl::StopParticles(EntityId id) {
    if (services.scene != nullptr) {
        services.scene->StopParticles(id);
    }
}

void ScriptRuntime::Impl::BurstParticles(EntityId id, int count) {
    if (services.scene != nullptr) {
        services.scene->BurstParticles(id, count);
    }
}

void ScriptRuntime::Impl::SetParticleColors(EntityId id, const HykoColor* start, const HykoColor* end) {
    if (services.scene == nullptr || start == nullptr || end == nullptr) {
        return;
    }
    Entity* entity = services.scene->Find(id);
    if (entity != nullptr && entity->particles) {
        entity->particles->colorStart = glm::vec4(start->r, start->g, start->b, start->a);
        entity->particles->colorEnd = glm::vec4(end->r, end->g, end->b, end->a);
    }
}

void ScriptRuntime::Impl::EmitEvent(const char* name, const char* payload) {
    if (name == nullptr || name[0] == '\0') {
        return;
    }
    pendingEvents.push_back(QueuedEvent{name, payload != nullptr ? payload : ""});
    if (depth == 0) {
        Flush();
    }
}

void ScriptRuntime::Impl::DispatchEvent(const QueuedEvent& event) {
    struct Target {
        void* object = nullptr;
        void (*fn)(void*, HykoHost*, EntityId, const char*, const char*) = nullptr;
        EntityId entity = kNullEntity;
    };
    std::vector<Target> targets;
    targets.reserve(instances.size());
    for (const LiveInstance& instance : instances) {
        if (!instance.started || instance.object == nullptr || instance.record == nullptr ||
            instance.record->onEvent == nullptr || !IsEntityActive(instance.entity)) {
            continue;
        }
        targets.push_back(Target{instance.object, instance.record->onEvent, instance.entity});
    }
    ++depth;
    for (const Target& target : targets) {
        if (Pending(target.entity) || !IsEntityActive(target.entity)) {
            continue;
        }
        target.fn(target.object, &host, target.entity, event.name.c_str(), event.payload.c_str());
    }
    --depth;
}

ScriptRuntime::ScriptRuntime()
    : m_Impl(std::make_unique<Impl>()) {}

ScriptRuntime::~ScriptRuntime() {
    if (m_Impl != nullptr) {
        m_Impl->DestroyAll();
        m_Impl->playing = false;
        m_Impl->EraseLibraryRecords();
        m_Impl->behaviors.clear();
        m_Impl->CloseLibrary();
    }
}

void ScriptRuntime::Bind(Services services) {
    m_Impl->services = std::move(services);
}

void ScriptRuntime::Register(const HykoBehaviorDesc& desc) {
    m_Impl->AddRecord(desc, false);
}

bool ScriptRuntime::Load(const std::filesystem::path& libraryPath) {
    const bool resume = m_Impl->playing;
    if (resume) {
        m_Impl->PullAll();
        m_Impl->DestroyLibraryInstances();
    }
    if (!m_Impl->OpenLibrary(libraryPath)) {
        if (resume) {
            m_Impl->CreateMissing();
            m_Impl->Flush();
        }
        return false;
    }
    if (resume) {
        m_Impl->CreateMissing();
        m_Impl->Flush();
    }
    return true;
}

void ScriptRuntime::Unload() {
    if (m_Impl->playing) {
        m_Impl->PullAll();
        m_Impl->DestroyLibraryInstances();
    }
    m_Impl->EraseLibraryRecords();
    m_Impl->CloseLibrary();
    m_Impl->missing.clear();
}

bool ScriptRuntime::IsPlaying() const {
    return m_Impl->playing;
}

void ScriptRuntime::Start() {
    m_Impl->playing = true;
    m_Impl->ResetClock();
    m_Impl->overlaps.clear();
    m_Impl->pendingDestroy.clear();
    m_Impl->pendingEvents.clear();
    m_Impl->debugOverlay.Clear();
    m_Impl->CreateMissing();
    m_Impl->Flush();
}

void ScriptRuntime::Tick(float dt) {
    if (!m_Impl->playing || m_Impl->services.scene == nullptr) {
        return;
    }
    m_Impl->debugOverlay.Expire(dt);
    m_Impl->lastDt = dt;
    m_Impl->elapsedTime += dt;
    const std::size_t count = m_Impl->instances.size();
    ++m_Impl->depth;
    for (std::size_t index = 0; index < count; ++index) {
        if (index >= m_Impl->instances.size()) {
            break;
        }
        LiveInstance& instance = m_Impl->instances[index];
        if (!instance.started || instance.object == nullptr || instance.record == nullptr || instance.record->onUpdate == nullptr) {
            continue;
        }
        if (m_Impl->Pending(instance.entity) || !m_Impl->IsEntityActive(instance.entity)) {
            continue;
        }
        void* object = instance.object;
        auto* onUpdate = instance.record->onUpdate;
        const EntityId entity = instance.entity;
        onUpdate(object, &m_Impl->host, entity, dt);
    }
    --m_Impl->depth;
    m_Impl->Flush();
    if (m_Impl->services.physics == nullptr) {
        m_Impl->DispatchCollisions();
    }
    m_Impl->Flush();
}

void ScriptRuntime::DispatchPhysics() {
    if (!m_Impl->playing) {
        return;
    }
    m_Impl->DispatchPhysicsContacts();
    m_Impl->Flush();
}

void ScriptRuntime::Stop() {
    m_Impl->DestroyAll();
    m_Impl->overlaps.clear();
    m_Impl->pendingEvents.clear();
    m_Impl->debugOverlay.Clear();
    m_Impl->ResetClock();
    m_Impl->playing = false;
}

const DebugDraw& ScriptRuntime::DebugOverlay() const {
    return m_Impl->debugOverlay;
}

void ScriptRuntime::Impl::FixedStepBridge(void* user, float fixedDt) {
    static_cast<Impl*>(user)->FixedTick(fixedDt);
}

float ScriptRuntime::ScaleDelta(float unscaledDt) {
    if (!(unscaledDt >= 0.0f)) {
        unscaledDt = 0.0f;
    }
    m_Impl->unscaledDt = unscaledDt;
    return unscaledDt * m_Impl->timeScale;
}

float ScriptRuntime::TimeScale() const {
    return m_Impl->timeScale;
}

void ScriptRuntime::SetTimeScale(float scale) {
    m_Impl->SetTimeScale(scale);
}

void ScriptRuntime::StepFixed(float scaledDt, EventBus* events) {
    if (!m_Impl->playing || m_Impl->services.scene == nullptr) {
        return;
    }
    if (!(scaledDt >= 0.0f)) {
        scaledDt = 0.0f;
    }
    PhysicsWorld* physics = m_Impl->services.physics;
    PhysicsWorld3D* physics3D = m_Impl->services.physics3D;
    if (physics != nullptr) {
        physics->Step(*m_Impl->services.scene, scaledDt, events, &Impl::FixedStepBridge, m_Impl.get());
        DispatchPhysics();
    }
    if (physics3D != nullptr) {
        if (physics != nullptr) {
            physics3D->Step(*m_Impl->services.scene, scaledDt, events);
        } else {
            physics3D->Step(*m_Impl->services.scene, scaledDt, events, &Impl::FixedStepBridge, m_Impl.get());
        }
        m_Impl->DispatchPhysics3DContacts();
        m_Impl->Flush();
    }
    if (physics != nullptr || physics3D != nullptr) {
        return;
    }

    m_Impl->fixedAccumulator += scaledDt;
    int steps = 0;
    while (m_Impl->fixedAccumulator >= PhysicsWorld::kFixedDeltaTime && steps < PhysicsWorld::kMaxFixedSteps) {
        m_Impl->FixedTick(PhysicsWorld::kFixedDeltaTime);
        m_Impl->fixedAccumulator -= PhysicsWorld::kFixedDeltaTime;
        ++steps;
    }
    if (steps == PhysicsWorld::kMaxFixedSteps && m_Impl->fixedAccumulator > PhysicsWorld::kFixedDeltaTime) {
        m_Impl->fixedAccumulator = PhysicsWorld::kFixedDeltaTime;
    }
}

std::size_t ScriptRuntime::ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor) {
    if (m_Impl == nullptr) {
        return 0;
    }
    return m_Impl->ApplySceneSwitches(maxLoads, clearColor);
}

const std::vector<std::string>& ScriptRuntime::BehaviorNames() const {
    return m_Impl->names;
}

bool ScriptRuntime::HasBehavior(std::string_view name) const {
    return m_Impl->FindRecord(name) != nullptr;
}

bool ScriptRuntime::FillDefaults(ScriptComponent& component) const {
    const BehaviorRecord* record = m_Impl->FindRecord(component.behavior);
    if (record == nullptr || record->create == nullptr || record->destroy == nullptr) {
        return false;
    }
    void* object = record->create();
    if (object == nullptr) {
        return false;
    }
    std::vector<ScriptField> fields;
    for (const FieldRecord& field : record->fields) {
        if (field.get == nullptr) {
            continue;
        }
        HykoValue value{};
        field.get(object, &value);
        value.type = field.type;
        fields.push_back(FromValue(field.name, value));
    }
    record->destroy(object);
    component.fields = std::move(fields);
    return true;
}

void ScriptRuntime::MergeFields(ScriptComponent& component) const {
    ScriptComponent defaults;
    defaults.behavior = component.behavior;
    if (!FillDefaults(defaults)) {
        return;
    }
    std::vector<ScriptField> merged;
    merged.reserve(defaults.fields.size());
    for (const ScriptField& field : defaults.fields) {
        const ScriptField* existing = nullptr;
        for (const ScriptField& candidate : component.fields) {
            if (candidate.name == field.name) {
                existing = &candidate;
                break;
            }
        }
        if (existing != nullptr && existing->type == field.type) {
            merged.push_back(*existing);
        } else {
            merged.push_back(field);
        }
    }
    if (merged != component.fields) {
        component.fields = std::move(merged);
    }
}

void ScriptRuntime::PushFields(EntityId id) {
    if (m_Impl->services.scene == nullptr) {
        return;
    }
    const Entity* entity = m_Impl->services.scene->Find(id);
    if (entity == nullptr) {
        return;
    }
    for (const LiveInstance& instance : m_Impl->instances) {
        if (instance.entity != id) {
            continue;
        }
        const ScriptComponent* component = FindScript(*entity, instance.behavior);
        if (component != nullptr) {
            m_Impl->Apply(instance, *component);
        }
    }
}

void ScriptRuntime::PullFields(EntityId id) {
    for (LiveInstance& instance : m_Impl->instances) {
        if (instance.entity == id) {
            m_Impl->PullInstance(instance);
        }
    }
}

void ScriptRuntime::RemoveInstance(EntityId id, std::string_view behavior) {
    std::vector<LiveInstance> doomed;
    for (auto it = m_Impl->instances.begin(); it != m_Impl->instances.end();) {
        if (it->entity == id && it->behavior == behavior) {
            doomed.push_back(*it);
            it = m_Impl->instances.erase(it);
        } else {
            ++it;
        }
    }
    m_Impl->Release(std::move(doomed), true);
    if (m_Impl->depth == 0) {
        m_Impl->Flush();
    }
}

}  // namespace hyko

#pragma once

#include "hyko/Behavior.h"
#include "hyko/DebugDraw.h"
#include "hyko/Scene.h"

#include <glm/vec4.hpp>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

class ActionMap;
class AudioEngine;
class EventBus;
class Input;
class Localization;
class PhysicsWorld;
class PhysicsWorld3D;
class ResourceManager;
class Window;

// Loads a game shared library, keeps behavior instances off the scene, and
// calls them during play. Scene copies stay free of pointers into the library.
class ScriptRuntime {
public:
    struct Services {
        Scene* scene = nullptr;
        ActionMap* actions = nullptr;
        Input* input = nullptr;
        Localization* localization = nullptr;
        PhysicsWorld* physics = nullptr;
        PhysicsWorld3D* physics3D = nullptr;
        ResourceManager* resources = nullptr;
        AudioEngine* audio = nullptr;
        std::function<std::filesystem::path(std::string_view id)> resolve;
        std::function<EntityId(std::string_view path, Vec2 position)> instantiate;
        std::function<SpriteHandle(std::string_view id)> spriteFromId;
        std::function<MeshHandle(std::string_view id)> meshFromId;
        std::function<TextureHandle(std::string_view id)> textureFromId;
        std::function<ShaderHandle(std::string_view vertex, std::string_view fragment)> shaderFromPaths;
        std::function<SoundHandle(std::string_view id)> soundFromId;
        std::function<FontHandle(std::string_view id)> fontFromId;
        std::function<std::filesystem::path(std::string_view id)> pathFromId;
        // Maps a save slot name to a full file path.
        std::function<std::filesystem::path(std::string_view slot)> saveSlotPath;
        // Full path of the mix file used by settings menus. Empty skips save and load.
        std::function<std::filesystem::path()> audioSettingsPath;
        // User remaps overlaid on project input.json. Empty skips save and load.
        std::function<std::filesystem::path()> inputOverridesPath;
        // Display, icon, and cursor calls. Null leaves those script calls as no-ops.
        Window* window = nullptr;
    };

    ScriptRuntime();
    ~ScriptRuntime();

    ScriptRuntime(const ScriptRuntime&) = delete;
    ScriptRuntime& operator=(const ScriptRuntime&) = delete;

    void Bind(Services services);

    // In-process behaviors, used by tests. A loaded library does not replace these.
    void Register(const HykoBehaviorDesc& desc);
    void RegisterDataAsset(const HykoDataAssetDesc& desc);

    // Copies the library to a temp name, then loads that copy.
    // While playing, reflected fields are kept and OnStart runs again.
    // A failed load leaves the previous library in place.
    bool Load(const std::filesystem::path& libraryPath);
    void Unload();

    bool IsPlaying() const;
    void Start();
    void Tick(float dt);
    // Stores the wall-clock frame delta and returns it multiplied by TimeScale().
    // Pass the result to Tick, StepFixed, and scene updates.
    float ScaleDelta(float unscaledDt);
    float TimeScale() const;
    // Values below 0, and non-finite values, become 0.
    void SetTimeScale(float scale);
    // OnFixedUpdate once per 1/60s of `scaledDt`, immediately before each physics step.
    // Uses the bound physics world when there is one, and dispatches contacts afterward.
    // Without a physics world, the same clock still runs so gameplay code stays frame-rate independent.
    void StepFixed(float scaledDt, EventBus* events);
    // OnCollisionEnter and OnCollisionExit from the last physics step. No-op without a physics world.
    void DispatchPhysics();
    // OnAnimationEvent for clips that fired during the latest scene update.
    void DispatchAnimationEvents();
    void Stop();

    // Applies queued runtime scene switches made by scripts.
    // Returns the number of switches applied.
    std::size_t ApplySceneSwitches(std::size_t maxLoads, glm::vec4& clearColor);

    // Background load. The current scene keeps running until PumpAsyncSceneLoad commits it.
    // A second call replaces a load that has not committed. False when not playing.
    bool LoadSceneAsync(const char* id);
    // Uploads a few decoded assets and, when they are ready, swaps the scene.
    // True when the scene was swapped on this call.
    bool PumpAsyncSceneLoad(glm::vec4& clearColor);
    float SceneLoadProgress() const;
    const char* SceneLoadStatus() const;

    const std::vector<std::string>& BehaviorNames() const;
    bool HasBehavior(std::string_view name) const;
    bool FillDefaults(ScriptComponent& component) const;
    // Adds missing reflected fields and drops ones the behavior no longer has.
    void MergeFields(ScriptComponent& component) const;
    const std::vector<std::string>& DataAssetNames() const;
    bool HasDataAsset(std::string_view name) const;
    bool FillDataAssetDefaults(std::string_view type, std::vector<ScriptField>& fields) const;
    void MergeDataAssetFields(std::string_view type, std::vector<ScriptField>& fields) const;
    void PushFields(EntityId id);
    void PullFields(EntityId id);
    // OnDestroy for that behavior, without removing the component or the entity.
    void RemoveInstance(EntityId id, std::string_view behavior);

    // Shapes submitted by scripts since the previous play tick. Drawing does not clear it.
    const DebugDraw& DebugOverlay() const;

    // Owned NavMesh / crowd. Valid for the lifetime of this runtime.
    class Navigation3D& Navigation();
    const class Navigation3D& Navigation() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

}  // namespace hyko

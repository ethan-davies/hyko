#pragma once

#include "hyko/Aabb.h"
#include "hyko/Camera.h"
#include "hyko/Components.h"
#include "hyko/EntityId.h"

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <random>
#include <vector>

namespace hyko {

class ActionMap;
class AudioEngine;
class EventBus;
class Font;
class Localization;
class PhysicsWorld3D;
class Renderer2D;
class Renderer3D;
class ResourceManager;

// One camera's slice of a framebuffer. `drawUi` is the pass that world-space UI
// is drawn into, after that camera and before any later passes.
struct CameraPass {
    Camera camera;
    EntityId id = kNullEntity;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool drawUi = false;

    // `mouseTopLeft` is in framebuffer pixels with a top-left origin.
    bool Contains(int framebufferHeight, const glm::vec2& mouseTopLeft) const;
    // Writes the hit on the world plane z = 0 when the cursor is inside this rect.
    bool ScreenToWorld(int framebufferHeight, const glm::vec2& mouseTopLeft, glm::vec2& world) const;
};

// One field on a prefab instance that differs from the asset.
// `valueJson` is a compact JSON value. `removed` deletes that field instead.
struct PrefabOverride {
    EntityId localId = kNullEntity;
    std::string path;
    std::string valueJson;
    bool removed = false;

    friend bool operator==(const PrefabOverride&, const PrefabOverride&) = default;
};

// Set on entities that were spawned from a `.prefab`.
// `asset` is set only on the instance root. Children keep `localId` from that
// asset. A nested root also stores `outerLocalId`, its id inside the parent prefab.
struct PrefabLink {
    std::string asset;
    EntityId localId = kNullEntity;
    EntityId outerLocalId = kNullEntity;
    std::vector<EntityId> removed;
    std::vector<PrefabOverride> overrides;

    friend bool operator==(const PrefabLink&, const PrefabLink&) = default;
};

// Ids start at 1 and are never reused. Store an EntityId, not an Entity*.
// Find returns null after DestroyEntity. A pointer from Find is valid only
// until the next call that adds, removes, or reorders entities.

enum class ComponentType {
    Transform,
    Sprite,
    Tilemap,
    BoxCollider,
    Rigidbody,
    Animator,
    Ui,
    Camera,
    ParticleEmitter,
    Shape,
    Mesh,
    Material,
    AudioSource,
    CircleCollider2D,
    CapsuleCollider2D,
    PolygonCollider2D,
    Joint2D,
    Camera2DController,
    Light2D,
    ShadowCaster2D,
    BoxCollider3D,
    SphereCollider3D,
    CapsuleCollider3D,
    ConvexHullCollider3D,
    MeshCollider3D,
    Rigidbody3D,
    Joint3D,
    CharacterController3D,
    Light3D,
    Skybox,
    Camera3DController,
    Text,
    NavAgent2D,
    NavAgent3D,
    OffMeshLink3D,
    TwoBoneIk,
    LookAtIk,
};

// Pointer state for the frame, filled by the editor while playing.
// Buttons and scroll are set only while the cursor is over the game view.
struct ViewportPointer {
    bool over = false;
    glm::vec2 world{0.0f, 0.0f};
    bool left = false;
    bool right = false;
    bool middle = false;
    float scrollY = 0.0f;
    // Framebuffer pixels since the previous sample. Zero when the cursor is not over the view
    // and the cursor is not captured. Y grows downward.
    glm::vec2 mouseDelta{0.0f, 0.0f};
    // True while the OS cursor is locked. Look still receives mouseDelta when the cursor is outside the view.
    bool captured = false;
    // Framebuffer pixels, top-left origin. Valid while `over` is true.
    glm::vec2 pixels{0.0f, 0.0f};
    // UTF-8 inserted this frame. Backspace and arrows are level state; the scene edges them.
    std::string typed;
    bool keyBackspace = false;
    bool keyLeft = false;
    bool keyRight = false;
};

struct LoadedScene {
    std::string id;
    std::string name;
    std::filesystem::path path;

    friend bool operator==(const LoadedScene&, const LoadedScene&) = default;
};

struct Entity {
    EntityId id = kNullEntity;
    EntityId parent = kNullEntity;
    std::string name;
    std::string tag;
    bool active = true;
    // When true, this entity and all of its descendants persist across
    // runtime scene switches.
    bool persistent = false;
    // Identifies which loaded scene owns this entity (empty means the primary scene).
    std::string sceneId;
    PrefabLink prefab;
    std::optional<TransformComponent> transform;
    std::optional<SpriteComponent> sprite;
    std::optional<ShapeComponent> shape;
    std::optional<TilemapComponent> tilemap;
    std::optional<BoxColliderComponent> collider;
    std::optional<CircleCollider2DComponent> circleCollider;
    std::optional<CapsuleCollider2DComponent> capsuleCollider;
    std::optional<PolygonCollider2DComponent> polygonCollider;
    std::optional<Joint2DComponent> joint2D;
    std::optional<RigidbodyComponent> rigidbody;
    std::optional<AnimatorComponent> animator;
    std::optional<UiComponent> ui;
    std::optional<TextComponent> text;
    std::optional<CameraComponent> camera;
    std::optional<Camera2DControllerComponent> camera2D;
    std::optional<Camera3DControllerComponent> camera3D;
    std::optional<Light2DComponent> light2D;
    std::optional<ShadowCaster2DComponent> shadowCaster2D;
    std::optional<MeshComponent> mesh;
    std::optional<MaterialComponent> material;
    std::optional<Light3DComponent> light3D;
    std::optional<SkyboxComponent> skybox;
    std::optional<AudioSourceComponent> audioSource;
    std::optional<ParticleEmitterComponent> particles;
    std::optional<BoxCollider3DComponent> boxCollider3D;
    std::optional<SphereCollider3DComponent> sphereCollider3D;
    std::optional<CapsuleCollider3DComponent> capsuleCollider3D;
    std::optional<ConvexHullCollider3DComponent> convexHullCollider3D;
    std::optional<MeshCollider3DComponent> meshCollider3D;
    std::optional<Rigidbody3DComponent> rigidbody3D;
    std::optional<Joint3DComponent> joint3D;
    std::optional<CharacterController3DComponent> character3D;
    std::optional<NavAgent2DComponent> navAgent2D;
    std::optional<NavAgent3DComponent> navAgent3D;
    std::optional<OffMeshLink3DComponent> offMeshLink3D;
    std::optional<TwoBoneIkComponent> twoBoneIk;
    std::optional<LookAtIkComponent> lookAtIk;
    std::vector<ScriptComponent> scripts;
};

struct Drawable {
    EntityId id = kNullEntity;
    bool tilemap = false;
    bool particles = false;
    bool shape = false;
    bool text = false;
};

struct Contact {
    EntityId a = kNullEntity;
    EntityId b = kNullEntity;
    // Unit direction to move `a` so the boxes separate.
    glm::vec2 normal{1.0f, 0.0f};
    float penetration = 0.0f;
};

// Draw order is the vector order, back to front. `ySort` only breaks ties
// between sprites that share an order: a higher world Y is drawn first, so a
// sprite lower on the screen paints in front.
struct SortingLayer {
    std::string name;
    bool ySort = false;

    friend bool operator==(const SortingLayer&, const SortingLayer&) = default;
};

// One animation event fired while advancing animators. Valid until the next Update.
struct AnimationNotification {
    EntityId entity = kNullEntity;
    std::string name;
};

// Flat list of entities. Each one owns at most one of each built-in component.
// Scripts are a list: several behaviors, and at most one of each behavior name.
// A world matrix is the parent matrix times local translate * rotate * scale.
// 2D drawing, physics, and scripts use the XY translation and the Z angle.
class Scene {
public:
    struct WorldTransform {
        glm::mat4 matrix{1.0f};
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};

        float ZRadians() const { return glm::roll(rotation); }
    };

    EntityId CreateEntity(std::string name, EntityId parent = kNullEntity);
    void DestroyEntity(EntityId id);
    bool Rename(EntityId id, std::string name);
    bool SetActive(EntityId id, bool active);
    bool IsActiveInHierarchy(EntityId id) const;
    bool SetTag(EntityId id, std::string tag);
    bool HasTag(EntityId id, std::string_view tag) const;
    std::vector<EntityId> FindByTag(std::string_view tag) const;
    // False when the entity is missing or the new parent is in its subtree.
    bool Reparent(EntityId id, EntityId newParent);
    // Same parent as sibling, placed immediately before it in the list.
    bool MoveBefore(EntityId id, EntityId sibling);
    // Same parent as sibling, placed immediately after it in the list.
    bool MoveAfter(EntityId id, EntityId sibling);
    // `parent` may be kNullEntity. Placed after that parent's current last child.
    bool MoveToEnd(EntityId id, EntityId parent);

    bool AddComponent(EntityId id, ComponentType type);
    bool RemoveComponent(EntityId id, ComponentType type);
    // False when the entity is missing, the name is empty, or that behavior is already on it.
    bool AddScript(EntityId id, ScriptComponent script);
    bool RemoveScript(EntityId id, std::string_view behavior);

    // Null when `id` was never created or has been destroyed.
    Entity* Find(EntityId id);
    const Entity* Find(EntityId id) const;
    // First camera flagged primary, or null when the scene has none.
    const Entity* PrimaryCamera() const;
    // Sibling order. Pass kNullEntity for roots.
    std::vector<EntityId> Children(EntityId parent) const;
    const std::vector<Entity>& Entities() const { return m_Entities; }
    EntityId NextId() const { return m_NextId; }

    const std::vector<SortingLayer>& Layers() const { return m_Layers; }
    void SetLayers(std::vector<SortingLayer> layers);
    const Physics2DSettings& Physics2D() const { return m_Physics2D; }
    void SetPhysics2D(const Physics2DSettings& settings) { m_Physics2D = settings; }
    const Physics3DSettings& Physics3D() const { return m_Physics3D; }
    void SetPhysics3D(const Physics3DSettings& settings) { m_Physics3D = settings; }
    const NavMeshBakeSettings& NavMeshBake() const { return m_NavMeshBake; }
    void SetNavMeshBake(const NavMeshBakeSettings& settings) { m_NavMeshBake = settings; }
    const Lighting2DSettings& Lighting2D() const { return m_Lighting2D; }
    void SetLighting2D(const Lighting2DSettings& settings) { m_Lighting2D = settings; }
    const PostProcessSettings& PostProcess() const { return m_PostProcess; }
    void SetPostProcess(PostProcessSettings settings);
    const ScreenTransitionPlayback& ScreenTransition() const { return m_ScreenTransition; }
    // `covering` moves from clear to covered. A non-positive duration jumps to the end state.
    void PlayScreenTransition(
        ScreenTransitionKind kind,
        float seconds,
        bool covering,
        const glm::vec3& color,
        const glm::vec2& direction,
        float softness);
    void FadeOut(float seconds, const glm::vec3& color);
    void FadeIn(float seconds, const glm::vec3& color);
    void WipeOut(float seconds, const glm::vec2& direction, const glm::vec3& color);
    void WipeIn(float seconds, const glm::vec2& direction, const glm::vec3& color);
    // Stops playback and shows `kind` at `progress`. Uses the authored transition color and wipe.
    void SetScreenTransitionPreview(ScreenTransitionKind kind, float progress);
    void ClearScreenTransition();
    // Advances a playing fade or wipe. `unscaledDt` ignores time scale.
    void AdvanceScreenTransition(float unscaledDt);
    // Adds trauma in [0, 1] to `cameraEntity` (or the primary camera when kNullEntity).
    bool AddCameraShake(EntityId cameraEntity, float trauma);
    bool AddLayer(const std::string& name);
    bool RenameLayer(const std::string& from, const std::string& to);
    bool RemoveLayer(const std::string& name);
    bool MoveLayer(int fromIndex, int toIndex);
    bool SetLayerYSort(const std::string& name, bool ySort);
    bool LayerYSort(const std::string& name) const;
    // Index in Layers(), or 0 when the name is missing.
    int LayerIndex(const std::string& name) const;
    bool LayerInUse(const std::string& name) const;
    // Sprites and tilemaps, back to front. Names in `hidden` are skipped.
    std::vector<Drawable> Drawables(std::span<const std::string> hidden = {}) const;
    // Replaces every entity. `nextId` is raised when it would collide with an existing id.
    void Reset(std::vector<Entity> entities, EntityId nextId);
    // Replaces this scene with `incoming`, while preserving every entity
    // marked `persistent` in the current scene and all of their descendants.
    //
    // Ids from `incoming` are remapped to avoid collisions above the kept ids.
    // Parents are kept when possible; if a kept entity's parent is not kept,
    // its parent is set to the root (`kNullEntity`).
    void ReplaceKeepingPersistent(Scene incoming);

    // Marks an entity (and its descendants) to persist across scene switches.
    bool SetPersistent(EntityId id, bool persistent);

    // Multi-scene / additive loading management.
    void SetPrimaryScene(std::string id, std::string name, std::filesystem::path path = {});
    bool LoadAdditive(Scene incoming, std::string id, std::string name, std::filesystem::path path = {});
    bool UnloadScene(std::string_view id);
    bool SetActiveScene(std::string_view id);
    const std::string& ActiveSceneId() const { return m_ActiveSceneId; }
    const std::vector<LoadedScene>& LoadedScenes() const { return m_LoadedScenes; }
    bool IsSceneLoaded(std::string_view id) const;
    bool MoveEntityToScene(EntityId id, std::string_view targetSceneId);
    Scene ExtractSubScene(std::string_view id) const;

    bool operator==(const Scene& other) const;
    bool operator!=(const Scene& other) const { return !(*this == other); }

    // Negative alpha disables that channel. Rendering and camera follow then blend
    // physics poses; scripts keep reading the stored transform.
    void SetPoseInterpolation(float alpha2D, float alpha3D);
    WorldTransform GetWorldTransform(EntityId id) const;
    // Writes `world` back into the entity's local transform, accounting for its parent.
    bool SetWorldTransform(EntityId id, const glm::mat4& world);
    // Inverse of GetWorldTransform. A zero scale axis contributes 0.
    glm::vec3 WorldToLocal(EntityId id, const glm::vec3& world) const;
    // World Z is 0. Returns the local XY.
    glm::vec2 WorldToLocal(EntityId id, const glm::vec2& world) const;

    // Axis-aligned bounds of the collider after the world transform. Empty when
    // the entity is missing or has no box collider.
    std::optional<Aabb> ColliderBounds(EntityId id) const;
    // Each overlapping pair once. The scene does not move the entities.
    std::vector<Contact> OverlapContacts() const;

    // Clears animator playback, UI clicks, and focus so a play session starts from the saved scene.
    void BeginPlay();

    // Syncs the audio listener to `listener` and updates AudioSourceComponent playback.
    void UpdateAudio(AudioEngine& audio, const ResourceManager& resources, const Camera& listener);

    // Active cameras, largest viewport first. A scene with none gets one default
    // orthographic pass covering the whole target.
    std::vector<CameraPass> CameraPasses(int framebufferWidth, int framebufferHeight) const;

    // Advances particle emitters.
    // Called by the editor for preview (not playing) and by play mode updates.
    void SimulateParticles(float dt);
    // Restarts rate emission. Living particles stay.
    void PlayParticles(EntityId id);
    // Stops rate emission. Living particles finish their lifetime.
    void StopParticles(EntityId id);
    // Spawns immediately, even when emission is stopped or the rate is zero.
    void BurstParticles(EntityId id, int count);
    bool ParticlesPlaying(EntityId id) const;
    // Read-only helpers for debugging and console tests.
    // Active means `Particle::age >= 0` and a positive lifetime.
    std::size_t ActiveParticleCount(EntityId emitter) const;
    // World-space XY. Local-space particles are transformed by the emitter.
    std::vector<glm::vec2> ActiveParticlePositions(EntityId emitter) const;
    std::vector<glm::vec3> ActiveParticleVelocities(EntityId emitter) const;
    std::vector<float> ActiveParticleRotations(EntityId emitter) const;

    // Animation events fired by the last Update, in order. Cleared at the start of the next Update.
    const std::vector<AnimationNotification>& AnimationEvents() const { return m_AnimationEvents; }

    // Advances animators, sprite clips, and particles by `dt`, then UI. Pass scaled time so hit-stop
    // freezes motion. UI input still runs when `dt` is 0. `view` anchors widgets. Actions and the bus
    // are used only for UI. A click stays set until the next Update so the following script tick can see it.
    void Update(
        float dt,
        const ResourceManager& resources,
        const ViewportPointer& pointer = {},
        const ActionMap* actions = nullptr,
        const Camera* view = nullptr,
        EventBus* events = nullptr,
        const PhysicsWorld3D* physics = nullptr);
    // Pointer passed to the latest Update. Empty until then.
    const ViewportPointer& Pointer() const { return m_Pointer; }
    void Render(
        Renderer2D& renderer,
        const ResourceManager& resources,
        std::span<const std::string> hidden = {},
        const Font* font = nullptr) const;
    // Depth-tested meshes. A mesh path that failed to load draws nothing.
    // An empty path uses the built-in primitive. Missing materials use defaults.
    void RenderMeshes(Renderer3D& renderer, ResourceManager& resources) const;
    void RenderMeshOutline(
        EntityId id,
        Renderer3D& renderer,
        ResourceManager& resources,
        const glm::vec4& color,
        float thicknessPx,
        int viewportWidth,
        int viewportHeight) const;
    void RenderUi(
        Renderer2D& renderer,
        const Font& font,
        const Camera& view,
        const ResourceManager* resources = nullptr) const;
    // Optional string tables used when UI / world text components have a locId.
    void SetLocalization(const Localization* localization) { m_Localization = localization; }
    const Localization* GetLocalization() const { return m_Localization; }
    // Replaces the widget string. A focused text field moves its caret to the end.
    void SetUiText(EntityId id, std::string_view text);
    // Resolved world-space rectangle for a UI entity, honoring parent UI bounds if any.
    Aabb UiEntityRect(EntityId id, const Camera& view) const;
    // False when the entity has no UI component or any UI ancestor is hidden.
    bool IsUiVisible(EntityId id) const;
    // Visible UI entity IDs ordered back-to-front by (zOrder, hierarchy depth, entity order).
    std::vector<EntityId> SortedUiEntities() const;

private:
    TransformComponent VisualLocal(const TransformComponent& transform) const;
    void RebuildEntityIndex();
    bool CanReparent(EntityId id, EntityId newParent) const;
    bool IsInSubtree(EntityId id, EntityId root) const;
    void CollectDescendants(EntityId id, std::vector<EntityId>& out) const;
    void AppendDepthFirst(EntityId parent, std::vector<EntityId>& out) const;
    void UseSurface(
        Renderer2D& renderer,
        const ResourceManager* resources,
        BlendMode blend,
        const ShaderBinding* binding) const;
    void DrawTilemap(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const;
    void DrawSprite(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const;
    void DrawShape(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const;
    void DrawParticles(const Entity& entity, Renderer2D& renderer, const ResourceManager& resources) const;
    void DrawWorldText(
        const Entity& entity,
        Renderer2D& renderer,
        const ResourceManager& resources,
        const Font* fallback) const;
    void AdvanceAnimators(float dt, const ResourceManager& resources);
    struct ParticlePool;
    ParticlePool* PrepareParticlePool(EntityId id);
    void SpawnParticle(ParticlePool& pool, const ParticleEmitterComponent& emitter, const WorldTransform& world);
    void UpdateCamera2D(float dt, const Camera* view);
    void UpdateCamera3D(float dt, const PhysicsWorld3D* physics);
    void UpdateUi(const ActionMap* actions, const Camera* view, EventBus* events);

    struct Particle {
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        glm::vec3 spinAxis{0.0f, 1.0f, 0.0f};
        float rotation = 0.0f;
        float angularVelocity = 0.0f;
        float age = -1.0f;  // negative means dead/inactive
        float lifetime = 0.0f;
        glm::vec4 colorStart{1.0f, 1.0f, 1.0f, 1.0f};
        glm::vec4 colorEnd{1.0f, 1.0f, 1.0f, 0.0f};
        float sizeStart = 1.0f;
        float sizeEnd = 1.0f;
    };

    struct ParticlePool {
        float spawnAccumulator = 0.0f;
        float emissionTime = 0.0f;
        bool emitting = false;
        bool playbackReady = false;
        std::vector<Particle> particles;
        std::mt19937 rng{};
    };

    float m_PoseAlpha2D = -1.0f;
    float m_PoseAlpha3D = -1.0f;

    std::vector<Entity> m_Entities;
    std::unordered_map<EntityId, std::size_t> m_EntityIndex;
    std::vector<LoadedScene> m_LoadedScenes;
    std::string m_ActiveSceneId;
    std::vector<SortingLayer> m_Layers{SortingLayer{"Default"}};
    Physics2DSettings m_Physics2D;
    Physics3DSettings m_Physics3D;
    NavMeshBakeSettings m_NavMeshBake;
    Lighting2DSettings m_Lighting2D;
    PostProcessSettings m_PostProcess;
    ScreenTransitionPlayback m_ScreenTransition;
    EntityId m_NextId = 1;
    ViewportPointer m_Pointer;
    const Localization* m_Localization = nullptr;
    EntityId m_UiFocus = kNullEntity;
    EntityId m_UiDrag = kNullEntity;
    int m_UiCaret = 0;
    bool m_UiHoldLeft = false;
    bool m_UiHoldRight = false;
    bool m_UiHoldUp = false;
    bool m_UiHoldDown = false;
    bool m_UiHoldSubmit = false;
    bool m_UiHoldClick = false;
    bool m_UiHoldCancel = false;
    bool m_UiHoldTab = false;
    bool m_UiPointerLeft = false;
    bool m_UiHoldBackspace = false;
    bool m_UiHoldTextLeft = false;
    bool m_UiHoldTextRight = false;
    double m_UiLastPointerX = 0.0;
    double m_UiLastPointerY = 0.0;
    bool m_UiHasPointerSample = false;

    std::unordered_map<EntityId, ParticlePool> m_ParticlePools;
    std::unordered_map<EntityId, VoiceHandle> m_AudioVoices;
    std::vector<AnimationNotification> m_AnimationEvents;
};

// Widget rectangle in world space for `view` or within explicit `parentBounds`.
Aabb UiRectInBounds(const UiComponent& widget, const Aabb& parentBounds);
Aabb UiRect(const UiComponent& widget, const Camera& view);

// World mode returns `game`. Screen mode returns an orthographic camera over the
// reference canvas, so a widget's size stays in reference pixels.
Camera MakeUiCamera(const Camera& game);

// One piece of a 9-slice. A non-positive size means that piece was squeezed out.
struct UiSliceQuad {
    glm::vec2 center{0.0f};
    glm::vec2 size{0.0f};
    glm::vec2 uvMin{0.0f};
    glm::vec2 uvMax{1.0f};
};

// `slicePixels` is left, right, bottom, top. `pixelsPerUnit` converts those pixels
// into the same units as `bounds`. Quads are row-major from the bottom-left.
std::array<UiSliceQuad, 9> BuildNineSlice(
    const Aabb& bounds,
    const glm::vec4& slicePixels,
    float pixelsPerUnit,
    float frameWidth,
    float frameHeight,
    const glm::vec2& uvMin,
    const glm::vec2& uvMax);

}  // namespace hyko

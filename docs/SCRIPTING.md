# Hyko Engine Scripting Guide

Hyko games are scripted in **C++20** inside your project's `scripts/` directory. Scripts compile into a standalone shared library (`game.dll`, `game.so`, or `game.dylib`) that the editor loads and hot-reloads automatically.

---

## 1. Architecture & Isolation

Game code includes **only** `#include "hyko/Behavior.h"`. Your script library does not link against the `hyko` engine library:

- All engine calls cross a plain C-ABI function pointer table (`HykoHost`) wrapped by the ergonomic C++ `hyko::Context` class.
- Only POD values and `EntityId` handles cross the DLL boundary — no engine globals or C++ ABI coupling.
- Behavior instances live in `ScriptRuntime` outside `Scene`, so play-mode snapshots and hot reloads remain safe and leak-free.

---

## 2. Automatic Compilation & Hot Reload

Hyko compiles scripts automatically in the background with no manual build button:

- **Auto-discovery**: Drop any `.cpp`, `.cc`, or `.cxx` file into `<project>/scripts/src/`. `scripts/CMakeLists.txt` discovers all source files automatically using `file(GLOB_RECURSE ... CONFIGURE_DEPENDS)` and `scripts/src/Register.cpp` exports every registered behavior via `HYKO_EXPORT_BEHAVIORS()`. You never need to edit `CMakeLists.txt` or `Register.cpp` when adding a new behavior.
- **Automatic triggers**:
  - **Window focus**: Switching back to the Hyko Editor after saving in your IDE immediately checks for modified, added, renamed, or deleted script files and starts a build.
  - **Background polling**: While the editor is open (e.g., side-by-side with an IDE), it checks for source changes every 0.5 seconds.
  - **Play mode**: Pressing **Play** waits for any in-progress or stale script build to finish, then automatically enters Play mode.
  - **Queued rebuilds**: Saving another file while a build is already running queues a follow-up compile automatically.
- **Fast incremental builds**: `ScriptBuild` skips CMake configure when `scripts/build/CMakeCache.txt` already exists and neither `CMakeLists.txt` nor the file list changed, running only `cmake --build`.
- **Status feedback**: While compiling, the viewport toolbar displays `Compiling scripts...`. If compilation fails, it displays `Script errors` and logs compiler diagnostics to the Console panel. Fixing and saving the file triggers a fresh build automatically.
- **Hot reload**: On a successful build, the library is staged to a temporary copy and loaded live. If you are currently in Play mode, reflected field values are preserved across the reload and `OnStart` runs on the new instances.

---

## 3. Quick Start

Create a new file in `<project>/scripts/src/`, for example `scripts/src/Player.cpp`:

```cpp
#include "hyko/Behavior.h"

namespace {

struct Player : hyko::Behavior {
    // Reflected fields appear in the Editor Inspector.
    float moveSpeed = 6.0f;
    float jumpImpulse = 8.0f;
    hyko::EntityId hudLabel = hyko::kNullEntity;

    void OnStart(hyko::Context& ctx) override {
        ctx.Info("Player spawned on entity {}", ctx.Entity());
    }

    void OnUpdate(hyko::Context& ctx, float dt) override {
        (void)dt;
        const hyko::EntityId self = ctx.Entity();
        const float axis = ctx.ActionValue("move_horizontal");

        hyko::Vec2 vel = ctx.Velocity(self);
        vel.x = axis * moveSpeed;
        ctx.SetVelocity(self, vel);

        if (ctx.IsActionPressed("jump")) {
            ctx.ApplyImpulse(self, {0.0f, jumpImpulse});
        }

        ctx.SetFloat(self, "speed", std::abs(vel.x));
    }
};

HYKO_BEHAVIOR(Player, HYKO_FIELD(moveSpeed), HYKO_FIELD(jumpImpulse), HYKO_FIELD(hudLabel));

}  // namespace
```

Save the file and return to the Hyko Editor. Once compilation finishes, select any entity, open the Inspector, add a **Script** component, and choose `Player`.

### Supported Reflected Field Types (`HYKO_FIELD`)

| C++ Type | Inspector Widget |
| --- | --- |
| `bool` | Checkbox |
| `int` | Integer drag/input |
| `float` | Float drag/input |
| `hyko::Vec2` | 2D vector input (`x`, `y`) |
| `hyko::Vec3` | 3D vector input (`x`, `y`, `z`) |
| `hyko::Color` | RGBA color picker |
| `hyko::AssetRef` | Drag-and-drop asset path. Set `kind` to `Sprite`, `Mesh`, `Material` (image), `Prefab`, `Sound`, or `Scene` |
| enum from `HYKO_ENUM` | Dropdown of the enumerator names |
| `std::string` | Text input |
| `hyko::EntityId` | Entity reference picker |
| `std::vector<T>` | Add/remove list of one of the types above. Nested vectors are not supported |

`HYKO_ENUM` defines an `enum class` whose values are `0..N-1` in declaration order:

```cpp
HYKO_ENUM(Facing, Left, Right);
Facing facing = Facing::Left;
```

An `AssetRef` stores a project-relative path. Material fields accept image files, because materials are not separate assets. Scene fields accept `.hyko` files dropped from the Content Browser.

---

## 4. Lifecycle Callbacks

Inherit from `hyko::Behavior` and override any callbacks you need:

```cpp
class Behavior {
public:
    virtual void OnStart(Context& ctx);
    virtual void OnUpdate(Context& ctx, float dt);
    virtual void OnFixedUpdate(Context& ctx, float fixedDt);
    virtual void OnDestroy(Context& ctx);
    virtual void OnCollisionEnter(Context& ctx, EntityId other);
    virtual void OnCollisionExit(Context& ctx, EntityId other);
    virtual void OnCollisionEnter2D(Context& ctx, const ContactInfo2D& contact);
    virtual void OnCollisionExit2D(Context& ctx, const ContactInfo2D& contact);
    virtual void OnTriggerEnter2D(Context& ctx, EntityId other);
    virtual void OnTriggerExit2D(Context& ctx, EntityId other);
    virtual void OnCollisionEnter3D(Context& ctx, const ContactInfo3D& contact);
    virtual void OnCollisionExit3D(Context& ctx, const ContactInfo3D& contact);
    virtual void OnTriggerEnter3D(Context& ctx, EntityId other);
    virtual void OnTriggerExit3D(Context& ctx, EntityId other);
    virtual void OnEvent(Context& ctx, std::string_view name, std::string_view payload);
};
```

- **`OnStart(ctx)`**: Called once when Play begins, when an entity/prefab with this behavior is spawned during Play, or after a live hot reload.
- **`OnUpdate(ctx, dt)`**: Called once per frame while playing. `dt` is the frame delta in seconds (clamped to `0.25s`) multiplied by `TimeScale()`. It is `0` during hit-stop. Menus that should keep moving read `ctx.UnscaledDeltaTime()` instead.
- **`OnFixedUpdate(ctx, fixedDt)`**: Called once per physics step, immediately before that step. `fixedDt` is always `1/60` s. Scaled time controls how often it runs, so a scale of `0.5` steps half as often and a scale of `0` does not step. Apply forces and velocities here so movement stays frame-rate independent. Disabled entities are skipped.
- **`OnDestroy(ctx)`**: Called before the behavior instance is destroyed (on entity destruction, `RemoveBehavior`, scene switch, hot reload, or Stop).
- **`OnCollisionEnter(ctx, other)` / `OnCollisionExit(ctx, other)`**: Called when 2D physics contacts (or AABB overlaps when no physics world is active) begin or end.
- **`OnCollisionEnter2D` / `OnCollisionExit2D`**: 2D solid contacts, including the contact normal and point in `ContactInfo2D`.
- **`OnTriggerEnter2D` / `OnTriggerExit2D`**: 2D sensor overlaps. The other entity id is the only argument.
- **`OnCollisionEnter3D` / `OnCollisionExit3D`**: 3D solid contacts. `ContactInfo3D` carries `other`, `normal` (from this body toward the other), `point`, and `isSensor`.
- **`OnTriggerEnter3D` / `OnTriggerExit3D`**: 3D sensor overlaps.
- **`OnEvent(ctx, name, payload)`**: Called on all active behaviors when any script calls `ctx.EmitEvent(name, payload)`.

---

## 5. Value Types & Math Helpers

### `hyko::Vec2`
Supports arithmetic operators (`+`, `-`, `*`, `/`, `+=`, `-=`, `*=`, `/=`, unary `-`, `==`, `!=`, scalar multiplication on either side) and helpers:
- `float LengthSq() const`
- `float Length() const`
- `Vec2 Normalized() const` (returns `{0, 0}` if length is near zero)
- `static float Dot(Vec2 a, Vec2 b)`
- `static float Distance(Vec2 a, Vec2 b)`
- `static Vec2 Lerp(Vec2 a, Vec2 b, float t)`

### `hyko::Vec3`
3D vector (`x`, `y`, `z`) with the same arithmetic operators as `Vec2`, plus `XY()`, `LengthSq()`, `Length()`, `Normalized()`, `Dot()`, `Cross()`, `Distance()`, and `Lerp()`.

### `hyko::Quat`
Unit quaternion (`w`, `x`, `y`, `z`, identity `{1, 0, 0, 0}`) with `Identity()`, `FromAxisAngle(Vec3, float)`, `FromEuler(Vec3)` (XYZ radians), `ToEuler()`, `Conjugate()`, `Normalized()`, `Dot()`, `Slerp()`, `Quat * Quat`, and `Quat * Vec3`.

### `hyko::Color`
RGBA floating-point color (`r`, `g`, `b`, `a`, each defaulting to `1.0f`).

### `hyko::ComponentKind`
Enum for runtime component queries and manipulation:
`Transform`, `Sprite`, `Tilemap`, `BoxCollider`, `Rigidbody`, `Animator`, `Ui`, `Camera`, `ParticleEmitter`.

### `hyko::PointerState`
- `bool over` — true while the cursor is inside the game viewport.
- `Vec2 world` — cursor position in world coordinates.
- `bool left`, `right`, `middle` — mouse button states.
- `float scrollY` — vertical scroll wheel delta for the frame.

### `hyko::RayHit`
- `bool hit`
- `EntityId entity`
- `Vec2 point` — world-space hit position.
- `Vec2 normal` — surface normal at hit point.
- `float fraction` — normalized distance along the ray (`0..1`).

---

## 6. `hyko::Context` API Reference

### Logging
Formatted with `std::format` and printed to the Editor Console:
- `void Trace(fmt, args...)`
- `void Info(fmt, args...)`
- `void Warn(fmt, args...)`
- `void Error(fmt, args...)`

### Time
- `float Time()` — elapsed scaled play time in seconds since Play started. Hit-stop and slow motion do not advance it.
- `float DeltaTime()` — current callback's delta in seconds. During `OnUpdate` this is the scaled frame delta. During `OnFixedUpdate` it matches `fixedDt`.
- `float UnscaledDeltaTime()` — wall-clock frame delta, ignoring time scale. Use this for pause menus and other UI that should stay responsive at time scale `0`.
- `float TimeScale()` / `void SetTimeScale(float scale)` — `1` is normal speed, `0.5` is slow motion, and `0` freezes scaled simulation (physics, `OnFixedUpdate`, animators, particles) while `OnUpdate` still runs with `dt == 0`. Negative and non-finite values are clamped to `0`.

The editor viewport toolbar can **Pause** play mode and **Step** a single `1/60` s frame. Editor pause freezes the whole simulation, including UI. `SetTimeScale(0)` does not: scripts still receive `OnUpdate` and can animate from `UnscaledDeltaTime()`.

### Window and cursor
`game.json` can start the runtime with `window.mode` set to `windowed`, `fullscreen`, or `borderless`, and `window.icon` set to a project-relative image. Scripts can change the same things while running. Stopping play in the editor restores the editor window and shows the cursor again.

- `void SetDisplayMode(DisplayMode mode)` / `DisplayMode GetDisplayMode()` — `Windowed`, `Fullscreen` (exclusive video mode), or `Borderless` (undecorated window over the desktop resolution).
- `void SetResolution(int width, int height)` — window size, or the exclusive video mode. Sizes below 1 are ignored. Borderless stays on the monitor and applies the size when the game returns to a window.
- `int WindowWidth()` / `int WindowHeight()` — current client size in screen pixels.
- `bool SetWindowIcon(std::string_view path)` — loads an image asset. An empty path clears the icon. False when the file cannot be read.
- `void SetCursorVisible(bool visible)` / `bool CursorVisible()`
- `void SetCursorLocked(bool locked)` / `bool CursorLocked()` — lock hides the cursor and keeps mouse look working when the pointer leaves the view. Unlock restores the visibility flag.

### Timers, easing, and other scripts
Timers use scaled `OnUpdate` time, so hit-stop and time scale `0` pause them. `After(0)` runs on the next `OnUpdate`, not during the call that scheduled it. A callback can schedule more work without running it in the same tick. Destroying the behavior drops its timers.

- `TimerId After(float seconds, std::function<void(Context&)> callback)`
- `TimerId Every(float seconds, std::function<void(Context&)> callback)` — at most once per update
- `TimerId Tween(float seconds, std::function<void(Context&, float t)> apply, Ease ease = Ease::Linear)` — `t` is eased progress from 0 to 1. A non-positive duration calls `apply` once with `t == 1` immediately
- `void Cancel(TimerId id)`
- `float ApplyEase(Ease ease, float t)` — `Linear`, quad, cubic, sine, and `OutBack`. `t` is clamped to `0..1`

`ReadField` / `WriteField` copy a reflected field on any behavior, including this one. They return false when the behavior, field, or type does not match, and a failed write leaves the field unchanged. Supported types are the same as `HYKO_FIELD`, including enums and vectors.

```cpp
float speed = 0.0f;
if (ctx.ReadField(enemy, "Patrol", "speed", speed)) {
    ctx.WriteField(enemy, "Patrol", "speed", speed + 1.0f);
}
```

### Screen transitions
These cover the presented image, including HUD. Progress moves with unscaled time, so a fade continues during hit-stop. Editor pause still freezes it.

- `void FadeOut(float seconds, Vec3 color)` — starts clear and covers the screen.
- `void FadeIn(float seconds, Vec3 color)` — starts covered and reveals the screen.
- `void WipeOut(float seconds, Vec2 direction, Vec3 color)` — `direction` is screen space. `(1, 0)` covers left to right. `(0, 1)` covers from the bottom.
- `void WipeIn(float seconds, Vec2 direction, Vec3 color)` — the reverse wipe.

A running transition survives a scene change. Opening a scene in the editor clears it. Softness and the default wipe direction come from the scene's post-processing settings.

### Entity & Hierarchy
- `EntityId Entity()` — the entity this behavior is attached to.
- `EntityId Create(std::string_view name, EntityId parent = kNullEntity)` — creates a new entity.
- `void Destroy(EntityId id)` — destroys an entity and its subtree (safely deferred when called inside callbacks).
- `bool Exists(EntityId id)` — returns true if `id` refers to a live entity.
- `EntityId Find(std::string_view name)` — returns the first entity matching `name`, or `kNullEntity`.
- `std::vector<EntityId> FindAll(std::string_view name)` — returns all entities matching `name`.
- `std::string Name(EntityId id)` / `void SetName(EntityId id, std::string_view name)`
- `EntityId Parent(EntityId id)` / `bool SetParent(EntityId id, EntityId parent)`
- `int ChildCount(EntityId id)` / `EntityId ChildAt(EntityId id, int index)` / `std::vector<EntityId> Children(EntityId id)`

### Transforms
2D convenience helpers (operating on XY and Z-axis roll):
- `Vec2 Position(EntityId id)` / `void SetPosition(EntityId id, Vec2 value)` — local position (teleports physics bodies automatically).
- `void Translate(EntityId id, Vec2 delta)` — adds `delta` to local position.
- `float Rotation(EntityId id)` / `void SetRotation(EntityId id, float radians)` — local rotation in radians.
- `Vec2 Scale(EntityId id)` / `void SetScale(EntityId id, Vec2 value)` — local scale.
- `Vec2 WorldPosition(EntityId id)`
- `float WorldRotation(EntityId id)`
- `Vec2 WorldScale(EntityId id)`

3D transform helpers:
- `Vec3 Position3D(EntityId id)` / `void SetPosition3D(EntityId id, Vec3 value)` / `void Translate3D(EntityId id, Vec3 delta)`
- `Quat Rotation3D(EntityId id)` / `void SetRotation3D(EntityId id, Quat value)`
- `Vec3 Scale3D(EntityId id)` / `void SetScale3D(EntityId id, Vec3 value)`
- `Vec3 WorldPosition3D(EntityId id)` / `Quat WorldRotation3D(EntityId id)` / `Vec3 WorldScale3D(EntityId id)`

### Components & Behaviors
- `bool HasComponent(EntityId id, ComponentKind kind)`
- `bool AddComponent(EntityId id, ComponentKind kind)`
- `bool RemoveComponent(EntityId id, ComponentKind kind)`
- `bool HasBehavior(EntityId id, std::string_view name)`
- `bool AddBehavior(EntityId id, std::string_view name)` — attaches a registered behavior with default fields and starts it if playing.
- `bool RemoveBehavior(EntityId id, std::string_view name)` — invokes `OnDestroy` and removes the behavior.

### Sprites & Sorting
- `std::string Sprite(EntityId id)` / `void SetSprite(EntityId id, std::string_view path)` — sprite asset path (adds a `Sprite` component if missing).
- `Color SpriteTint(EntityId id)` / `void SetSpriteTint(EntityId id, Color color)`
- `int SpriteFrame(EntityId id)` / `void SetSpriteFrame(EntityId id, int frame)`
- `std::string SpriteAnimation(EntityId id)` / `void SetSpriteAnimation(EntityId id, std::string_view clip)`
- `std::string SortingLayer(EntityId id)` / `void SetSortingLayer(EntityId id, std::string_view layer)` — applies to Sprite, Tilemap, and ParticleEmitter components.
- `int OrderInLayer(EntityId id)` / `void SetOrderInLayer(EntityId id, int order)`

### Input & Pointer
Actions are configured in `<project>/assets/input.json` (or the Editor's Input panel). Stick axes use a radial deadzone. Pad bindings may pin a `padSlot` (`-1` = any connected pad).
- `bool IsActionHeld(std::string_view name)`
- `bool IsActionPressed(std::string_view name)`
- `bool IsActionReleased(std::string_view name)`
- `float ActionValue(std::string_view name)` — axis or button value (`-1..1` or `0..1`).
- `PointerState Pointer()`
- `bool ClearActionBindings(name)` / `BindActionKey(name, key, scale)` / `BindActionPadButton(...)` / `BindActionPadAxis(...)`
- `bool SaveInputOverrides()` / `bool LoadInputOverrides()` — user remaps under `<user-data>/Hyko/<project>/input-overrides.json`
- `void BeginRebind(name)` / `bool PollRebind()` / `void CancelRebind()` — replace bindings with the next key or pad button
- `void SetGamepadRumble(slot, lowFreq, highFreq, durationSec)` — Windows XInput; no-op elsewhere

### Physics (2D & 3D Namespaces)
Target 2D or 3D physics explicitly via `ctx.Physics2D()` and `ctx.Physics3D()`:
- `ctx.Physics2D()` (Box2D): `SetGravity`, `Gravity`, `Velocity`, `SetVelocity`, `ApplyForce`, `ApplyImpulse`, `GravityScale`, `SetGravityScale`, `AngularVelocity`, `SetAngularVelocity`, `Raycast(Vec2 origin, Vec2 translation, mask)`, `RaycastAll`, `OverlapCircle`, `OverlapBox`.
- `ctx.Physics3D()` (Jolt): `SetGravity`, `Gravity`, `Velocity` (`Vec3`), `SetVelocity`, `ApplyForce`, `ApplyImpulse`, `GravityScale`, `SetGravityScale`, `AngularVelocity` (`Vec3`), `SetAngularVelocity`, `Raycast(Vec3 origin, Vec3 translation, mask)` -> `RayHit3D`, `RaycastAll`, `SphereCast`, `OverlapSphere`, `OverlapBox(center, halfExtents, rotation, mask)`, `SetCharacterVelocity`, `CharacterGrounded`, `CharacterGroundNormal`.

`translation` is the ray or sweep direction multiplied by its length. A mask of `0xFFFFFFFF` hits every layer. `SetCharacterVelocity` sets the desired walk velocity of a character controller; a non-zero Y replaces the vertical speed for that step, and the world applies gravity. `OnFixedUpdate` runs once per step. When both worlds are simulating, that callback follows the 2D clock.

For convenience in 2D scripts, `Velocity`, `SetVelocity`, `ApplyForce`, `ApplyImpulse`, `GravityScale`, `SetGravityScale`, `AngularVelocity`, `SetAngularVelocity`, and `Raycast` are also available directly on `Context`.

### Animator
- `void SetBool(EntityId id, std::string_view name, bool value)` / `bool GetBool(EntityId id, std::string_view name)`
- `void SetFloat(EntityId id, std::string_view name, float value)` / `float GetFloat(EntityId id, std::string_view name)`
- `void SetTrigger(EntityId id, std::string_view name)`
- `std::string AnimatorState(EntityId id)` — current state name.
- `void SetApplyRootMotion(EntityId id, bool enabled)` / `bool GetApplyRootMotion(EntityId id)`
- `Vec3 RootMotionDelta(EntityId id)` / `Quat RootMotionRotation(EntityId id)` — last-frame root motion when apply-root-motion is enabled.
- `void SetTwoBoneIkTarget(EntityId id, EntityId targetEntity, Vec3 targetPosition, float weight = 1.0f)` — creates `TwoBoneIk` if missing.
- `void SetLookAtIkTarget(EntityId id, EntityId targetEntity, Vec3 targetPosition, float weight = 1.0f)` — creates `LookAtIk` if missing.

### Camera
- `EntityId PrimaryCamera()` — returns the current primary camera entity, or `kNullEntity`.
- `void SetPrimaryCamera(EntityId id)` — marks `id` as the primary camera (clearing `primary` on others).
- `float CameraSize(EntityId id)` / `void SetCameraSize(EntityId id, float size)` — half vertical view in world units.

### Tilemap
- `int TileAt(EntityId id, int x, int y)` — returns the frame index at cell `(x, y)` or `-1` if empty/out of bounds.
- `void SetTile(EntityId id, int x, int y, int frame)` — sets cell `(x, y)` (`-1` clears the cell).

### Particles
- `float ParticleRate(EntityId id)` / `void SetParticleRate(EntityId id, float rate)` — particles spawned per second (`0` pauses emission).
- `int ParticleCount(EntityId id)` — currently active particles for this emitter.
- `void SetParticleColors(EntityId id, Color start, Color end)`
- `void PlayParticles(EntityId id)` — starts or restarts rate emission. Living particles stay. A non-looping emitter emits for its duration.
- `void StopParticles(EntityId id)` — stops rate emission. Living particles finish their lifetime.
- `void BurstParticles(EntityId id, int count)` — spawns `count` particles immediately, even when stopped or the rate is `0`.

### In-Game UI
Focus navigates with `ui_left` / `ui_right` / `ui_up` / `ui_down`, cycles with `ui_tab`, submits with `ui_submit`, and clears with `ui_cancel`. Widgets may set explicit `navUp` / `navDown` / `navLeft` / `navRight` neighbors. Style colors cover Normal / Hovered / Focused / Pressed / Disabled.
- `bool UiClicked(EntityId id)` — true on the frame a button or toggle was clicked, a text field was submitted with Enter, or a slider drag was released.
- `bool UiHovered(EntityId id)`
- `bool UiFocused(EntityId id)`
- `void SetUiDisabled(EntityId id, bool disabled)` / `bool UiDisabled(EntityId id)`
- `std::string UiText(EntityId id)` / `void SetUiText(EntityId id, std::string_view text)` — labels, buttons, and text fields. Setting the text of the focused field moves the caret to the end.
- `float UiValue(EntityId id)` / `void SetUiValue(EntityId id, float value)` — bar fill (`0..1`), slider value (`min..max`), or `0`/`1` for a toggle.
- `bool UiChecked(EntityId id)` / `void SetUiChecked(EntityId id, bool checked)` — toggle checkbox.
- `Vec2 UiScroll(EntityId id)` / `void SetUiScroll(EntityId id, Vec2 scroll)` — scroll view offset. Positive Y reveals content below the top of the view.
- `void SetUiColor(EntityId id, Color color)` — panel/button/bar background color.
- `void SetUiFill(EntityId id, Color color)` — bar, slider, and toggle fill color.

### World text
- `std::string Text(EntityId id)` / `void SetText(EntityId id, std::string_view text)` — the string on a world-space text component. Does nothing when that component is missing. Spawn a prefab that already has the component for floating numbers and speech.

### Debug drawing
Shapes are queued during play and drawn as an overlay after the lit scene and before the HUD. They are world-space lines, so the same calls work for an orthographic 2D camera and a perspective 3D camera. Depth testing is off, which keeps rays and hitboxes visible through geometry. Nothing is drawn while the editor is in edit mode.

`duration` is seconds of scaled time. `0` keeps the shape until the next play tick, so a ray cast this frame is visible for that frame. Editor pause skips the tick, so the last shapes stay on screen while you inspect them. A scene change clears the queue. The default color is green.

- `void DebugLine(Vec3 start, Vec3 end, Color color = kDebugColor, float duration = 0)` — also `DebugLine(Vec2, Vec2, ...)`, which draws on `z = 0`.
- `void DebugRect(Vec2 center, Vec2 halfExtents, float rotationRadians = 0, Color color = kDebugColor, float duration = 0)` — four edges in the XY plane. `halfExtents` matches `OverlapBox`.
- `void DebugCircle(Vec3 center, float radius, Color color = kDebugColor, float duration = 0)` — a 32-segment ring in the XY plane. Also `DebugCircle(Vec2, float, ...)`.
- `void DebugBox(Vec3 center, Vec3 halfExtents, Quat rotation = Quat::Identity(), Color color = kDebugColor, float duration = 0)` — 12 edges. `halfExtents` matches `OverlapBox` on `Physics3D`.
- `void DebugSphere(Vec3 center, float radius, Color color = kDebugColor, float duration = 0)` — three great circles.

```cpp
void OnUpdate(hyko::Context& ctx, float) override {
    const hyko::Vec2 origin = ctx.WorldPosition(ctx.Entity());
    const hyko::Vec2 translation{4.0f, 0.0f};
    ctx.DebugLine(origin, origin + translation);
    const hyko::RayHit hit = ctx.Raycast(origin, translation);
    if (hit.hit) {
        ctx.DebugCircle(hit.point, 0.15f, {1.0f, 0.3f, 0.2f, 1.0f}, 0.4f);
    }
    ctx.DebugBox(ctx.WorldPosition3D(ctx.Entity()), {0.5f, 0.5f, 0.5f}, ctx.WorldRotation3D(ctx.Entity()));
}
```

### Audio
- `void PlaySound(std::string_view path, float volume = 1.0f)` — plays a sound effect (e.g., `"sounds/jump.wav"`) on the SFX bus.
- `VoiceHandle PlayMusic(std::string_view path, float volume = 1.0f, bool loop = true)` — streams music from disk (e.g., `"music/theme.ogg"`). A null handle means playback did not start.
- `VoiceHandle CrossfadeMusic(std::string_view path, float seconds, float volume = 1.0f)` — fades out the current music and fades the new stream in. A non-positive `seconds` cuts over immediately.
- `void FadeOut(VoiceHandle voice, float seconds)` / `void StopVoice(VoiceHandle voice)` / `void PauseVoice` / `void ResumeVoice`
- `void SetVoiceVolume(VoiceHandle voice, float volume)` / `void SetVoicePitch(VoiceHandle voice, float pitch)` / `void SetVoicePan(VoiceHandle voice, float pan)` — pan is `-1` (left) to `1` (right). Pitch is a factor, `1` is normal.
- `void SetVoiceLooping(VoiceHandle voice, bool loop)`
- `void SetAudioBusVolume(AudioBus bus, float volume)` / `float AudioBusVolume(AudioBus bus)` — `AudioBus::Master`, `AudioBus::Music`, and `AudioBus::Sfx`. Volume is linear gain. Values below `0` become `0`.
- `void SetAudioBusMuted(AudioBus bus, bool muted)` / `bool AudioBusMuted(AudioBus bus)` — mute silences the bus and keeps the stored volume.
- `bool SaveAudioSettings()` / `bool LoadAudioSettings()` — persist the three bus volumes and mutes for a settings menu. The file lives next to save slots (`audio-settings.json`). The runtime loads it on startup when it already exists.

### Prefabs & Scene Management
- `EntityId Instantiate(std::string_view path, Vec2 position)` — spawns a prefab (e.g., `"prefabs/bullet.prefab"`) at `position`.
- `bool LoadScene(std::string_view id)` — schedules a runtime scene switch (e.g., `"scenes/level2.hyko"`).
- `void DontDestroy(EntityId id)` — marks an entity and its descendants as persistent across runtime scene switches.

### Progress & Save Files
Key-value player progress stored in versioned slots (atomic temp+rename writes):
- `void SetProgressBool(key, bool)` / `bool ProgressBool(key, fallback)`
- `void SetProgressInt(key, int)` / `int ProgressInt(key, fallback)`
- `void SetProgressFloat(key, float)` / `float ProgressFloat(key, fallback)`
- `void SetProgressVec2(key, Vec2)` / `Vec2 ProgressVec2(key, fallback)`
- `void SetProgressString(key, std::string_view)` / `std::string ProgressString(key, fallback)`
- `bool SaveGame(std::string_view slot)` — JSON to `<user-data>/Hyko/<project>/saves/<slot>.save.json`. User data is `%APPDATA%` on Windows, `~/Library/Application Support` on macOS, and `$XDG_DATA_HOME` (or `~/.local/share`) on Linux. If that directory cannot be resolved, the file is written under the project `saves/` folder instead.
- `bool LoadGame(std::string_view slot)` — loads progress from that JSON slot.
- `bool SaveGameBinary(std::string_view slot)` / `bool LoadGameBinary(std::string_view slot)` — compact binary at `<slot>.save`.

### Localization
Load `assets/locale/strings.json` (or `.csv`) on startup. Prefer `locId` on UI / Text components so captions resolve at render time.
- `bool SetLanguage(std::string_view language)` — switches language and persists to `locale.json` under user data.
- `std::string Language()`
- `std::string Localize(std::string_view id, std::string_view fallback = {})`

### Custom Script Events
- `void EmitEvent(std::string_view name, std::string_view payload = {})` — broadcasts a named event with an optional string payload to all active behaviors via `Behavior::OnEvent`.

---

## 7. Practical Examples

### Grounded Check with Raycast & Prefab Spawning

```cpp
#include "hyko/Behavior.h"

namespace {

struct Turret : hyko::Behavior {
    float cooldown = 1.0f;
    float timer = 0.0f;

    void OnUpdate(hyko::Context& ctx, float dt) override {
        timer -= dt;
        const hyko::Vec2 origin = ctx.WorldPosition(ctx.Entity());
        const hyko::RayHit hit = ctx.Raycast(origin, {10.0f, 0.0f});
        if (hit.hit && ctx.Name(hit.entity) == "Player" && timer <= 0.0f) {
            ctx.Instantiate("prefabs/bullet.prefab", origin + hyko::Vec2{0.6f, 0.0f});
            ctx.PlaySound("sounds/shoot.wav", 0.8f);
            timer = cooldown;
        }
    }
};

HYKO_BEHAVIOR(Turret, HYKO_FIELD(cooldown));

}  // namespace
```

### Decoupled Score UI Using Custom Events

```cpp
#include "hyko/Behavior.h"
#include <format>

namespace {

struct ScoreHud : hyko::Behavior {
    int score = 0;

    void OnEvent(hyko::Context& ctx, std::string_view name, std::string_view payload) override {
        if (name == "coin_collected") {
            score += 1;
            ctx.SetUiText(ctx.Entity(), std::format("Coins: {}", score));
            ctx.SetProgressInt("coins", score);
        }
        (void)payload;
    }
};

HYKO_BEHAVIOR(ScoreHud, HYKO_FIELD(score));

}  // namespace
```

### UI Button, Save/Load, and Scene Switching

```cpp
#include "hyko/Behavior.h"

namespace {

struct PlayButton : hyko::Behavior {
    std::string targetScene = "scenes/level1.hyko";

    void OnUpdate(hyko::Context& ctx, float) override {
        if (ctx.UiClicked(ctx.Entity())) {
            ctx.LoadGame("slot1");
            ctx.LoadScene(targetScene);
        }
    }
};

HYKO_BEHAVIOR(PlayButton, HYKO_FIELD(targetScene));

}  // namespace
```

#pragma once

#include "hyko/Audio.h"
#include "hyko/EntityId.h"
#include "hyko/Font.h"
#include "hyko/Handle.h"
#include "hyko/Shading.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hyko {

// Which simulation owns the previous pose used for render interpolation.
// Off leaves drawing on the authoritative transform.
enum class PoseSmoothing : std::uint8_t {
    Off = 0,
    Physics2D,
    Physics3D,
};

struct TransformComponent {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};
    // Render-only. Not saved. `position` / `rotation` stay the physics pose.
    glm::vec3 previousPosition{0.0f};
    glm::quat previousRotation{1.0f, 0.0f, 0.0f, 0.0f};
    PoseSmoothing smoothing = PoseSmoothing::Off;

    float ZRadians() const { return glm::roll(rotation); }

    // Replaces the roll and keeps pitch and yaw.
    void SetZRadians(float radians) {
        glm::vec3 euler = glm::eulerAngles(rotation);
        euler.z = radians;
        rotation = glm::quat(euler);
    }
};

inline void ClearPoseSmoothing(TransformComponent& transform) {
    transform.previousPosition = transform.position;
    transform.previousRotation = transform.rotation;
    transform.smoothing = PoseSmoothing::Off;
}

// UV rectangle of a texture owned by ResourceManager. A null handle draws as a
// solid tinted quad. Resolve the handle at the use site; do not store the pointer.
struct SubTexture {
    TextureHandle texture;
    glm::vec2 uvMin{0.0f, 0.0f};
    glm::vec2 uvMax{1.0f, 1.0f};
};

enum class ShapeKind {
    Square,
    Circle,
    Triangle,
    Diamond,
    Hexagon,
    Star,
};

struct SpriteComponent {
    glm::vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
    // Drawn when `spritePath` is empty and no `subTexture` is bound.
    ShapeKind shape = ShapeKind::Square;
    // Empty path draws `shape` tinted with `tint`. `asset` is the loaded file, when it resolved.
    std::string spritePath;
    SpriteHandle asset;
    // Empty animation holds `frame` as a grid index. Otherwise `frame` is the position in that clip.
    std::string animation;
    int frame = 0;
    // 0 uses the clip's own frames per second.
    float framesPerSecond = 0.0f;
    float accumulator = 0.0f;
    std::string sortingLayer = "Default";
    int orderInLayer = 0;
    bool flipX = false;
    bool flipY = false;
    BlendMode blend = BlendMode::Alpha;
    // Empty paths use the built-in sprite shader.
    ShaderBinding shader;
    // Optional tangent-space normal map used by 2D lighting.
    std::string normalMapPath;
    TextureHandle normalMap;
    // Direct texture for callers that are not using a sprite file. Ignored while `asset` resolves.
    SubTexture subTexture;
    // Outgoing clip while an animator crossfade is in progress. Not saved.
    std::string blendAnimation;
    int blendFrame = 0;
    float blendAccumulator = 0.0f;
    // Weight of the current clip. 0 shows only the outgoing clip, 1 shows only the current clip.
    float blendWeight = 1.0f;
};

struct ShapeComponent {
    ShapeKind kind = ShapeKind::Square;
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    std::string sortingLayer = "Default";
    int orderInLayer = 0;
    BlendMode blend = BlendMode::Alpha;
    // Empty paths use the built-in sprite shader.
    ShaderBinding shader;

    friend bool operator==(const ShapeComponent&, const ShapeComponent&) = default;
};

namespace PhysicsLayer2D {
inline constexpr std::uint64_t Default = 1ULL << 0;
inline constexpr std::uint64_t World = 1ULL << 1;
inline constexpr std::uint64_t Player = 1ULL << 2;
inline constexpr std::uint64_t Enemy = 1ULL << 3;
inline constexpr std::uint64_t Projectile = 1ULL << 4;
inline constexpr std::uint64_t Trigger = 1ULL << 5;
inline constexpr std::uint64_t All = 0xFFFFFFFFFFFFFFFFULL;
}  // namespace PhysicsLayer2D

struct Physics2DSettings {
    glm::vec2 gravity{0.0f, -10.0f};
    float fixedDeltaTime = 1.0f / 60.0f;

    friend bool operator==(const Physics2DSettings&, const Physics2DSettings&) = default;
};

struct BoxColliderComponent {
    // Local to the entity, in the same space as a sprite's unit quad.
    // Half extents of 0.5 match a sprite before its transform scale.
    glm::vec2 offset{0.0f, 0.0f};
    glm::vec2 halfExtents{0.5f, 0.5f};
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    // Overlaps report contacts and do not push.
    bool sensor = false;
    // A dynamic body can pass upward through this box and land on it from above.
    bool oneWay = false;
    std::uint64_t categoryBits = PhysicsLayer2D::Default;
    std::uint64_t maskBits = PhysicsLayer2D::All;

    friend bool operator==(const BoxColliderComponent&, const BoxColliderComponent&) = default;
};

struct CircleCollider2DComponent {
    glm::vec2 offset{0.0f, 0.0f};
    float radius = 0.5f;
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint64_t categoryBits = PhysicsLayer2D::Default;
    std::uint64_t maskBits = PhysicsLayer2D::All;

    friend bool operator==(const CircleCollider2DComponent&, const CircleCollider2DComponent&) = default;
};

struct CapsuleCollider2DComponent {
    glm::vec2 offset{0.0f, 0.0f};
    float radius = 0.25f;
    // Total capsule height along local Y, including both hemispherical end caps.
    float height = 1.0f;
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint64_t categoryBits = PhysicsLayer2D::Default;
    std::uint64_t maskBits = PhysicsLayer2D::All;

    friend bool operator==(const CapsuleCollider2DComponent&, const CapsuleCollider2DComponent&) = default;
};

struct PolygonCollider2DComponent {
    glm::vec2 offset{0.0f, 0.0f};
    // Convex hull vertices in local space (up to 8 vertices).
    std::vector<glm::vec2> points{
        {0.0f, 0.5f},
        {-0.5f, -0.5f},
        {0.5f, -0.5f},
    };
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint64_t categoryBits = PhysicsLayer2D::Default;
    std::uint64_t maskBits = PhysicsLayer2D::All;

    friend bool operator==(const PolygonCollider2DComponent&, const PolygonCollider2DComponent&) = default;
};

enum class Joint2DType {
    Distance,
    Revolute,
    Weld,
    Prismatic,
};

struct Joint2DComponent {
    Joint2DType type = Joint2DType::Distance;
    EntityId connectedEntity = kNullEntity;
    glm::vec2 localAnchorA{0.0f, 0.0f};
    glm::vec2 localAnchorB{0.0f, 0.0f};
    bool collideConnected = false;

    // Distance joint parameters.
    float length = 1.0f;
    bool enableSpring = false;
    float hertz = 2.0f;
    float dampingRatio = 0.5f;
    float minLength = 0.0f;
    float maxLength = 100.0f;

    // Revolute & Prismatic shared limit/motor parameters.
    bool enableLimit = false;
    float lowerAngle = -0.5f;
    float upperAngle = 0.5f;
    float lowerTranslation = -1.0f;
    float upperTranslation = 1.0f;
    glm::vec2 localAxisA{1.0f, 0.0f};
    bool enableMotor = false;
    float motorSpeed = 0.0f;
    float maxMotorTorque = 10.0f;
    float maxMotorForce = 10.0f;

    // Weld joint parameters.
    float linearHertz = 0.0f;
    float angularHertz = 0.0f;

    friend bool operator==(const Joint2DComponent&, const Joint2DComponent&) = default;
};

enum class BodyType {
    Static,
    Kinematic,
    Dynamic,
};

// A collider with no rigidbody is a static body. This component makes it dynamic or kinematic.
struct RigidbodyComponent {
    BodyType type = BodyType::Dynamic;
    float gravityScale = 1.0f;
    bool fixedRotation = false;
    float linearDamping = 0.0f;

    friend bool operator==(const RigidbodyComponent&, const RigidbodyComponent&) = default;
};

namespace PhysicsLayer3D {
inline constexpr std::uint32_t Default = 1u << 0;
inline constexpr std::uint32_t World = 1u << 1;
inline constexpr std::uint32_t Player = 1u << 2;
inline constexpr std::uint32_t Enemy = 1u << 3;
inline constexpr std::uint32_t Projectile = 1u << 4;
inline constexpr std::uint32_t Trigger = 1u << 5;
inline constexpr std::uint32_t All = 0xFFFFFFFFu;
}  // namespace PhysicsLayer3D

struct Physics3DSettings {
    glm::vec3 gravity{0.0f, -10.0f, 0.0f};
    float fixedDeltaTime = 1.0f / 60.0f;

    friend bool operator==(const Physics3DSettings&, const Physics3DSettings&) = default;
};

enum class AnimatorParamType {
    Bool,
    Float,
    Trigger,
};

struct AnimatorParameter {
    std::string name;
    AnimatorParamType type = AnimatorParamType::Bool;
    bool boolean = false;
    float number = 0.0f;
    // Set by scripts. Cleared when a transition that tests it fires. Not saved.
    bool trigger = false;

    friend bool operator==(const AnimatorParameter&, const AnimatorParameter&) = default;
};

enum class AnimatorCompare {
    Greater,
    Less,
    True,
    False,
};

struct AnimatorCondition {
    std::string parameter;
    AnimatorCompare op = AnimatorCompare::True;
    float threshold = 0.0f;

    friend bool operator==(const AnimatorCondition&, const AnimatorCondition&) = default;
};

// Fired when playback passes `time` on the state's clip. Not a runtime latch.
struct AnimationEvent {
    std::string name;
    // Seconds from the start of the clip. A sprite frame N is stored as N / fps.
    float time = 0.0f;

    friend bool operator==(const AnimationEvent&, const AnimationEvent&) = default;
};

struct AnimatorTransition {
    std::string to;
    // Seconds to crossfade into `to`. 0 switches immediately.
    float blendDuration = 0.0f;
    // When set, the clip must have reached `exitTime` before the transition can fire.
    // An empty condition list is then allowed. Without this flag, empty conditions never fire.
    bool hasExitTime = false;
    // Normalized 0–1. 1 waits until the clip finishes.
    float exitTime = 1.0f;
    std::vector<AnimatorCondition> conditions;

    friend bool operator==(const AnimatorTransition&, const AnimatorTransition&) = default;
};

enum class AnimatorStateKind {
    Clip,
    BlendTree1D,
    BlendTree2D,
};

struct BlendTreeMotion {
    std::string clip;
    // 1D threshold along blendParameter.
    float threshold = 0.0f;
    // 2D position in (blendParameter, blendParameterY) space.
    float positionX = 0.0f;
    float positionY = 0.0f;

    friend bool operator==(const BlendTreeMotion&, const BlendTreeMotion&) = default;
};

struct AnimatorState {
    std::string name;
    AnimatorStateKind kind = AnimatorStateKind::Clip;
    // Sprite clip name, or a skeletal clip name on the entity's mesh (Clip kind).
    std::string clip;
    // Float parameter driving 1D blend or the X axis of a 2D blend.
    std::string blendParameter;
    // Float parameter driving the Y axis of a 2D blend.
    std::string blendParameterY;
    std::vector<BlendTreeMotion> motions;
    bool loop = true;
    float speed = 1.0f;
    std::vector<AnimatorTransition> transitions;
    std::vector<AnimationEvent> events;
    // Graph layout. Written only after the user drags the node.
    bool graphPlaced = false;
    float graphX = 0.0f;
    float graphY = 0.0f;

    friend bool operator==(const AnimatorState&, const AnimatorState&) = default;
};

enum class AnimatorLayerBlend {
    Override,
    Additive,
};

// Empty `joints` means every bone. Otherwise only listed joints are affected (weight 1).
struct BoneMask {
    std::vector<std::string> joints;

    friend bool operator==(const BoneMask&, const BoneMask&) = default;
};

// Additional animator layer. Base layer 0 uses AnimatorComponent::states / entry / playback fields.
struct AnimatorLayer {
    std::string name;
    float weight = 1.0f;
    AnimatorLayerBlend blend = AnimatorLayerBlend::Override;
    BoneMask mask;
    std::string entry;
    std::vector<AnimatorState> states;
    // Runtime playback. Not saved.
    std::string current;
    float time = 0.0f;
    float previousTime = 0.0f;
    std::string previous;
    float blendAmount = 1.0f;
    float blendDuration = 0.0f;
    float blendElapsed = 0.0f;
    bool previousLoop = true;
    float previousSpeed = 1.0f;
    std::string previousState;

    bool operator==(const AnimatorLayer& other) const {
        return name == other.name && weight == other.weight && blend == other.blend && mask == other.mask &&
            entry == other.entry && states == other.states;
    }
};

// Drives a sprite clip or a skeletal clip from the same parameters.
// `current`, `previousState`, and the playback fields are runtime and are not saved.
struct AnimatorComponent {
    std::string entry = "Idle";
    std::string current;
    std::vector<AnimatorParameter> parameters;
    std::vector<AnimatorState> states;
    std::vector<AnimatorLayer> layers;
    bool applyRootMotion = false;
    float time = 0.0f;
    float previousTime = 0.0f;
    std::string previous;
    float blend = 1.0f;
    float blendDuration = 0.0f;
    float blendElapsed = 0.0f;
    bool previousLoop = true;
    float previousSpeed = 1.0f;
    // State name blended away from. Runtime only, for the animator graph.
    std::string previousState;
    // Last-frame root motion. Runtime only.
    glm::vec3 rootMotionDelta{0.0f};
    glm::quat rootMotionRotation{1.0f, 0.0f, 0.0f, 0.0f};

    bool operator==(const AnimatorComponent& other) const {
        return entry == other.entry && current == other.current && parameters == other.parameters &&
            states == other.states && layers == other.layers && applyRootMotion == other.applyRootMotion;
    }
};

// Analytical two-bone IK applied after animator pose evaluation.
struct TwoBoneIkComponent {
    std::string rootBone;
    std::string midBone;
    std::string tipBone;
    EntityId targetEntity = kNullEntity;
    glm::vec3 targetPosition{0.0f};
    EntityId hintEntity = kNullEntity;
    glm::vec3 hintPosition{0.0f, 1.0f, 0.0f};
    float weight = 1.0f;
    bool enabled = true;

    friend bool operator==(const TwoBoneIkComponent&, const TwoBoneIkComponent&) = default;
};

// Rotates a bone toward a target with optional yaw/pitch clamps (degrees).
struct LookAtIkComponent {
    std::string bone;
    EntityId targetEntity = kNullEntity;
    glm::vec3 targetPosition{0.0f};
    float weight = 1.0f;
    float maxYawDegrees = 90.0f;
    float maxPitchDegrees = 60.0f;
    bool enabled = true;

    friend bool operator==(const LookAtIkComponent&, const LookAtIkComponent&) = default;
};

inline AnimatorComponent DefaultAnimator() {
    AnimatorComponent animator;
    animator.entry = "Idle";
    AnimatorState idle;
    idle.name = "Idle";
    animator.states.push_back(std::move(idle));
    AnimatorParameter speed;
    speed.name = "speed";
    speed.type = AnimatorParamType::Float;
    animator.parameters.push_back(std::move(speed));
    AnimatorParameter grounded;
    grounded.name = "isGrounded";
    grounded.type = AnimatorParamType::Bool;
    grounded.boolean = true;
    animator.parameters.push_back(std::move(grounded));
    return animator;
}

enum class UiWidget {
    Panel,
    Label,
    Button,
    Bar,
    Image,
    Slider,
    Toggle,
    TextInput,
    ScrollView,
    HorizontalLayout,
    VerticalLayout,
    GridLayout,
};

enum class UiScaleMode {
    World,
    Screen,
};

inline bool IsUiLayout(UiWidget kind) {
    return kind == UiWidget::HorizontalLayout || kind == UiWidget::VerticalLayout || kind == UiWidget::GridLayout;
}

inline bool IsUiFocusable(UiWidget kind) {
    return kind == UiWidget::Button || kind == UiWidget::Slider || kind == UiWidget::Toggle ||
        kind == UiWidget::TextInput || kind == UiWidget::ScrollView;
}

inline bool IsUiContainer(UiWidget kind) {
    return kind == UiWidget::Panel || kind == UiWidget::ScrollView || IsUiLayout(kind);
}

// Anchored to the parent UI widget (if any) or the active camera view.
// (0, 0) is bottom-left and (1, 1) is top-right. When anchorMin == anchorMax,
// `size` is the widget's dimensions in world units; when stretched on an axis,
// `size` is added to the anchor span (so 0 fills the anchor span exactly).
// `hovered`, `focused`, and `clicked` last until the next scene update and are not saved.
struct UiComponent {
    UiWidget kind = UiWidget::Panel;
    bool visible = true;
    int zOrder = 0;
    glm::vec2 anchorMin{0.5f, 0.5f};
    glm::vec2 anchorMax{0.5f, 0.5f};
    glm::vec2 pivot{0.5f, 0.5f};
    glm::vec2 offset{0.0f, 0.0f};
    glm::vec2 size{4.0f, 1.0f};
    glm::vec4 color{0.16f, 0.18f, 0.22f, 0.92f};
    glm::vec4 fill{0.35f, 0.75f, 0.40f, 1.0f};
    // When alpha == 0, interactive widgets lighten `color` for that state.
    glm::vec4 hoverColor{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 focusedColor{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 pressedColor{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 disabledColor{0.0f, 0.0f, 0.0f, 0.0f};
    bool disabled = false;
    // Explicit focus neighbors. kNullEntity falls back to spatial navigation.
    EntityId navUp = kNullEntity;
    EntityId navDown = kNullEntity;
    EntityId navLeft = kNullEntity;
    EntityId navRight = kNullEntity;
    float borderWidth = 0.0f;
    glm::vec4 borderColor{1.0f, 1.0f, 1.0f, 0.35f};
    std::string text;
    // When non-empty, display Localization::Get(locId, text) at render time.
    std::string locId;
    std::string placeholderLocId;
    float textSize = 0.45f;
    glm::vec4 textColor{1.0f, 1.0f, 1.0f, 1.0f};
    TextAlign textAlign = TextAlign::Center;
    // Empty uses the project default font.
    std::string fontPath;
    FontHandle font;
    float outline = 0.0f;
    glm::vec4 outlineColor{0.0f, 0.0f, 0.0f, 1.0f};
    glm::vec2 shadowOffset{0.0f, 0.0f};
    glm::vec4 shadowColor{0.0f, 0.0f, 0.0f, 0.0f};
    // Bar fill, clamped to 0..1 when drawn. Slider value lies between minValue and maxValue.
    float value = 1.0f;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    bool checked = false;
    std::string placeholder;
    int maxChars = 128;
    // Scroll view. A zero axis of contentSize matches the view on that axis.
    glm::vec2 contentSize{0.0f, 0.0f};
    glm::vec2 scroll{0.0f, 0.0f};
    // Layout containers. Direct children use `size` and ignore anchors.
    float spacing = 0.0f;
    glm::vec2 padding{0.0f, 0.0f};
    int columns = 3;
    // 9-slice borders in source pixels: left, right, bottom, top.
    bool nineSlice = false;
    glm::vec4 slice{0.0f, 0.0f, 0.0f, 0.0f};
    // Optional sprite for Image widgets or textured Panel/Button backgrounds.
    std::string spritePath;
    SpriteHandle asset;
    int frame = 0;
    BlendMode blend = BlendMode::Alpha;
    // Empty paths use the built-in sprite shader. Text stays on that default shader.
    ShaderBinding shader;
    bool hovered = false;
    bool focused = false;
    bool pressed = false;
    bool clicked = false;

    bool operator==(const UiComponent& other) const {
        return kind == other.kind && visible == other.visible && zOrder == other.zOrder &&
            anchorMin == other.anchorMin && anchorMax == other.anchorMax && pivot == other.pivot &&
            offset == other.offset && size == other.size && color == other.color && fill == other.fill &&
            hoverColor == other.hoverColor && focusedColor == other.focusedColor &&
            pressedColor == other.pressedColor && disabledColor == other.disabledColor &&
            disabled == other.disabled && navUp == other.navUp && navDown == other.navDown &&
            navLeft == other.navLeft && navRight == other.navRight && borderWidth == other.borderWidth &&
            borderColor == other.borderColor && text == other.text && locId == other.locId &&
            textSize == other.textSize && textColor == other.textColor && textAlign == other.textAlign &&
            fontPath == other.fontPath && font == other.font && outline == other.outline &&
            outlineColor == other.outlineColor && shadowOffset == other.shadowOffset &&
            shadowColor == other.shadowColor && value == other.value && minValue == other.minValue &&
            maxValue == other.maxValue && checked == other.checked && placeholder == other.placeholder &&
            placeholderLocId == other.placeholderLocId && maxChars == other.maxChars &&
            contentSize == other.contentSize && scroll == other.scroll && spacing == other.spacing &&
            padding == other.padding && columns == other.columns && nineSlice == other.nineSlice &&
            slice == other.slice && spritePath == other.spritePath && asset == other.asset &&
            frame == other.frame && blend == other.blend && shader == other.shader;
    }
};

// World-space text. `billboard` faces the camera. Otherwise the glyphs lie on the entity XY plane
// and sort with sprites. An empty `fontPath` uses the font passed into Scene::Render.
struct TextComponent {
    std::string text;
    // When non-empty, display Localization::Get(locId, text) at render time.
    std::string locId;
    std::string fontPath;
    FontHandle font;
    float size = 0.5f;
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    TextAlign align = TextAlign::Center;
    std::string sortingLayer = "Default";
    int orderInLayer = 0;
    bool billboard = false;
    float outline = 0.0f;
    glm::vec4 outlineColor{0.0f, 0.0f, 0.0f, 1.0f};
    glm::vec2 shadowOffset{0.0f, 0.0f};
    glm::vec4 shadowColor{0.0f, 0.0f, 0.0f, 0.0f};
    BlendMode blend = BlendMode::Alpha;

    friend bool operator==(const TextComponent&, const TextComponent&) = default;
};

enum class ProjectionMode {
    Orthographic,
    Perspective,
};

// Pixel rectangle inside a framebuffer. Origin is the bottom-left, matching OpenGL.
struct ViewportPixels {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

enum class MeshPrimitive {
    Cube,
    Sphere,
    Plane,
    Capsule,
    Cylinder,
    Torus,
};

// `mesh` is the loaded file when `meshPath` resolved. An empty path draws `primitive`.
struct MeshComponent {
    MeshPrimitive primitive = MeshPrimitive::Cube;
    std::string meshPath;
    MeshHandle mesh;

    friend bool operator==(const MeshComponent&, const MeshComponent&) = default;
};

struct BoxCollider3DComponent {
    glm::vec3 offset{0.0f};
    glm::vec3 halfExtents{0.5f, 0.5f, 0.5f};
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint32_t categoryBits = PhysicsLayer3D::Default;
    std::uint32_t maskBits = PhysicsLayer3D::All;

    friend bool operator==(const BoxCollider3DComponent&, const BoxCollider3DComponent&) = default;
};

struct SphereCollider3DComponent {
    glm::vec3 offset{0.0f};
    float radius = 0.5f;
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint32_t categoryBits = PhysicsLayer3D::Default;
    std::uint32_t maskBits = PhysicsLayer3D::All;

    friend bool operator==(const SphereCollider3DComponent&, const SphereCollider3DComponent&) = default;
};

struct CapsuleCollider3DComponent {
    glm::vec3 offset{0.0f};
    float radius = 0.25f;
    // Total capsule height along local Y, including both hemispherical end caps.
    float height = 1.0f;
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint32_t categoryBits = PhysicsLayer3D::Default;
    std::uint32_t maskBits = PhysicsLayer3D::All;

    friend bool operator==(const CapsuleCollider3DComponent&, const CapsuleCollider3DComponent&) = default;
};

struct ConvexHullCollider3DComponent {
    glm::vec3 offset{0.0f};
    // Convex hull vertices in local space. Ignored when `fromMesh` is set.
    std::vector<glm::vec3> points{
        {-0.5f, -0.5f, -0.5f},
        {0.5f, -0.5f, -0.5f},
        {0.5f, 0.5f, -0.5f},
        {-0.5f, 0.5f, -0.5f},
        {-0.5f, -0.5f, 0.5f},
        {0.5f, -0.5f, 0.5f},
        {0.5f, 0.5f, 0.5f},
        {-0.5f, 0.5f, 0.5f},
    };
    // Builds the hull from the entity mesh (or mesh collider) instead of `points`.
    bool fromMesh = false;
    float friction = 0.3f;
    float restitution = 0.0f;
    float density = 1.0f;
    bool sensor = false;
    std::uint32_t categoryBits = PhysicsLayer3D::Default;
    std::uint32_t maskBits = PhysicsLayer3D::All;

    friend bool operator==(const ConvexHullCollider3DComponent&, const ConvexHullCollider3DComponent&) = default;
};

// Static triangle mesh. A dynamic or kinematic rigid body on the same entity is simulated as static.
struct MeshCollider3DComponent {
    glm::vec3 offset{0.0f};
    MeshPrimitive primitive = MeshPrimitive::Cube;
    std::string meshPath;
    float friction = 0.3f;
    float restitution = 0.0f;
    bool sensor = false;
    std::uint32_t categoryBits = PhysicsLayer3D::World;
    std::uint32_t maskBits = PhysicsLayer3D::All;

    friend bool operator==(const MeshCollider3DComponent&, const MeshCollider3DComponent&) = default;
};

enum class Joint3DType {
    Hinge,
    Fixed,
    Point,
    Slider,
};

struct Joint3DComponent {
    Joint3DType type = Joint3DType::Fixed;
    EntityId connectedEntity = kNullEntity;
    glm::vec3 localAnchorA{0.0f};
    glm::vec3 localAnchorB{0.0f};
    // Hinge axis and slider direction, in the owner's local space.
    glm::vec3 localAxis{0.0f, 1.0f, 0.0f};
    bool collideConnected = false;
    bool enableLimit = false;
    // Radians for a hinge, meters for a slider.
    float lowerLimit = -0.5f;
    float upperLimit = 0.5f;
    bool enableMotor = false;
    float motorSpeed = 0.0f;
    float maxMotorTorque = 10.0f;

    friend bool operator==(const Joint3DComponent&, const Joint3DComponent&) = default;
};

// A 3D collider with no rigidbody is a static body.
struct Rigidbody3DComponent {
    BodyType type = BodyType::Dynamic;
    float gravityScale = 1.0f;
    float linearDamping = 0.0f;
    float angularDamping = 0.0f;
    bool lockTranslationX = false;
    bool lockTranslationY = false;
    bool lockTranslationZ = false;
    bool lockRotationX = false;
    bool lockRotationY = false;
    bool lockRotationZ = false;

    friend bool operator==(const Rigidbody3DComponent&, const Rigidbody3DComponent&) = default;
};

// Kinematic capsule moved by Jolt's virtual character. Slopes, stairs, and ground state are simulated.
struct CharacterController3DComponent {
    float radius = 0.3f;
    float height = 1.8f;
    float maxSlopeDegrees = 45.0f;
    float stepHeight = 0.3f;
    float mass = 70.0f;
    std::uint32_t categoryBits = PhysicsLayer3D::Player;
    std::uint32_t maskBits = PhysicsLayer3D::All;

    friend bool operator==(const CharacterController3DComponent&, const CharacterController3DComponent&) = default;
};

// Empty shader paths use the built-in lit shader.
// Scalar factors multiply the matching textures. Metallic-roughness maps use the
// glTF layout: G is roughness, B is metallic. Occlusion is read from the red channel.
// An albedo alpha below 1, or a blend mode other than Alpha, draws in the transparent pass.
struct MaterialComponent {
    glm::vec4 albedo{1.0f, 1.0f, 1.0f, 1.0f};
    std::string albedoPath;
    TextureHandle albedoTexture;
    std::string normalPath;
    TextureHandle normalTexture;
    float metallic = 0.0f;
    float roughness = 0.5f;
    std::string metallicRoughnessPath;
    TextureHandle metallicRoughnessTexture;
    std::string aoPath;
    TextureHandle aoTexture;
    glm::vec3 emissive{0.0f};
    std::string emissivePath;
    TextureHandle emissiveTexture;
    std::string shaderVertex;
    std::string shaderFragment;
    ShaderHandle shader;
    BlendMode blend = BlendMode::Alpha;
    std::vector<ShaderUniform> uniforms;

    friend bool operator==(const MaterialComponent&, const MaterialComponent&) = default;
};

enum class Light3DType {
    Directional,
    Point,
    Spot,
};

// Direction is the entity's local down axis, so an unrotated light points down.
struct Light3DComponent {
    Light3DType type = Light3DType::Directional;
    glm::vec3 color{1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float innerAngleDegrees = 20.0f;
    float outerAngleDegrees = 35.0f;
    bool castShadows = true;

    friend bool operator==(const Light3DComponent&, const Light3DComponent&) = default;
};

enum class SkyboxMode {
    Procedural,
    Hdri,
};

// One active skybox fills the background and, when `ibl` is set, reflections.
// `resolvedHdri` is the file behind `hdriPath` and is not saved.
struct SkyboxComponent {
    SkyboxMode mode = SkyboxMode::Procedural;
    glm::vec3 zenith{0.32f, 0.55f, 0.92f};
    glm::vec3 horizon{0.75f, 0.78f, 0.82f};
    glm::vec3 ground{0.22f, 0.20f, 0.18f};
    float sunSize = 0.04f;
    std::string hdriPath;
    std::filesystem::path resolvedHdri;
    float exposure = 1.0f;
    bool ibl = true;

    bool operator==(const SkyboxComponent& other) const {
        return mode == other.mode && zenith == other.zenith && horizon == other.horizon &&
            ground == other.ground && sunSize == other.sunSize && hdriPath == other.hdriPath &&
            exposure == other.exposure && ibl == other.ibl;
    }
};

// Positional or non-positional audio source attached to an entity.
// `voice` and `started` are runtime state and are not saved.
struct AudioSourceComponent {
    std::string soundPath;
    SoundHandle sound;
    AudioBus bus = AudioBus::Sfx;
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool playOnStart = true;
    bool spatial = true;
    AudioRolloff rolloffModel = AudioRolloff::Inverse;
    float minDistance = 1.0f;
    float maxDistance = 50.0f;
    float rolloff = 1.0f;

    VoiceHandle voice;
    bool started = false;

    bool operator==(const AudioSourceComponent& other) const {
        return soundPath == other.soundPath && sound == other.sound && bus == other.bus &&
            volume == other.volume && pitch == other.pitch && loop == other.loop &&
            playOnStart == other.playOnStart && spatial == other.spatial &&
            rolloffModel == other.rolloffModel && minDistance == other.minDistance &&
            maxDistance == other.maxDistance && rolloff == other.rolloff;
    }
};

struct CameraComponent {
    // Half the vertical orthographic view. 10 shows 20 world units from top to bottom.
    static constexpr float kDefaultOrthographicSize = 10.0f;
    static constexpr float kDefaultFovYDegrees = 60.0f;
    static constexpr float kOrthoNear = -1000.0f;
    static constexpr float kOrthoFar = 1000.0f;
    static constexpr float kPerspectiveNear = 0.1f;
    static constexpr float kPerspectiveFar = 1000.0f;

    ProjectionMode projection = ProjectionMode::Orthographic;
    float orthographicSize = kDefaultOrthographicSize;
    float fovYDegrees = kDefaultFovYDegrees;
    float nearClip = kOrthoNear;
    float farClip = kOrthoFar;
    // Normalized viewport rect. (0, 0) is the bottom-left of the framebuffer.
    glm::vec2 rectMin{0.0f, 0.0f};
    glm::vec2 rectMax{1.0f, 1.0f};
    bool primary = false;
    // Screen mode lays UI out in reference pixels on this camera's viewport.
    // World mode keeps anchors in world units on the camera's XY view.
    UiScaleMode uiScale = UiScaleMode::World;
    glm::ivec2 uiReference{1920, 1080};
    // 0 matches the reference height, 1 matches the width.
    float uiMatch = 0.5f;

    void ClampViewportRect() {
        rectMin.x = std::clamp(rectMin.x, 0.0f, 1.0f);
        rectMin.y = std::clamp(rectMin.y, 0.0f, 1.0f);
        rectMax.x = std::clamp(rectMax.x, 0.0f, 1.0f);
        rectMax.y = std::clamp(rectMax.y, 0.0f, 1.0f);
        if (rectMax.x < rectMin.x) {
            std::swap(rectMax.x, rectMin.x);
        }
        if (rectMax.y < rectMin.y) {
            std::swap(rectMax.y, rectMin.y);
        }
    }

    // Empty when the rect covers less than one pixel.
    ViewportPixels PixelRect(int framebufferWidth, int framebufferHeight) const;
};

// Built-in 2D camera controller helpers: smooth target follow with deadzone,
// world-bounds clamping, trauma-based screen shake, and pixel-perfect snapping.
// Runtime shake fields are excluded from equality and serialization.
struct Camera2DControllerComponent {
    EntityId followTarget = kNullEntity;
    glm::vec2 followOffset{0.0f, 0.0f};
    // Exponential damping time constant in seconds. 0 snaps immediately.
    float smoothTime = 0.15f;
    // Half-extents around the camera center where the target can move freely.
    glm::vec2 deadzone{0.0f, 0.0f};

    bool clampToBounds = false;
    glm::vec2 boundsMin{-100.0f, -100.0f};
    glm::vec2 boundsMax{100.0f, 100.0f};

    float traumaDecay = 1.5f;
    float maxShakeOffset = 0.5f;
    float maxShakeAngleDegrees = 3.0f;
    float shakeFrequency = 25.0f;

    bool pixelPerfect = false;
    float pixelsPerUnit = 16.0f;

    // Runtime-only shake state.
    float trauma = 0.0f;
    float shakeTime = 0.0f;
    glm::vec2 shakeOffset{0.0f, 0.0f};
    float shakeAngleRadians = 0.0f;

    bool operator==(const Camera2DControllerComponent& other) const {
        return followTarget == other.followTarget && followOffset == other.followOffset &&
            smoothTime == other.smoothTime && deadzone == other.deadzone &&
            clampToBounds == other.clampToBounds && boundsMin == other.boundsMin &&
            boundsMax == other.boundsMax && traumaDecay == other.traumaDecay &&
            maxShakeOffset == other.maxShakeOffset && maxShakeAngleDegrees == other.maxShakeAngleDegrees &&
            shakeFrequency == other.shakeFrequency && pixelPerfect == other.pixelPerfect &&
            pixelsPerUnit == other.pixelsPerUnit;
    }
};

enum class Camera3DMode {
    ThirdPerson,
    FirstPerson,
};

// Orbit boom or first-person look. Runtime shake and smoothing are not saved.
struct Camera3DControllerComponent {
    Camera3DMode mode = Camera3DMode::ThirdPerson;
    EntityId target = kNullEntity;
    // Added in the target's local space. Third person orbits this point.
    glm::vec3 pivotOffset{0.0f, 1.6f, 0.0f};
    // First person sits here, in the target's local space.
    glm::vec3 eyeOffset{0.0f, 1.6f, 0.0f};

    // Yaw 0 looks down -Z. Positive pitch raises the camera and looks down.
    float yawDegrees = 0.0f;
    float pitchDegrees = 15.0f;
    float minPitchDegrees = -80.0f;
    float maxPitchDegrees = 80.0f;
    float distance = 4.0f;
    float minDistance = 0.5f;
    float maxDistance = 20.0f;
    // World units of boom change per wheel notch. Positive scroll moves closer.
    float zoomStep = 0.5f;

    bool mouseLook = true;
    // Degrees per framebuffer pixel.
    float mouseSensitivity = 0.15f;
    // Third person looks while the right button is held. First person looks whenever the pointer is over the view.
    bool requireRightMouse = true;

    bool collisionPullback = true;
    float collisionRadius = 0.2f;
    std::uint32_t collisionMask = PhysicsLayer3D::World;

    // Exponential damping. 0 snaps.
    float positionSmoothTime = 0.08f;
    float rotationSmoothTime = 0.05f;

    float traumaDecay = 1.5f;
    float maxShakeOffset = 0.25f;
    float maxShakeAngleDegrees = 2.0f;
    float shakeFrequency = 25.0f;

    float trauma = 0.0f;
    float shakeTime = 0.0f;
    glm::vec3 shakeOffset{0.0f};
    glm::vec3 shakeEuler{0.0f};
    float currentDistance = 4.0f;
    bool hasPose = false;
    glm::vec3 smoothedPivot{0.0f};
    float smoothedYaw = 0.0f;
    float smoothedPitch = 0.0f;

    bool operator==(const Camera3DControllerComponent& other) const {
        return mode == other.mode && target == other.target && pivotOffset == other.pivotOffset &&
            eyeOffset == other.eyeOffset && yawDegrees == other.yawDegrees && pitchDegrees == other.pitchDegrees &&
            minPitchDegrees == other.minPitchDegrees && maxPitchDegrees == other.maxPitchDegrees &&
            distance == other.distance && minDistance == other.minDistance && maxDistance == other.maxDistance &&
            zoomStep == other.zoomStep && mouseLook == other.mouseLook && mouseSensitivity == other.mouseSensitivity &&
            requireRightMouse == other.requireRightMouse && collisionPullback == other.collisionPullback &&
            collisionRadius == other.collisionRadius && collisionMask == other.collisionMask &&
            positionSmoothTime == other.positionSmoothTime && rotationSmoothTime == other.rotationSmoothTime &&
            traumaDecay == other.traumaDecay && maxShakeOffset == other.maxShakeOffset &&
            maxShakeAngleDegrees == other.maxShakeAngleDegrees && shakeFrequency == other.shakeFrequency;
    }
};

struct Lighting2DSettings {
    bool enabled = false;
    glm::vec3 ambientColor{0.15f, 0.15f, 0.2f};
    float ambientIntensity = 1.0f;
    bool enableShadows = true;

    friend bool operator==(const Lighting2DSettings&, const Lighting2DSettings&) = default;
};

// Authored look of the post-processing stack. Playback of a fade or wipe is separate
// and is not saved with the scene.
struct PostProcessSettings {
    bool bloom = false;
    float bloomThreshold = 1.0f;
    float bloomKnee = 0.5f;
    float bloomIntensity = 0.5f;
    float bloomRadius = 1.0f;

    bool aces = false;
    float exposure = 1.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;

    std::string lutPath;
    TextureHandle lut;

    float vignetteIntensity = 0.0f;
    float vignetteSmoothness = 0.4f;

    bool fxaa = false;
    // 1 draws at the viewport resolution. 2+ renders lower and nearest-upscales.
    int pixelScale = 1;

    glm::vec3 transitionColor{0.0f, 0.0f, 0.0f};
    // Screen-space wipe. (1, 0) covers from the left. (0, 1) covers from the bottom.
    glm::vec2 wipeDirection{1.0f, 0.0f};
    float wipeSoftness = 0.05f;

    friend bool operator==(const PostProcessSettings&, const PostProcessSettings&) = default;
};

enum class ScreenTransitionKind {
    None,
    Fade,
    Wipe,
};

// Runtime cover animation. `progress` is 0 when the scene is clear and 1 when it is covered.
// Equality of a scene ignores this so a running fade does not dirty the document.
struct ScreenTransitionPlayback {
    ScreenTransitionKind kind = ScreenTransitionKind::None;
    float progress = 0.0f;
    float duration = 0.0f;
    float elapsed = 0.0f;
    bool playing = false;
    // True moves progress from 0 to 1. False moves it from 1 to 0.
    bool covering = true;
    glm::vec3 color{0.0f, 0.0f, 0.0f};
    glm::vec2 direction{1.0f, 0.0f};
    float softness = 0.05f;
};

enum class Light2DType {
    Point,
    Spot,
};

struct Light2DComponent {
    Light2DType type = Light2DType::Point;
    glm::vec3 color{1.0f, 0.95f, 0.85f};
    float intensity = 1.0f;
    float radius = 5.0f;
    float falloff = 1.0f;
    float innerAngleDegrees = 25.0f;
    float outerAngleDegrees = 45.0f;
    bool castShadows = false;
    // Virtual Z height above the 2D plane for normal-mapped sprites.
    float zHeight = 1.0f;

    friend bool operator==(const Light2DComponent&, const Light2DComponent&) = default;
};

struct ShadowCaster2DComponent {
    glm::vec2 offset{0.0f, 0.0f};
    glm::vec2 halfExtents{0.5f, 0.5f};
    // Optional custom closed polygon in local space. When empty, uses the box from offset/halfExtents.
    std::vector<glm::vec2> points;

    friend bool operator==(const ShadowCaster2DComponent&, const ShadowCaster2DComponent&) = default;
};

enum class ParticleShape {
    Point,
    Circle,
    Box,
    Cone,
    Sphere,
    Hemisphere,
};

enum class ParticleRenderMode {
    Billboard,
    Mesh,
};

inline const char* ParticleShapeName(ParticleShape shape) {
    switch (shape) {
    case ParticleShape::Circle:
        return "circle";
    case ParticleShape::Box:
        return "box";
    case ParticleShape::Cone:
        return "cone";
    case ParticleShape::Sphere:
        return "sphere";
    case ParticleShape::Hemisphere:
        return "hemisphere";
    case ParticleShape::Point:
        return "point";
    }
    return "point";
}

inline ParticleShape ParticleShapeFromName(std::string_view name) {
    if (name == "circle") {
        return ParticleShape::Circle;
    }
    if (name == "box") {
        return ParticleShape::Box;
    }
    if (name == "cone") {
        return ParticleShape::Cone;
    }
    if (name == "sphere") {
        return ParticleShape::Sphere;
    }
    if (name == "hemisphere") {
        return ParticleShape::Hemisphere;
    }
    return ParticleShape::Point;
}

inline const char* ParticleRenderModeName(ParticleRenderMode mode) {
    return mode == ParticleRenderMode::Mesh ? "mesh" : "billboard";
}

inline ParticleRenderMode ParticleRenderModeFromName(std::string_view name) {
    return name == "mesh" ? ParticleRenderMode::Mesh : ParticleRenderMode::Billboard;
}

struct ParticleEmitterComponent {
    // Spawn position comes from `shape`. World space bakes the emitter pose in at
    // birth. Local space keeps particles on the emitter. Velocity is in that same space.
    float spawnRate = 10.0f;
    float lifetime = 1.0f;
    glm::vec3 velocity{0.0f, 1.0f, 0.0f};
    // Per-axis variance added to `velocity` at spawn.
    glm::vec3 velocityVariance{0.0f};
    // World-space downward acceleration along -Y, applied after spawn. Default 0.
    float gravityScale = 0.0f;

    glm::vec4 colorStart{1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 colorEnd{1.0f, 1.0f, 1.0f, 0.0f};
    float sizeStart = 1.0f;
    float sizeEnd = 1.0f;

    int maxParticles = 128;

    // `looping` ignores `duration` and keeps emitting. Otherwise rate emission
    // runs for `duration` seconds after Play. Zero duration emits nothing until Burst.
    bool looping = true;
    float duration = 1.0f;
    bool playOnStart = true;

    ParticleShape shape = ParticleShape::Point;
    float shapeRadius = 0.5f;
    // Circle rim, or sphere/hemisphere surface. Volume and filled disc when false.
    bool shapeEdge = false;
    // Cone half-angle around the velocity axis, in degrees.
    float shapeAngleDegrees = 25.0f;
    glm::vec3 shapeSize{0.5f, 0.5f, 0.5f};

    float rotationDegrees = 0.0f;
    float rotationVarianceDegrees = 0.0f;
    float angularVelocityDegrees = 0.0f;
    float angularVelocityVarianceDegrees = 0.0f;
    // Exponential damping, per second. Zero leaves velocity unchanged.
    float drag = 0.0f;
    bool localSpace = false;
    // Zero holds `frame`. Above zero, the sprite sheet advances from `frame` and wraps.
    float sheetFps = 0.0f;

    ParticleRenderMode renderMode = ParticleRenderMode::Billboard;
    MeshPrimitive meshPrimitive = MeshPrimitive::Cube;
    std::string meshPath;
    MeshHandle mesh;

    // Optional sprite to use for billboard quads.
    std::string spritePath;
    SpriteHandle asset;
    int frame = 0;

    std::string sortingLayer = "Default";
    int orderInLayer = 0;
    BlendMode blend = BlendMode::Alpha;

    friend bool operator==(const ParticleEmitterComponent&, const ParticleEmitterComponent&) = default;
};

// One 4-neighbor autotile. `frames[mask]` is the visual frame for that neighborhood.
// Bits: North = 1, East = 2, South = 4, West = 8. Mask 0 is isolated, 15 is the center.
struct AutoTileRule {
    std::array<int, 16> frames{};

    friend bool operator==(const AutoTileRule&, const AutoTileRule&) = default;
};

struct TilemapComponent {
    int columns = 16;
    int rows = 16;
    float tileSize = 1.0f;
    // Frame index per cell, row-major, y up. -1 is empty.
    // Cell (0, 0) sits at the entity origin and extends by tileSize.
    std::vector<int> cells;
    // Parallel to `cells` when autotile is in use. -1 is empty or hand-painted.
    // A non-negative value is an index into `rules`. Empty means every cell is -1.
    std::vector<int> terrain;
    std::vector<AutoTileRule> rules;
    bool autoTile = false;
    // Empty path draws nothing. `asset` is the loaded sprite file, when it resolved.
    std::string spritePath;
    SpriteHandle asset;
    std::string sortingLayer = "Default";
    int orderInLayer = 0;
    BlendMode blend = BlendMode::Alpha;
    // Auto-generate static merged-box 2D colliders from non-empty cells.
    bool generateColliders = false;
    float colliderFriction = 0.3f;
    float colliderRestitution = 0.0f;
    std::uint64_t categoryBits = PhysicsLayer2D::World;
    std::uint64_t maskBits = PhysicsLayer2D::All;

    void Resize(int newColumns, int newRows);
    int Get(int x, int y) const;
    // Writes the visual frame and marks the cell hand-painted when terrain is stored.
    void Set(int x, int y, int frame);
    int TerrainAt(int x, int y) const;
    void SetTerrainAt(int x, int y, int terrainId);
};

// 2D tilemap path follower. Destination and path are runtime state (not saved).
struct NavAgent2DComponent {
    float speed = 4.0f;
    float stoppingDistance = 0.1f;
    bool allowDiagonal = true;
    bool autoRepath = true;
    // Null uses the first active tilemap in the scene.
    EntityId tilemapEntity = kNullEntity;

    // Runtime.
    glm::vec2 destination{0.0f};
    bool hasDestination = false;
    bool pathDirty = false;
    int waypointIndex = 0;
    std::vector<glm::vec2> path;

    bool operator==(const NavAgent2DComponent& other) const {
        return speed == other.speed && stoppingDistance == other.stoppingDistance &&
            allowDiagonal == other.allowDiagonal && autoRepath == other.autoRepath &&
            tilemapEntity == other.tilemapEntity;
    }
};

struct NavMeshBakeSettings {
    float agentRadius = 0.3f;
    float agentHeight = 1.8f;
    float maxSlopeDegrees = 45.0f;
    float stepHeight = 0.3f;
    float cellSize = 0.3f;
    float cellHeight = 0.2f;
    // Relative path to the baked `.navmesh` sidecar (empty until baked).
    std::string assetPath;

    friend bool operator==(const NavMeshBakeSettings&, const NavMeshBakeSettings&) = default;
};

struct NavAgent3DComponent {
    float speed = 3.5f;
    float acceleration = 8.0f;
    float radius = 0.3f;
    float height = 1.8f;
    float stoppingDistance = 0.15f;
    bool crowdAvoidance = true;

    // Runtime.
    glm::vec3 destination{0.0f};
    bool hasDestination = false;
    int crowdIndex = -1;

    bool operator==(const NavAgent3DComponent& other) const {
        return speed == other.speed && acceleration == other.acceleration && radius == other.radius &&
            height == other.height && stoppingDistance == other.stoppingDistance &&
            crowdAvoidance == other.crowdAvoidance;
    }
};

// Baked into the NavMesh as a Detour off-mesh connection.
struct OffMeshLink3DComponent {
    glm::vec3 startOffset{0.0f};
    glm::vec3 endOffset{0.0f, 0.0f, 2.0f};
    // When set, end is the world position of this entity (endOffset ignored as absolute).
    EntityId endEntity = kNullEntity;
    float radius = 0.3f;
    bool bidirectional = true;

    friend bool operator==(const OffMeshLink3DComponent&, const OffMeshLink3DComponent&) = default;
};

// Values a behavior exposes to the inspector. Only the active type is used.
enum class ScriptFieldType {
    Bool,
    Int,
    Float,
    Vec2,
    String,
    Entity,
    Vec3,
    Color,
    Asset,
    Enum,
    Vector,
};

struct ScriptField {
    std::string name;
    ScriptFieldType type = ScriptFieldType::Float;
    bool boolean = false;
    int integer = 0;
    float number = 0.0f;
    glm::vec2 vec{0.0f, 0.0f};
    glm::vec3 vec3{0.0f};
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    std::string text;
    EntityId entity = kNullEntity;
    int assetKind = 0;
    std::vector<std::string> enumNames;
    int elementType = 0;
    std::vector<ScriptField> elements;

    bool operator==(const ScriptField& other) const {
        if (name != other.name || type != other.type) {
            return false;
        }
        switch (type) {
        case ScriptFieldType::Bool:
            return boolean == other.boolean;
        case ScriptFieldType::Int:
            return integer == other.integer;
        case ScriptFieldType::Float:
            return number == other.number;
        case ScriptFieldType::Vec2:
            return vec.x == other.vec.x && vec.y == other.vec.y;
        case ScriptFieldType::String:
            return text == other.text;
        case ScriptFieldType::Entity:
            return entity == other.entity;
        case ScriptFieldType::Vec3:
            return vec3 == other.vec3;
        case ScriptFieldType::Color:
            return color == other.color;
        case ScriptFieldType::Asset:
            return assetKind == other.assetKind && text == other.text;
        case ScriptFieldType::Enum:
            return integer == other.integer && enumNames == other.enumNames;
        case ScriptFieldType::Vector:
            return elementType == other.elementType && enumNames == other.enumNames && elements == other.elements;
        }
        return false;
    }
};

// One behavior on an entity. Several can sit on the same entity, each name once.
struct ScriptComponent {
    std::string behavior;
    std::vector<ScriptField> fields;

    bool operator==(const ScriptComponent& other) const { return behavior == other.behavior && fields == other.fields; }
};

}  // namespace hyko

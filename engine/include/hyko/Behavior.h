#pragma once

#include "hyko/Audio.h"
#include "hyko/Display.h"
#include "hyko/EntityId.h"

// Game code includes this header and nothing else from the engine. The game
// shared library does not link hyko. Calls go through HykoHost function
// pointers, and the host only ever sees POD values and those pointers.
// Structs cross the boundary by pointer. Floats, ints, and raw pointers are
// passed by value.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define HYKO_SCRIPT_EXPORT __declspec(dllexport)
#else
#define HYKO_SCRIPT_EXPORT __attribute__((visibility("default")))
#endif

namespace hyko {

enum HykoLogLevel {
    HykoLogTrace = 0,
    HykoLogInfo = 1,
    HykoLogWarn = 2,
    HykoLogError = 3,
};

enum HykoFieldType {
    HykoFieldBool = 0,
    HykoFieldInt = 1,
    HykoFieldFloat = 2,
    HykoFieldVec2 = 3,
    HykoFieldString = 4,
    HykoFieldEntity = 5,
    HykoFieldVec3 = 6,
    HykoFieldColor = 7,
    HykoFieldAsset = 8,
    HykoFieldEnum = 9,
    HykoFieldVector = 10,
};

enum HykoComponentType {
    HykoComponentTransform = 0,
    HykoComponentSprite = 1,
    HykoComponentTilemap = 2,
    HykoComponentBoxCollider = 3,
    HykoComponentRigidbody = 4,
    HykoComponentAnimator = 5,
    HykoComponentUi = 6,
    HykoComponentCamera = 7,
    HykoComponentParticleEmitter = 8,
    HykoComponentShape = 9,
};

enum class ComponentKind : int {
    Transform = HykoComponentTransform,
    Sprite = HykoComponentSprite,
    Tilemap = HykoComponentTilemap,
    BoxCollider = HykoComponentBoxCollider,
    Rigidbody = HykoComponentRigidbody,
    Animator = HykoComponentAnimator,
    Ui = HykoComponentUi,
    Camera = HykoComponentCamera,
    ParticleEmitter = HykoComponentParticleEmitter,
    Shape = HykoComponentShape,
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2 operator+() const { return *this; }
    constexpr Vec2 operator-() const { return Vec2{-x, -y}; }
    constexpr Vec2 operator+(Vec2 rhs) const { return Vec2{x + rhs.x, y + rhs.y}; }
    constexpr Vec2 operator-(Vec2 rhs) const { return Vec2{x - rhs.x, y - rhs.y}; }
    constexpr Vec2 operator*(float scalar) const { return Vec2{x * scalar, y * scalar}; }
    constexpr Vec2 operator/(float scalar) const { return Vec2{x / scalar, y / scalar}; }
    constexpr Vec2& operator+=(Vec2 rhs) {
        x += rhs.x;
        y += rhs.y;
        return *this;
    }
    constexpr Vec2& operator-=(Vec2 rhs) {
        x -= rhs.x;
        y -= rhs.y;
        return *this;
    }
    constexpr Vec2& operator*=(float scalar) {
        x *= scalar;
        y *= scalar;
        return *this;
    }
    constexpr Vec2& operator/=(float scalar) {
        x /= scalar;
        y /= scalar;
        return *this;
    }
    constexpr bool operator==(const Vec2&) const = default;

    constexpr float LengthSq() const { return x * x + y * y; }
    float Length() const { return std::sqrt(LengthSq()); }
    Vec2 Normalized() const {
        const float len = Length();
        return len > 1e-6f ? Vec2{x / len, y / len} : Vec2{0.0f, 0.0f};
    }

    static constexpr float Dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
    static float Distance(Vec2 a, Vec2 b) { return (a - b).Length(); }
    static constexpr Vec2 Lerp(Vec2 a, Vec2 b, float t) {
        return Vec2{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
    }
};

constexpr Vec2 operator*(float scalar, Vec2 value) {
    return Vec2{value.x * scalar, value.y * scalar};
}

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3 operator+() const { return *this; }
    constexpr Vec3 operator-() const { return Vec3{-x, -y, -z}; }
    constexpr Vec3 operator+(Vec3 rhs) const { return Vec3{x + rhs.x, y + rhs.y, z + rhs.z}; }
    constexpr Vec3 operator-(Vec3 rhs) const { return Vec3{x - rhs.x, y - rhs.y, z - rhs.z}; }
    constexpr Vec3 operator*(float scalar) const { return Vec3{x * scalar, y * scalar, z * scalar}; }
    constexpr Vec3 operator/(float scalar) const { return Vec3{x / scalar, y / scalar, z / scalar}; }
    constexpr Vec3& operator+=(Vec3 rhs) {
        x += rhs.x;
        y += rhs.y;
        z += rhs.z;
        return *this;
    }
    constexpr Vec3& operator-=(Vec3 rhs) {
        x -= rhs.x;
        y -= rhs.y;
        z -= rhs.z;
        return *this;
    }
    constexpr Vec3& operator*=(float scalar) {
        x *= scalar;
        y *= scalar;
        z *= scalar;
        return *this;
    }
    constexpr Vec3& operator/=(float scalar) {
        x /= scalar;
        y /= scalar;
        z /= scalar;
        return *this;
    }
    constexpr bool operator==(const Vec3&) const = default;

    constexpr Vec2 XY() const { return Vec2{x, y}; }
    constexpr float LengthSq() const { return x * x + y * y + z * z; }
    float Length() const { return std::sqrt(LengthSq()); }
    Vec3 Normalized() const {
        const float len = Length();
        return len > 1e-6f ? Vec3{x / len, y / len, z / len} : Vec3{0.0f, 0.0f, 0.0f};
    }

    static constexpr float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    static constexpr Vec3 Cross(Vec3 a, Vec3 b) {
        return Vec3{
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x,
        };
    }
    static float Distance(Vec3 a, Vec3 b) { return (a - b).Length(); }
    static constexpr Vec3 Lerp(Vec3 a, Vec3 b, float t) {
        return Vec3{
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t,
        };
    }
};

constexpr Vec3 operator*(float scalar, Vec3 value) {
    return Vec3{value.x * scalar, value.y * scalar, value.z * scalar};
}

struct Quat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr bool operator==(const Quat&) const = default;

    static constexpr Quat Identity() { return Quat{1.0f, 0.0f, 0.0f, 0.0f}; }

    static Quat FromAxisAngle(Vec3 axis, float radians) {
        const Vec3 unit = axis.Normalized();
        if (unit.LengthSq() <= 1e-12f) {
            return Identity();
        }
        const float half = radians * 0.5f;
        const float s = std::sin(half);
        const float c = std::cos(half);
        return Quat{c, unit.x * s, unit.y * s, unit.z * s};
    }

    // Pitch (X), yaw (Y), roll (Z) in radians, matching glm::quat(glm::vec3(x, y, z)).
    static Quat FromEuler(Vec3 radiansXYZ) {
        const float cx = std::cos(radiansXYZ.x * 0.5f);
        const float sx = std::sin(radiansXYZ.x * 0.5f);
        const float cy = std::cos(radiansXYZ.y * 0.5f);
        const float sy = std::sin(radiansXYZ.y * 0.5f);
        const float cz = std::cos(radiansXYZ.z * 0.5f);
        const float sz = std::sin(radiansXYZ.z * 0.5f);
        return Quat{
            cx * cy * cz + sx * sy * sz,
            sx * cy * cz - cx * sy * sz,
            cx * sy * cz + sx * cy * sz,
            cx * cy * sz - sx * sy * cz,
        };
    }

    Vec3 ToEuler() const {
        const Quat q = Normalized();
        const float sinrCosp = 2.0f * (q.w * q.x + q.y * q.z);
        const float cosrCosp = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);
        const float pitch = std::atan2(sinrCosp, cosrCosp);

        const float sinp = 2.0f * (q.w * q.y - q.z * q.x);
        float yaw = 0.0f;
        if (sinp >= 1.0f) {
            yaw = 1.5707963267948966f;
        } else if (sinp <= -1.0f) {
            yaw = -1.5707963267948966f;
        } else {
            yaw = std::asin(sinp);
        }

        const float sinyCosp = 2.0f * (q.w * q.z + q.x * q.y);
        const float cosyCosp = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
        const float roll = std::atan2(sinyCosp, cosyCosp);
        return Vec3{pitch, yaw, roll};
    }

    constexpr Quat Conjugate() const { return Quat{w, -x, -y, -z}; }

    Quat Normalized() const {
        const float lenSq = w * w + x * x + y * y + z * z;
        if (lenSq <= 1e-12f) {
            return Identity();
        }
        const float inv = 1.0f / std::sqrt(lenSq);
        return Quat{w * inv, x * inv, y * inv, z * inv};
    }

    constexpr Quat operator*(Quat rhs) const {
        return Quat{
            w * rhs.w - x * rhs.x - y * rhs.y - z * rhs.z,
            w * rhs.x + x * rhs.w + y * rhs.z - z * rhs.y,
            w * rhs.y - x * rhs.z + y * rhs.w + z * rhs.x,
            w * rhs.z + x * rhs.y - y * rhs.x + z * rhs.w,
        };
    }

    constexpr Vec3 operator*(Vec3 v) const {
        const Vec3 u{x, y, z};
        const Vec3 t = 2.0f * Vec3::Cross(u, v);
        return v + t * w + Vec3::Cross(u, t);
    }

    static constexpr float Dot(Quat a, Quat b) { return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z; }

    static Quat Slerp(Quat a, Quat b, float t) {
        Quat qa = a.Normalized();
        Quat qb = b.Normalized();
        float dot = Dot(qa, qb);
        if (dot < 0.0f) {
            dot = -dot;
            qb = Quat{-qb.w, -qb.x, -qb.y, -qb.z};
        }
        if (dot > 0.9995f) {
            return Quat{
                qa.w + (qb.w - qa.w) * t,
                qa.x + (qb.x - qa.x) * t,
                qa.y + (qb.y - qa.y) * t,
                qa.z + (qb.z - qa.z) * t,
            }
                .Normalized();
        }
        const float theta0 = std::acos(dot);
        const float theta = theta0 * t;
        const float sinTheta = std::sin(theta);
        const float sinTheta0 = std::sin(theta0);
        const float s0 = std::cos(theta) - dot * sinTheta / sinTheta0;
        const float s1 = sinTheta / sinTheta0;
        return Quat{
            qa.w * s0 + qb.w * s1,
            qa.x * s0 + qb.x * s1,
            qa.y * s0 + qb.y * s1,
            qa.z * s0 + qb.z * s1,
        };
    }
};

struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    constexpr bool operator==(const Color&) const = default;
};

// Default tint for play-mode debug shapes.
inline constexpr Color kDebugColor{0.15f, 1.0f, 0.45f, 1.0f};

// Which content-browser drop a reflected asset field accepts.
enum class AssetKind : int {
    Sprite = 0,
    Mesh = 1,
    Material = 2,
    Prefab = 3,
    Sound = 4,
    Scene = 5,
    DataAsset = 6,
};

struct AssetRef {
    AssetKind kind = AssetKind::Sprite;
    std::string path;

    bool operator==(const AssetRef&) const = default;
};

template <typename T>
struct DataAssetRef {
    using asset_type = T;
    std::string path;

    bool Empty() const { return path.empty(); }
    bool operator==(const DataAssetRef&) const = default;
};

namespace detail {
template <typename T>
struct IsDataAssetRef : std::false_type {};

template <typename T>
struct IsDataAssetRef<DataAssetRef<T>> : std::true_type {};
}  // namespace detail

enum class Ease : int {
    Linear = 0,
    InQuad,
    OutQuad,
    InOutQuad,
    InCubic,
    OutCubic,
    InOutCubic,
    InSine,
    OutSine,
    InOutSine,
    OutBack,
};

inline float ApplyEase(Ease ease, float t) {
    if (t < 0.0f) {
        t = 0.0f;
    } else if (t > 1.0f) {
        t = 1.0f;
    }
    switch (ease) {
    case Ease::Linear:
        return t;
    case Ease::InQuad:
        return t * t;
    case Ease::OutQuad:
        return t * (2.0f - t);
    case Ease::InOutQuad:
        return t < 0.5f ? 2.0f * t * t : -1.0f + (4.0f - 2.0f * t) * t;
    case Ease::InCubic:
        return t * t * t;
    case Ease::OutCubic: {
        const float u = t - 1.0f;
        return u * u * u + 1.0f;
    }
    case Ease::InOutCubic:
        return t < 0.5f ? 4.0f * t * t * t : (t - 1.0f) * (2.0f * t - 2.0f) * (2.0f * t - 2.0f) + 1.0f;
    case Ease::InSine:
        return 1.0f - std::cos(t * 1.5707963267948966f);
    case Ease::OutSine:
        return std::sin(t * 1.5707963267948966f);
    case Ease::InOutSine:
        return 0.5f * (1.0f - std::cos(t * 3.14159265358979323846f));
    case Ease::OutBack: {
        const float c1 = 1.70158f;
        const float c3 = c1 + 1.0f;
        const float u = t - 1.0f;
        return 1.0f + c3 * u * u * u + c1 * u * u;
    }
    }
    return t;
}

using TimerId = std::uint64_t;

struct HykoVec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct HykoVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct HykoQuat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct HykoColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

// Buttons are 1 when down. Valid only for the call that filled it.
struct HykoPointer {
    int over = 0;
    float worldX = 0.0f;
    float worldY = 0.0f;
    int left = 0;
    int right = 0;
    int middle = 0;
    float scrollY = 0.0f;
};

struct HykoRayHit {
    int hit = 0;
    EntityId entity = kNullEntity;
    float x = 0.0f;
    float y = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
    float fraction = 1.0f;
};

struct HykoRayHit3D {
    int hit = 0;
    EntityId entity = kNullEntity;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    float fraction = 1.0f;
};

// `string` and `list` are valid only until the next host call. The caller copies them first.
// `z`/`w` carry Vec3 and Color. `extra` is an asset kind, an enum count, or a vector element type.
// `list` is enum names (newline separated) or a vector payload of `listLength` bytes.
struct HykoValue {
    int type = HykoFieldFloat;
    int boolean = 0;
    int integer = 0;
    float number = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
    EntityId entity = kNullEntity;
    const char* string = nullptr;
    float z = 0.0f;
    float w = 0.0f;
    int extra = 0;
    const char* list = nullptr;
    int listLength = 0;
};

struct HykoHost {
    void* user = nullptr;
    void (*log)(void* user, int level, const char* message) = nullptr;
    EntityId (*createEntity)(void* user, const char* name, EntityId parent) = nullptr;
    void (*destroyEntity)(void* user, EntityId id) = nullptr;
    EntityId (*findEntity)(void* user, const char* name) = nullptr;
    const char* (*entityName)(void* user, EntityId id) = nullptr;
    void (*setEntityName)(void* user, EntityId id, const char* name) = nullptr;
    int (*getPosition)(void* user, EntityId id, HykoVec2* out) = nullptr;
    void (*setPosition)(void* user, EntityId id, const HykoVec2* value) = nullptr;
    int (*getRotation)(void* user, EntityId id, float* out) = nullptr;
    void (*setRotation)(void* user, EntityId id, float radians) = nullptr;
    int (*getScale)(void* user, EntityId id, HykoVec2* out) = nullptr;
    void (*setScale)(void* user, EntityId id, const HykoVec2* value) = nullptr;
    int (*getWorldPosition)(void* user, EntityId id, HykoVec2* out) = nullptr;
    const char* (*spritePath)(void* user, EntityId id) = nullptr;
    void (*setSpritePath)(void* user, EntityId id, const char* path) = nullptr;
    int (*isActionHeld)(void* user, const char* name) = nullptr;
    int (*isActionPressed)(void* user, const char* name) = nullptr;
    int (*isActionReleased)(void* user, const char* name) = nullptr;
    float (*actionValue)(void* user, const char* name) = nullptr;
    void (*pointer)(void* user, HykoPointer* out) = nullptr;
    EntityId (*instantiate)(void* user, const char* path, const HykoVec2* position) = nullptr;
    // Schedules a runtime scene switch while playing.
    int (*loadScene)(void* user, const char* id) = nullptr;
    // Marks an entity as persistent across runtime scene switches.
    void (*dontDestroy)(void* user, EntityId id) = nullptr;
    // Progress (player saves).
    void (*setProgressBool)(void* user, const char* key, int value) = nullptr;
    void (*setProgressInt)(void* user, const char* key, int value) = nullptr;
    void (*setProgressFloat)(void* user, const char* key, float value) = nullptr;
    void (*setProgressVec2)(void* user, const char* key, const HykoVec2* value) = nullptr;
    void (*setProgressString)(void* user, const char* key, const char* value) = nullptr;
    int (*getProgressBool)(void* user, const char* key, int fallback) = nullptr;
    int (*getProgressInt)(void* user, const char* key, int fallback) = nullptr;
    float (*getProgressFloat)(void* user, const char* key, float fallback) = nullptr;
    void (*getProgressVec2)(void* user, const char* key, HykoVec2* out, const HykoVec2* fallback) = nullptr;
    const char* (*getProgressString)(void* user, const char* key, const char* fallback) = nullptr;
    int (*saveGame)(void* user, const char* slot) = nullptr;
    int (*loadGame)(void* user, const char* slot) = nullptr;
    void (*playSound)(void* user, const char* path, float volume) = nullptr;
    void (*setBool)(void* user, EntityId id, const char* name, int value) = nullptr;
    void (*setFloat)(void* user, EntityId id, const char* name, float value) = nullptr;
    void (*setTrigger)(void* user, EntityId id, const char* name) = nullptr;
    int (*getBool)(void* user, EntityId id, const char* name) = nullptr;
    float (*getFloat)(void* user, EntityId id, const char* name) = nullptr;
    const char* (*animatorState)(void* user, EntityId id) = nullptr;
    void (*setApplyRootMotion)(void* user, EntityId id, int enabled) = nullptr;
    int (*getApplyRootMotion)(void* user, EntityId id) = nullptr;
    int (*rootMotionDelta)(void* user, EntityId id, HykoVec3* out) = nullptr;
    int (*rootMotionRotation)(void* user, EntityId id, HykoQuat* out) = nullptr;
    void (*setTwoBoneIkTarget)(
        void* user,
        EntityId id,
        EntityId targetEntity,
        const HykoVec3* targetPosition,
        float weight) = nullptr;
    void (*setLookAtIkTarget)(
        void* user,
        EntityId id,
        EntityId targetEntity,
        const HykoVec3* targetPosition,
        float weight) = nullptr;
    void (*setVelocity)(void* user, EntityId id, const HykoVec2* value) = nullptr;
    int (*getVelocity)(void* user, EntityId id, HykoVec2* out) = nullptr;
    void (*raycast)(void* user, const HykoVec2* origin, const HykoVec2* translation, HykoRayHit* out) = nullptr;
    int (*uiClicked)(void* user, EntityId id) = nullptr;
    void (*setUiText)(void* user, EntityId id, const char* text) = nullptr;
    void (*setUiValue)(void* user, EntityId id, float value) = nullptr;
    // Time.
    float (*time)(void* user) = nullptr;
    float (*deltaTime)(void* user) = nullptr;
    // Entity & Hierarchy.
    int (*entityExists)(void* user, EntityId id) = nullptr;
    EntityId (*getParent)(void* user, EntityId id) = nullptr;
    int (*setParent)(void* user, EntityId id, EntityId parent) = nullptr;
    int (*childCount)(void* user, EntityId id) = nullptr;
    EntityId (*childAt)(void* user, EntityId id, int index) = nullptr;
    int (*findEntitiesCount)(void* user, const char* name) = nullptr;
    EntityId (*findEntitiesAt)(void* user, const char* name, int index) = nullptr;
    int (*getWorldRotation)(void* user, EntityId id, float* out) = nullptr;
    int (*getWorldScale)(void* user, EntityId id, HykoVec2* out) = nullptr;
    // Components & Behaviors.
    int (*hasComponent)(void* user, EntityId id, int type) = nullptr;
    int (*addComponent)(void* user, EntityId id, int type) = nullptr;
    int (*removeComponent)(void* user, EntityId id, int type) = nullptr;
    int (*hasBehavior)(void* user, EntityId id, const char* name) = nullptr;
    int (*addBehavior)(void* user, EntityId id, const char* name) = nullptr;
    int (*removeBehavior)(void* user, EntityId id, const char* name) = nullptr;
    // Sprite & Sorting.
    int (*getSpriteTint)(void* user, EntityId id, HykoColor* out) = nullptr;
    void (*setSpriteTint)(void* user, EntityId id, const HykoColor* color) = nullptr;
    int (*getSpriteFrame)(void* user, EntityId id) = nullptr;
    void (*setSpriteFrame)(void* user, EntityId id, int frame) = nullptr;
    const char* (*getSpriteAnimation)(void* user, EntityId id) = nullptr;
    void (*setSpriteAnimation)(void* user, EntityId id, const char* clip) = nullptr;
    int (*getSpriteFlipX)(void* user, EntityId id) = nullptr;
    void (*setSpriteFlipX)(void* user, EntityId id, int flip) = nullptr;
    int (*getSpriteFlipY)(void* user, EntityId id) = nullptr;
    void (*setSpriteFlipY)(void* user, EntityId id, int flip) = nullptr;
    const char* (*getSortingLayer)(void* user, EntityId id) = nullptr;
    void (*setSortingLayer)(void* user, EntityId id, const char* layer) = nullptr;
    int (*getOrderInLayer)(void* user, EntityId id) = nullptr;
    void (*setOrderInLayer)(void* user, EntityId id, int order) = nullptr;
    // Physics.
    void (*applyForce)(void* user, EntityId id, const HykoVec2* force) = nullptr;
    void (*applyImpulse)(void* user, EntityId id, const HykoVec2* impulse) = nullptr;
    float (*getGravityScale)(void* user, EntityId id) = nullptr;
    void (*setGravityScale)(void* user, EntityId id, float scale) = nullptr;
    float (*getAngularVelocity)(void* user, EntityId id) = nullptr;
    void (*setAngularVelocity)(void* user, EntityId id, float omega) = nullptr;
    // Camera.
    EntityId (*primaryCamera)(void* user) = nullptr;
    void (*setPrimaryCamera)(void* user, EntityId id) = nullptr;
    float (*getCameraSize)(void* user, EntityId id) = nullptr;
    void (*setCameraSize)(void* user, EntityId id, float size) = nullptr;
    // Tilemap.
    int (*tileAt)(void* user, EntityId id, int x, int y) = nullptr;
    void (*setTile)(void* user, EntityId id, int x, int y, int frame) = nullptr;
    // Particles.
    float (*getParticleRate)(void* user, EntityId id) = nullptr;
    void (*setParticleRate)(void* user, EntityId id, float rate) = nullptr;
    int (*particleCount)(void* user, EntityId id) = nullptr;
    void (*setParticleColors)(void* user, EntityId id, const HykoColor* start, const HykoColor* end) = nullptr;
    // UI.
    const char* (*getUiText)(void* user, EntityId id) = nullptr;
    float (*getUiValue)(void* user, EntityId id) = nullptr;
    int (*uiHovered)(void* user, EntityId id) = nullptr;
    int (*uiFocused)(void* user, EntityId id) = nullptr;
    void (*setUiColor)(void* user, EntityId id, const HykoColor* color) = nullptr;
    void (*setUiFill)(void* user, EntityId id, const HykoColor* color) = nullptr;
    // Custom script events.
    void (*emitEvent)(void* user, const char* name, const char* payload) = nullptr;
    // Extended UI.
    void (*setUiVisible)(void* user, EntityId id, int visible) = nullptr;
    int (*uiVisible)(void* user, EntityId id) = nullptr;
    void (*setUiTextColor)(void* user, EntityId id, const HykoColor* color) = nullptr;
    // Entity active state & tags.
    void (*setActive)(void* user, EntityId id, int active) = nullptr;
    int (*isActiveSelf)(void* user, EntityId id) = nullptr;
    int (*isActive)(void* user, EntityId id) = nullptr;
    const char* (*entityTag)(void* user, EntityId id) = nullptr;
    void (*setEntityTag)(void* user, EntityId id, const char* tag) = nullptr;
    int (*hasTag)(void* user, EntityId id, const char* tag) = nullptr;
    int (*findByTagCount)(void* user, const char* tag) = nullptr;
    EntityId (*findByTagAt)(void* user, const char* tag, int index) = nullptr;
    // Simulation clock. `deltaTime` / `time` are scaled. `unscaledDeltaTime` is the wall-clock frame.
    float (*timeScale)(void* user) = nullptr;
    void (*setTimeScale)(void* user, float scale) = nullptr;
    float (*unscaledDeltaTime)(void* user) = nullptr;
    // Audio. Voice ids are VoiceHandle::Pack(); 0 is null. Bus values match AudioBus.
    std::uint64_t (*playMusic)(void* user, const char* path, float volume, int loop) = nullptr;
    std::uint64_t (*crossfadeMusic)(void* user, const char* path, float seconds, float volume) = nullptr;
    void (*fadeOutVoice)(void* user, std::uint64_t voice, float seconds) = nullptr;
    void (*stopVoice)(void* user, std::uint64_t voice) = nullptr;
    void (*pauseVoice)(void* user, std::uint64_t voice) = nullptr;
    void (*resumeVoice)(void* user, std::uint64_t voice) = nullptr;
    void (*setVoiceVolume)(void* user, std::uint64_t voice, float volume) = nullptr;
    void (*setVoicePitch)(void* user, std::uint64_t voice, float pitch) = nullptr;
    void (*setVoicePan)(void* user, std::uint64_t voice, float pan) = nullptr;
    void (*setVoiceLooping)(void* user, std::uint64_t voice, int loop) = nullptr;
    void (*setAudioBusVolume)(void* user, int bus, float volume) = nullptr;
    float (*audioBusVolume)(void* user, int bus) = nullptr;
    void (*setAudioBusMuted)(void* user, int bus, int muted) = nullptr;
    int (*audioBusMuted)(void* user, int bus) = nullptr;
    int (*saveAudioSettings)(void* user) = nullptr;
    int (*loadAudioSettings)(void* user) = nullptr;
    // 3D transforms. Appended to keep ABI compatibility with older scripts.
    int (*getPosition3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    void (*setPosition3D)(void* user, EntityId id, const HykoVec3* value) = nullptr;
    int (*getRotation3D)(void* user, EntityId id, HykoQuat* out) = nullptr;
    void (*setRotation3D)(void* user, EntityId id, const HykoQuat* value) = nullptr;
    int (*getScale3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    void (*setScale3D)(void* user, EntityId id, const HykoVec3* value) = nullptr;
    int (*getWorldPosition3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    int (*getWorldRotation3D)(void* user, EntityId id, HykoQuat* out) = nullptr;
    int (*getWorldScale3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    // 3D physics slots (null until PhysicsWorld3D is bound).
    void (*setVelocity3D)(void* user, EntityId id, const HykoVec3* value) = nullptr;
    int (*getVelocity3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    void (*applyForce3D)(void* user, EntityId id, const HykoVec3* force) = nullptr;
    void (*applyImpulse3D)(void* user, EntityId id, const HykoVec3* impulse) = nullptr;
    float (*getGravityScale3D)(void* user, EntityId id) = nullptr;
    void (*setGravityScale3D)(void* user, EntityId id, float scale) = nullptr;
    int (*getAngularVelocity3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    void (*setAngularVelocity3D)(void* user, EntityId id, const HykoVec3* omega) = nullptr;
    void (*raycast3D)(void* user, const HykoVec3* origin, const HykoVec3* translation, HykoRayHit3D* out) = nullptr;
    // Extended 2D physics slots.
    void (*setGravity2D)(void* user, const HykoVec2* gravity) = nullptr;
    void (*addCameraShake)(void* user, EntityId camera, float trauma) = nullptr;
    void (*setCameraFollowTarget)(void* user, EntityId camera, EntityId target) = nullptr;
    void (*setCameraBounds)(void* user, EntityId camera, const HykoVec2* min, const HykoVec2* max, int enabled) = nullptr;
    void (*setCameraPixelPerfect)(void* user, EntityId camera, int enabled, float pixelsPerUnit) = nullptr;
    void (*setLight2DColor)(void* user, EntityId id, const HykoVec3* color) = nullptr;
    void (*setLight2DIntensity)(void* user, EntityId id, float intensity) = nullptr;
    void (*setLight2DRadius)(void* user, EntityId id, float radius) = nullptr;
    void (*setAmbientLight2D)(void* user, const HykoVec3* color, float intensity, int enabled) = nullptr;
    int (*getGravity2D)(void* user, HykoVec2* out) = nullptr;
    void (*raycastMasked2D)(
        void* user,
        const HykoVec2* origin,
        const HykoVec2* translation,
        std::uint64_t maskBits,
        HykoRayHit* out) = nullptr;
    int (*raycastAll2D)(
        void* user,
        const HykoVec2* origin,
        const HykoVec2* translation,
        std::uint64_t maskBits,
        HykoRayHit* out,
        int capacity) = nullptr;
    int (*overlapCircle2D)(
        void* user,
        const HykoVec2* center,
        float radius,
        std::uint64_t maskBits,
        EntityId* out,
        int capacity) = nullptr;
    int (*overlapBox2D)(
        void* user,
        const HykoVec2* center,
        const HykoVec2* halfExtents,
        float angleRadians,
        std::uint64_t maskBits,
        EntityId* out,
        int capacity) = nullptr;
    // Extended 3D physics. Appended so older hosts leave these null.
    void (*setGravity3D)(void* user, const HykoVec3* gravity) = nullptr;
    int (*getGravity3D)(void* user, HykoVec3* out) = nullptr;
    void (*raycastMasked3D)(
        void* user,
        const HykoVec3* origin,
        const HykoVec3* translation,
        std::uint32_t maskBits,
        HykoRayHit3D* out) = nullptr;
    int (*raycastAll3D)(
        void* user,
        const HykoVec3* origin,
        const HykoVec3* translation,
        std::uint32_t maskBits,
        HykoRayHit3D* out,
        int capacity) = nullptr;
    void (*sphereCast3D)(
        void* user,
        const HykoVec3* origin,
        float radius,
        const HykoVec3* translation,
        std::uint32_t maskBits,
        HykoRayHit3D* out) = nullptr;
    int (*overlapSphere3D)(
        void* user,
        const HykoVec3* center,
        float radius,
        std::uint32_t maskBits,
        EntityId* out,
        int capacity) = nullptr;
    int (*overlapBox3D)(
        void* user,
        const HykoVec3* center,
        const HykoVec3* halfExtents,
        const HykoQuat* rotation,
        std::uint32_t maskBits,
        EntityId* out,
        int capacity) = nullptr;
    void (*setCharacterVelocity3D)(void* user, EntityId id, const HykoVec3* velocity) = nullptr;
    int (*characterGrounded3D)(void* user, EntityId id) = nullptr;
    int (*characterGroundNormal3D)(void* user, EntityId id, HykoVec3* out) = nullptr;
    // Screen fades. Appended so older hosts leave these null.
    void (*fadeOut)(void* user, float seconds, const HykoVec3* color) = nullptr;
    void (*fadeIn)(void* user, float seconds, const HykoVec3* color) = nullptr;
    void (*wipeOut)(void* user, float seconds, const HykoVec2* direction, const HykoVec3* color) = nullptr;
    void (*wipeIn)(void* user, float seconds, const HykoVec2* direction, const HykoVec3* color) = nullptr;
    // Particle playback. Appended so older hosts leave these null.
    void (*playParticles)(void* user, EntityId id) = nullptr;
    void (*stopParticles)(void* user, EntityId id) = nullptr;
    void (*burstParticles)(void* user, EntityId id, int count) = nullptr;
    // World-space text. Appended so older hosts leave these null.
    void (*setText)(void* user, EntityId id, const char* text) = nullptr;
    const char* (*getText)(void* user, EntityId id) = nullptr;
    // Play-mode debug overlay. Appended so older hosts leave these null.
    // `duration` <= 0 keeps the shape until the next play tick. A null color uses the host default.
    void (*debugLine)(void* user, const HykoVec3* start, const HykoVec3* end, const HykoColor* color, float duration) = nullptr;
    void (*debugRect)(
        void* user,
        const HykoVec2* center,
        const HykoVec2* halfExtents,
        float rotationRadians,
        const HykoColor* color,
        float duration) = nullptr;
    void (*debugCircle)(void* user, const HykoVec3* center, float radius, const HykoColor* color, float duration) = nullptr;
    void (*debugBox)(
        void* user,
        const HykoVec3* center,
        const HykoVec3* halfExtents,
        const HykoQuat* rotation,
        const HykoColor* color,
        float duration) = nullptr;
    void (*debugSphere)(void* user, const HykoVec3* center, float radius, const HykoColor* color, float duration) = nullptr;
    // Reflected fields on another behavior. Appended so older hosts leave these null.
    int (*getScriptField)(void* user, EntityId id, const char* behavior, const char* field, HykoValue* out) = nullptr;
    int (*setScriptField)(void* user, EntityId id, const char* behavior, const char* field, const HykoValue* value) = nullptr;
    // Toggle and scroll view. Appended so older hosts leave these null.
    int (*uiChecked)(void* user, EntityId id) = nullptr;
    void (*setUiChecked)(void* user, EntityId id, int checked) = nullptr;
    void (*getUiScroll)(void* user, EntityId id, HykoVec2* out) = nullptr;
    void (*setUiScroll)(void* user, EntityId id, const HykoVec2* value) = nullptr;
    // Background scene load. Appended so older hosts leave these null.
    int (*loadSceneAsync)(void* user, const char* id) = nullptr;
    float (*sceneLoadProgress)(void* user) = nullptr;
    const char* (*sceneLoadStatus)(void* user) = nullptr;
    // Window and cursor. Appended so older hosts leave these null.
    // Display mode values match DisplayMode. Icon path is an asset id; empty clears it.
    void (*setDisplayMode)(void* user, int mode) = nullptr;
    int (*displayMode)(void* user) = nullptr;
    void (*setResolution)(void* user, int width, int height) = nullptr;
    int (*windowWidth)(void* user) = nullptr;
    int (*windowHeight)(void* user) = nullptr;
    int (*setWindowIcon)(void* user, const char* path) = nullptr;
    void (*setCursorVisible)(void* user, int visible) = nullptr;
    int (*cursorVisible)(void* user) = nullptr;
    void (*setCursorLocked)(void* user, int locked) = nullptr;
    int (*cursorLocked)(void* user) = nullptr;
    // Additive scene loading, persistence queries, and data assets. Appended so older hosts leave these null.
    int (*loadSceneAdditive)(void* user, const char* id) = nullptr;
    int (*unloadScene)(void* user, const char* id) = nullptr;
    int (*loadedSceneCount)(void* user) = nullptr;
    const char* (*loadedSceneAt)(void* user, int index) = nullptr;
    int (*isSceneLoaded)(void* user, const char* id) = nullptr;
    int (*isPersistent)(void* user, EntityId id) = nullptr;
    int (*loadDataAsset)(
        void* user,
        const char* id,
        const char* expectedType,
        void* object,
        const struct HykoFieldDesc* fields,
        int fieldCount) = nullptr;
    // Input rebinding, rumble, and localization. Appended so older hosts leave these null.
    int (*clearActionBindings)(void* user, const char* name) = nullptr;
    int (*bindActionKey)(void* user, const char* name, int key, float scale) = nullptr;
    int (*bindActionPadButton)(void* user, const char* name, int button, int padSlot, float scale) = nullptr;
    int (*bindActionPadAxis)(
        void* user,
        const char* name,
        int axis,
        int padSlot,
        float scale,
        float deadzone) = nullptr;
    int (*saveInputOverrides)(void* user) = nullptr;
    int (*loadInputOverrides)(void* user) = nullptr;
    void (*beginRebind)(void* user, const char* name) = nullptr;
    int (*pollRebind)(void* user) = nullptr;
    void (*cancelRebind)(void* user) = nullptr;
    void (*setGamepadRumble)(void* user, int slot, float lowFreq, float highFreq, float durationSec) = nullptr;
    int (*setLanguage)(void* user, const char* language) = nullptr;
    const char* (*language)(void* user) = nullptr;
    const char* (*localize)(void* user, const char* id, const char* fallback) = nullptr;
    void (*setUiDisabled)(void* user, EntityId id, int disabled) = nullptr;
    int (*uiDisabled)(void* user, EntityId id) = nullptr;
    int (*saveGameBinary)(void* user, const char* slot) = nullptr;
    int (*loadGameBinary)(void* user, const char* slot) = nullptr;
    // Navigation. Appended so older hosts leave these null.
    int (*findPath2D)(
        void* user,
        const HykoVec2* start,
        const HykoVec2* goal,
        int allowDiagonal,
        HykoVec2* out,
        int capacity) = nullptr;
    int (*setNavDestination2D)(void* user, EntityId id, const HykoVec2* goal) = nullptr;
    void (*clearNavDestination2D)(void* user, EntityId id) = nullptr;
    int (*navAgentHasPath2D)(void* user, EntityId id) = nullptr;
    int (*findPath3D)(
        void* user,
        const HykoVec3* start,
        const HykoVec3* goal,
        HykoVec3* out,
        int capacity) = nullptr;
    int (*setNavDestination3D)(void* user, EntityId id, const HykoVec3* goal) = nullptr;
    void (*clearNavDestination3D)(void* user, EntityId id) = nullptr;
    int (*navAgentHasPath3D)(void* user, EntityId id) = nullptr;
    int (*bakeNavMesh3D)(void* user) = nullptr;
};

struct HykoContact2D {
    EntityId other = kNullEntity;
    float nx = 0.0f;
    float ny = 0.0f;
    float px = 0.0f;
    float py = 0.0f;
    int isSensor = 0;
};

struct HykoContact3D {
    EntityId other = kNullEntity;
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    float px = 0.0f;
    float py = 0.0f;
    float pz = 0.0f;
    int isSensor = 0;
};

struct HykoFieldDesc {
    const char* name = nullptr;
    int type = HykoFieldFloat;
    void (*get)(const void* instance, HykoValue* out) = nullptr;
    void (*set)(void* instance, const HykoValue* in) = nullptr;
};

struct HykoBehaviorDesc {
    const char* name = nullptr;
    void* (*create)() = nullptr;
    void (*destroy)(void* instance) = nullptr;
    void (*onStart)(void* instance, HykoHost* host, EntityId entity) = nullptr;
    void (*onUpdate)(void* instance, HykoHost* host, EntityId entity, float dt) = nullptr;
    void (*onDestroy)(void* instance, HykoHost* host, EntityId entity) = nullptr;
    void (*onCollisionEnter)(void* instance, HykoHost* host, EntityId entity, EntityId other) = nullptr;
    void (*onCollisionExit)(void* instance, HykoHost* host, EntityId entity, EntityId other) = nullptr;
    const HykoFieldDesc* fields = nullptr;
    int fieldCount = 0;
    void (*onEvent)(void* instance, HykoHost* host, EntityId entity, const char* name, const char* payload) = nullptr;
    // Appended so older libraries that do not pass a sized registration keep a null callback.
    void (*onFixedUpdate)(void* instance, HykoHost* host, EntityId entity, float fixedDt) = nullptr;
    void (*onCollisionEnter2D)(void* instance, HykoHost* host, EntityId entity, const HykoContact2D* contact) = nullptr;
    void (*onCollisionExit2D)(void* instance, HykoHost* host, EntityId entity, const HykoContact2D* contact) = nullptr;
    void (*onTriggerEnter2D)(void* instance, HykoHost* host, EntityId entity, EntityId other) = nullptr;
    void (*onTriggerExit2D)(void* instance, HykoHost* host, EntityId entity, EntityId other) = nullptr;
    void (*onCollisionEnter3D)(void* instance, HykoHost* host, EntityId entity, const HykoContact3D* contact) = nullptr;
    void (*onCollisionExit3D)(void* instance, HykoHost* host, EntityId entity, const HykoContact3D* contact) = nullptr;
    void (*onTriggerEnter3D)(void* instance, HykoHost* host, EntityId entity, EntityId other) = nullptr;
    void (*onTriggerExit3D)(void* instance, HykoHost* host, EntityId entity, EntityId other) = nullptr;
    // Appended so older libraries that do not pass a sized registration keep a null callback.
    void (*onAnimationEvent)(void* instance, HykoHost* host, EntityId entity, const char* name) = nullptr;
    // Appended so older libraries that do not pass a sized registration keep a null callback.
    void (*onSceneLoadProgress)(void* instance, HykoHost* host, EntityId entity, float progress, const char* status) =
        nullptr;
};

struct HykoDataAssetDesc {
    const char* name = nullptr;
    void* (*create)() = nullptr;
    void (*destroy)(void*) = nullptr;
    const HykoFieldDesc* fields = nullptr;
    int fieldCount = 0;
};

struct HykoRegisterApi {
    void* user = nullptr;
    void (*add)(void* user, const HykoBehaviorDesc* desc) = nullptr;
    // When set, exporters pass `sizeof(HykoBehaviorDesc)` and the host copies only those bytes.
    // Libraries built before a callback existed then leave the new function pointer null.
    void (*addSized)(void* user, const HykoBehaviorDesc* desc, int bytes) = nullptr;
    void (*addDataAsset)(void* user, const HykoDataAssetDesc* desc) = nullptr;
};

struct PointerState {
    bool over = false;
    Vec2 world{};
    bool left = false;
    bool right = false;
    bool middle = false;
    float scrollY = 0.0f;
};

struct RayHit {
    bool hit = false;
    EntityId entity = kNullEntity;
    Vec2 point{};
    Vec2 normal{};
    float fraction = 1.0f;
};

using RayHit2D = RayHit;

struct RayHit3D {
    bool hit = false;
    EntityId entity = kNullEntity;
    Vec3 point{};
    Vec3 normal{};
    float fraction = 1.0f;
};

struct ContactInfo2D {
    EntityId other = kNullEntity;
    Vec2 normal{};
    Vec2 point{};
    bool isSensor = false;
};

struct ContactInfo3D {
    EntityId other = kNullEntity;
    Vec3 normal{};
    Vec3 point{};
    bool isSensor = false;
};

class Physics2DContext {
public:
    explicit Physics2DContext(HykoHost* host)
        : m_Host(host) {}

    void SetGravity(Vec2 gravity) const;
    Vec2 Gravity() const;
    void SetVelocity(EntityId id, Vec2 velocity) const;
    Vec2 Velocity(EntityId id) const;
    void ApplyForce(EntityId id, Vec2 force) const;
    void ApplyImpulse(EntityId id, Vec2 impulse) const;
    float GravityScale(EntityId id) const;
    void SetGravityScale(EntityId id, float scale) const;
    float AngularVelocity(EntityId id) const;
    void SetAngularVelocity(EntityId id, float radiansPerSecond) const;
    // `translation` is the ray direction multiplied by its length.
    RayHit2D Raycast(Vec2 origin, Vec2 translation, std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    std::vector<RayHit2D> RaycastAll(Vec2 origin, Vec2 translation, std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    std::vector<EntityId> OverlapCircle(Vec2 center, float radius, std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    std::vector<EntityId> OverlapBox(
        Vec2 center,
        Vec2 halfExtents,
        float angleRadians = 0.0f,
        std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;

private:
    HykoHost* m_Host = nullptr;
};

class Physics3DContext {
public:
    explicit Physics3DContext(HykoHost* host)
        : m_Host(host) {}

    void SetVelocity(EntityId id, Vec3 velocity) const;
    Vec3 Velocity(EntityId id) const;
    void ApplyForce(EntityId id, Vec3 force) const;
    void ApplyImpulse(EntityId id, Vec3 impulse) const;
    float GravityScale(EntityId id) const;
    void SetGravityScale(EntityId id, float scale) const;
    Vec3 AngularVelocity(EntityId id) const;
    void SetAngularVelocity(EntityId id, Vec3 radiansPerSecond) const;
    void SetGravity(Vec3 gravity) const;
    Vec3 Gravity() const;
    // `translation` is the ray direction multiplied by its length.
    RayHit3D Raycast(Vec3 origin, Vec3 translation, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    std::vector<RayHit3D> RaycastAll(Vec3 origin, Vec3 translation, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    RayHit3D SphereCast(Vec3 origin, float radius, Vec3 translation, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    std::vector<EntityId> OverlapSphere(Vec3 center, float radius, std::uint32_t maskBits = 0xFFFFFFFFu) const;
    std::vector<EntityId> OverlapBox(
        Vec3 center,
        Vec3 halfExtents,
        Quat rotation = Quat::Identity(),
        std::uint32_t maskBits = 0xFFFFFFFFu) const;
    // Desired walk velocity. A non-zero Y replaces vertical speed for one step. Gravity is applied by the world.
    void SetCharacterVelocity(EntityId id, Vec3 velocity) const;
    bool CharacterGrounded(EntityId id) const;
    Vec3 CharacterGroundNormal(EntityId id) const;

private:
    HykoHost* m_Host = nullptr;
};

class Context {
public:
    Context(HykoHost* host, EntityId entity, void* instance = nullptr)
        : m_Host(host)
        , m_Entity(entity)
        , m_Instance(instance) {}

    EntityId Entity() const { return m_Entity; }

    template <typename... Args>
    void Trace(std::format_string<Args...> fmt, Args&&... args) const {
        Log(HykoLogTrace, std::format(fmt, std::forward<Args>(args)...));
    }
    template <typename... Args>
    void Info(std::format_string<Args...> fmt, Args&&... args) const {
        Log(HykoLogInfo, std::format(fmt, std::forward<Args>(args)...));
    }
    template <typename... Args>
    void Warn(std::format_string<Args...> fmt, Args&&... args) const {
        Log(HykoLogWarn, std::format(fmt, std::forward<Args>(args)...));
    }
    template <typename... Args>
    void Error(std::format_string<Args...> fmt, Args&&... args) const {
        Log(HykoLogError, std::format(fmt, std::forward<Args>(args)...));
    }

    EntityId Create(std::string_view name, EntityId parent = kNullEntity) const;
    void Destroy(EntityId id) const;
    EntityId Find(std::string_view name) const;
    std::string Name(EntityId id) const;
    void SetName(EntityId id, std::string_view name) const;

    Vec2 Position(EntityId id) const;
    void SetPosition(EntityId id, Vec2 value) const;
    float Rotation(EntityId id) const;
    void SetRotation(EntityId id, float radians) const;
    Vec2 Scale(EntityId id) const;
    void SetScale(EntityId id, Vec2 value) const;
    Vec2 WorldPosition(EntityId id) const;

    Vec3 Position3D(EntityId id) const;
    void SetPosition3D(EntityId id, Vec3 value) const;
    void Translate3D(EntityId id, Vec3 delta) const;
    Quat Rotation3D(EntityId id) const;
    void SetRotation3D(EntityId id, Quat value) const;
    Vec3 Scale3D(EntityId id) const;
    void SetScale3D(EntityId id, Vec3 value) const;
    Vec3 WorldPosition3D(EntityId id) const;
    Quat WorldRotation3D(EntityId id) const;
    Vec3 WorldScale3D(EntityId id) const;

    std::string Sprite(EntityId id) const;
    void SetSprite(EntityId id, std::string_view path) const;

    bool IsActionHeld(std::string_view name) const;
    bool IsActionPressed(std::string_view name) const;
    bool IsActionReleased(std::string_view name) const;
    float ActionValue(std::string_view name) const;
    PointerState Pointer() const;
    bool ClearActionBindings(std::string_view name) const;
    // `key` / `button` / `axis` match GLFW / Input enum numeric values.
    bool BindActionKey(std::string_view name, int key, float scale = 1.0f) const;
    bool BindActionPadButton(std::string_view name, int button, int padSlot = -1, float scale = 1.0f) const;
    bool BindActionPadAxis(
        std::string_view name,
        int axis,
        int padSlot = -1,
        float scale = 1.0f,
        float deadzone = 0.15f) const;
    bool SaveInputOverrides() const;
    bool LoadInputOverrides() const;
    void BeginRebind(std::string_view name) const;
    bool PollRebind() const;
    void CancelRebind() const;
    void SetGamepadRumble(int slot, float lowFreq, float highFreq, float durationSec) const;
    bool SetLanguage(std::string_view language) const;
    std::string Language() const;
    std::string Localize(std::string_view id, std::string_view fallback = {}) const;

    // `path` is a project asset id, such as "prefabs/player.prefab".
    EntityId Instantiate(std::string_view path, Vec2 position) const;
    // `id` is a project asset id for a scene, such as "scenes/town.hyko".
    // Returns false when not playing or when the id is missing.
    bool LoadScene(std::string_view id) const;
    // Queues a background load. Poll SceneLoadProgress, or use OnSceneLoadProgress.
    bool LoadSceneAsync(std::string_view id) const;
    float SceneLoadProgress() const;
    std::string SceneLoadStatus() const;
    // Marks an entity to persist across runtime scene switches.
    void DontDestroy(EntityId id) const;
    void DontDestroyOnLoad(EntityId id) const { DontDestroy(id); }
    bool IsPersistent(EntityId id) const;
    // Additive multi-scene loading and unloading.
    bool LoadSceneAdditive(std::string_view id) const;
    bool UnloadScene(std::string_view id) const;
    int LoadedSceneCount() const;
    std::string LoadedSceneAt(int index) const;
    bool IsSceneLoaded(std::string_view id) const;
    // Loads a reflected HYKO_DATA_ASSET from a `.asset` file by GUID or relative path.
    template <typename T>
    bool LoadDataAsset(std::string_view id, T& out) const;
    template <typename T>
    bool LoadDataAsset(const DataAssetRef<T>& ref, T& out) const {
        return LoadDataAsset<T>(ref.path, out);
    }
    template <typename T>
    bool LoadDataAsset(const AssetRef& ref, T& out) const {
        return LoadDataAsset<T>(ref.path, out);
    }

    void SetProgressBool(std::string_view key, bool value) const;
    void SetProgressInt(std::string_view key, int value) const;
    void SetProgressFloat(std::string_view key, float value) const;
    void SetProgressVec2(std::string_view key, Vec2 value) const;
    void SetProgressString(std::string_view key, std::string_view value) const;

    bool ProgressBool(std::string_view key, bool fallback) const;
    int ProgressInt(std::string_view key, int fallback) const;
    float ProgressFloat(std::string_view key, float fallback) const;
    Vec2 ProgressVec2(std::string_view key, Vec2 fallback) const;
    std::string ProgressString(std::string_view key, std::string_view fallback) const;

    bool SaveGame(std::string_view slot) const;
    bool LoadGame(std::string_view slot) const;
    bool SaveGameBinary(std::string_view slot) const;
    bool LoadGameBinary(std::string_view slot) const;

    // 2D tilemap pathfinding. Empty when no walkable path exists.
    std::vector<Vec2> FindPath2D(Vec2 start, Vec2 goal, bool allowDiagonal = true) const;
    // Sets a NavAgent2D destination on `id` (defaults to this entity).
    bool SetNavDestination2D(Vec2 goal, EntityId id = kNullEntity) const;
    void ClearNavDestination2D(EntityId id = kNullEntity) const;
    bool NavAgentHasPath2D(EntityId id = kNullEntity) const;

    // 3D NavMesh pathfinding. Empty when no mesh is loaded or no path exists.
    std::vector<Vec3> FindPath3D(Vec3 start, Vec3 goal) const;
    bool SetNavDestination3D(Vec3 goal, EntityId id = kNullEntity) const;
    void ClearNavDestination3D(EntityId id = kNullEntity) const;
    bool NavAgentHasPath3D(EntityId id = kNullEntity) const;
    bool BakeNavMesh3D() const;

    void PlaySound(std::string_view path, float volume = 1.0f) const;
    // Streams a music asset from disk. `path` is a project asset id such as "music/theme.ogg".
    VoiceHandle PlayMusic(std::string_view path, float volume = 1.0f, bool loop = true) const;
    // Fades out the current music and fades this stream in. A non-positive duration cuts over.
    VoiceHandle CrossfadeMusic(std::string_view path, float seconds, float volume = 1.0f) const;
    void FadeOut(VoiceHandle voice, float seconds) const;
    void StopVoice(VoiceHandle voice) const;
    void PauseVoice(VoiceHandle voice) const;
    void ResumeVoice(VoiceHandle voice) const;
    void SetVoiceVolume(VoiceHandle voice, float volume) const;
    void SetVoicePitch(VoiceHandle voice, float pitch) const;
    void SetVoicePan(VoiceHandle voice, float pan) const;
    void SetVoiceLooping(VoiceHandle voice, bool loop) const;

    // Bus volume is linear gain. Mute silences the bus without changing the stored volume.
    void SetAudioBusVolume(AudioBus bus, float volume) const;
    float AudioBusVolume(AudioBus bus) const;
    void SetAudioBusMuted(AudioBus bus, bool muted) const;
    bool AudioBusMuted(AudioBus bus) const;
    // Writes or reads the mix used by settings menus. False when no settings path is bound.
    bool SaveAudioSettings() const;
    bool LoadAudioSettings() const;

    void SetBool(EntityId id, std::string_view name, bool value) const;
    void SetFloat(EntityId id, std::string_view name, float value) const;
    void SetTrigger(EntityId id, std::string_view name) const;
    bool GetBool(EntityId id, std::string_view name) const;
    float GetFloat(EntityId id, std::string_view name) const;
    std::string AnimatorState(EntityId id) const;
    void SetApplyRootMotion(EntityId id, bool enabled) const;
    bool GetApplyRootMotion(EntityId id) const;
    Vec3 RootMotionDelta(EntityId id) const;
    Quat RootMotionRotation(EntityId id) const;
    void SetTwoBoneIkTarget(EntityId id, EntityId targetEntity, Vec3 targetPosition, float weight = 1.0f) const;
    void SetLookAtIkTarget(EntityId id, EntityId targetEntity, Vec3 targetPosition, float weight = 1.0f) const;

    // Explicit 2D and 3D physics namespaces.
    Physics2DContext Physics2D() const { return Physics2DContext(m_Host); }
    Physics3DContext Physics3D() const { return Physics3DContext(m_Host); }

    void SetGravity2D(Vec2 gravity) const { Physics2D().SetGravity(gravity); }
    void AddCameraShake(float trauma, EntityId camera = kNullEntity) const {
        if (m_Host != nullptr && m_Host->addCameraShake != nullptr) {
            m_Host->addCameraShake(m_Host->user, camera, trauma);
        }
    }
    void SetCameraFollowTarget(EntityId target, EntityId camera = kNullEntity) const {
        if (m_Host != nullptr && m_Host->setCameraFollowTarget != nullptr) {
            m_Host->setCameraFollowTarget(m_Host->user, camera, target);
        }
    }
    void SetCameraBounds(Vec2 min, Vec2 max, bool enabled = true, EntityId camera = kNullEntity) const {
        if (m_Host != nullptr && m_Host->setCameraBounds != nullptr) {
            const HykoVec2 rawMin{min.x, min.y};
            const HykoVec2 rawMax{max.x, max.y};
            m_Host->setCameraBounds(m_Host->user, camera, &rawMin, &rawMax, enabled ? 1 : 0);
        }
    }
    void SetCameraPixelPerfect(bool enabled, float pixelsPerUnit = 16.0f, EntityId camera = kNullEntity) const {
        if (m_Host != nullptr && m_Host->setCameraPixelPerfect != nullptr) {
            m_Host->setCameraPixelPerfect(m_Host->user, camera, enabled ? 1 : 0, pixelsPerUnit);
        }
    }
    void SetLight2DColor(EntityId id, Vec3 color) const {
        if (m_Host != nullptr && m_Host->setLight2DColor != nullptr) {
            const HykoVec3 raw{color.x, color.y, color.z};
            m_Host->setLight2DColor(m_Host->user, id, &raw);
        }
    }
    void SetLight2DIntensity(EntityId id, float intensity) const {
        if (m_Host != nullptr && m_Host->setLight2DIntensity != nullptr) {
            m_Host->setLight2DIntensity(m_Host->user, id, intensity);
        }
    }
    void SetLight2DRadius(EntityId id, float radius) const {
        if (m_Host != nullptr && m_Host->setLight2DRadius != nullptr) {
            m_Host->setLight2DRadius(m_Host->user, id, radius);
        }
    }
    void SetAmbientLight2D(Vec3 color, float intensity = 1.0f, bool enabled = true) const {
        if (m_Host != nullptr && m_Host->setAmbientLight2D != nullptr) {
            const HykoVec3 raw{color.x, color.y, color.z};
            m_Host->setAmbientLight2D(m_Host->user, &raw, intensity, enabled ? 1 : 0);
        }
    }
    Vec2 Gravity2D() const { return Physics2D().Gravity(); }
    void SetVelocity(EntityId id, Vec2 velocity) const;
    Vec2 Velocity(EntityId id) const;
    // `translation` is the ray direction multiplied by its length.
    RayHit Raycast(Vec2 origin, Vec2 translation, std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const;
    std::vector<RayHit2D> RaycastAll(Vec2 origin, Vec2 translation, std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const {
        return Physics2D().RaycastAll(origin, translation, maskBits);
    }
    std::vector<EntityId> OverlapCircle(Vec2 center, float radius, std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const {
        return Physics2D().OverlapCircle(center, radius, maskBits);
    }
    std::vector<EntityId> OverlapBox(
        Vec2 center,
        Vec2 halfExtents,
        float angleRadians = 0.0f,
        std::uint64_t maskBits = 0xFFFFFFFFFFFFFFFFULL) const {
        return Physics2D().OverlapBox(center, halfExtents, angleRadians, maskBits);
    }

    bool UiClicked(EntityId id) const;
    void SetUiText(EntityId id, std::string_view text) const;
    // World-space text on an entity that already has a text component.
    void SetText(EntityId id, std::string_view text) const;
    std::string Text(EntityId id) const;
    void SetUiValue(EntityId id, float value) const;
    std::string UiText(EntityId id) const;
    float UiValue(EntityId id) const;
    bool UiHovered(EntityId id) const;
    bool UiFocused(EntityId id) const;
    void SetUiColor(EntityId id, Color color) const;
    void SetUiFill(EntityId id, Color color) const;
    void SetUiVisible(EntityId id, bool visible) const;
    bool UiVisible(EntityId id) const;
    void SetUiTextColor(EntityId id, Color color) const;
    bool UiChecked(EntityId id) const;
    void SetUiChecked(EntityId id, bool checked) const;
    void SetUiDisabled(EntityId id, bool disabled) const;
    bool UiDisabled(EntityId id) const;
    Vec2 UiScroll(EntityId id) const;
    void SetUiScroll(EntityId id, Vec2 scroll) const;

    float Time() const;
    float DeltaTime() const;
    // Wall-clock frame delta, ignoring time scale. Use this to keep menus moving during hit-stop.
    float UnscaledDeltaTime() const;
    float TimeScale() const;
    // Values below 0, and non-finite values, become 0. 0 pauses scaled time. 1 is normal speed.
    void SetTimeScale(float scale) const;

    // Fullscreen changes the monitor video mode. Borderless covers the desktop mode.
    void SetDisplayMode(DisplayMode mode) const;
    DisplayMode GetDisplayMode() const;
    // Ignored when either size is below 1. Borderless keeps the monitor size until windowed mode.
    void SetResolution(int width, int height) const;
    int WindowWidth() const;
    int WindowHeight() const;
    // Asset id, resolved like other files. An empty path clears the icon. False when the image cannot be loaded.
    bool SetWindowIcon(std::string_view path) const;
    void SetCursorVisible(bool visible) const;
    bool CursorVisible() const;
    // Hides the cursor and reports mouse motion while it is outside the view.
    void SetCursorLocked(bool locked) const;
    bool CursorLocked() const;
    // Cover the screen. Progress moves with unscaled time, including during hit-stop.
    void FadeOut(float seconds, Vec3 color) const;
    // Reveal the screen. Starts covered and clears over `seconds`.
    void FadeIn(float seconds, Vec3 color) const;
    // `direction` is screen space. (1, 0) covers left to right. (0, 1) covers from the bottom.
    void WipeOut(float seconds, Vec2 direction, Vec3 color) const;
    void WipeIn(float seconds, Vec2 direction, Vec3 color) const;

    bool Exists(EntityId id) const;
    void SetActive(EntityId id, bool active) const;
    bool IsActiveSelf(EntityId id) const;
    bool IsActive(EntityId id) const;
    std::string Tag(EntityId id) const;
    void SetTag(EntityId id, std::string_view tag) const;
    bool HasTag(EntityId id, std::string_view tag) const;
    std::vector<EntityId> FindByTag(std::string_view tag) const;
    EntityId Parent(EntityId id) const;
    bool SetParent(EntityId id, EntityId parent) const;
    int ChildCount(EntityId id) const;
    EntityId ChildAt(EntityId id, int index) const;
    std::vector<EntityId> Children(EntityId id) const;
    std::vector<EntityId> FindAll(std::string_view name) const;
    float WorldRotation(EntityId id) const;
    Vec2 WorldScale(EntityId id) const;
    void Translate(EntityId id, Vec2 delta) const;

    bool HasComponent(EntityId id, ComponentKind kind) const;
    bool AddComponent(EntityId id, ComponentKind kind) const;
    bool RemoveComponent(EntityId id, ComponentKind kind) const;
    bool HasBehavior(EntityId id, std::string_view name) const;
    bool AddBehavior(EntityId id, std::string_view name) const;
    bool RemoveBehavior(EntityId id, std::string_view name) const;

    Color SpriteTint(EntityId id) const;
    void SetSpriteTint(EntityId id, Color color) const;
    int SpriteFrame(EntityId id) const;
    void SetSpriteFrame(EntityId id, int frame) const;
    std::string SpriteAnimation(EntityId id) const;
    void SetSpriteAnimation(EntityId id, std::string_view clip) const;
    bool SpriteFlipX(EntityId id) const;
    void SetSpriteFlipX(EntityId id, bool flip) const;
    bool SpriteFlipY(EntityId id) const;
    void SetSpriteFlipY(EntityId id, bool flip) const;
    std::string SortingLayer(EntityId id) const;
    void SetSortingLayer(EntityId id, std::string_view layer) const;
    int OrderInLayer(EntityId id) const;
    void SetOrderInLayer(EntityId id, int order) const;

    void ApplyForce(EntityId id, Vec2 force) const;
    void ApplyImpulse(EntityId id, Vec2 impulse) const;
    float GravityScale(EntityId id) const;
    void SetGravityScale(EntityId id, float scale) const;
    float AngularVelocity(EntityId id) const;
    void SetAngularVelocity(EntityId id, float radiansPerSecond) const;

    EntityId PrimaryCamera() const;
    void SetPrimaryCamera(EntityId id) const;
    float CameraSize(EntityId id) const;
    void SetCameraSize(EntityId id, float size) const;

    int TileAt(EntityId id, int x, int y) const;
    void SetTile(EntityId id, int x, int y, int frame) const;

    float ParticleRate(EntityId id) const;
    void SetParticleRate(EntityId id, float rate) const;
    int ParticleCount(EntityId id) const;
    void SetParticleColors(EntityId id, Color start, Color end) const;
    void PlayParticles(EntityId id) const;
    void StopParticles(EntityId id) const;
    void BurstParticles(EntityId id, int count) const;

    // Queued for the play-mode overlay. `duration` is seconds of scaled time; 0 lasts until the next play tick.
    // `halfExtents` matches OverlapBox / OverlapBox3D. Circles lie in the XY plane. A null host pointer does nothing.
    void DebugLine(Vec3 start, Vec3 end, Color color = kDebugColor, float duration = 0.0f) const;
    void DebugLine(Vec2 start, Vec2 end, Color color = kDebugColor, float duration = 0.0f) const;
    void DebugRect(
        Vec2 center,
        Vec2 halfExtents,
        float rotationRadians = 0.0f,
        Color color = kDebugColor,
        float duration = 0.0f) const;
    void DebugCircle(Vec3 center, float radius, Color color = kDebugColor, float duration = 0.0f) const;
    void DebugCircle(Vec2 center, float radius, Color color = kDebugColor, float duration = 0.0f) const;
    void DebugBox(
        Vec3 center,
        Vec3 halfExtents,
        Quat rotation = Quat::Identity(),
        Color color = kDebugColor,
        float duration = 0.0f) const;
    void DebugSphere(Vec3 center, float radius, Color color = kDebugColor, float duration = 0.0f) const;

    void EmitEvent(std::string_view name, std::string_view payload = {}) const;

    // Reads or writes a reflected field on a behavior. False when the behavior, field, or type is missing.
    template <typename T>
    bool ReadField(EntityId id, std::string_view behavior, std::string_view field, T& out) const;
    template <typename T>
    bool WriteField(EntityId id, std::string_view behavior, std::string_view field, const T& value) const;

    // Scaled-time timers. After(0) runs on the next OnUpdate. A non-positive tween finishes immediately.
    TimerId After(float seconds, std::function<void(Context&)> callback) const;
    TimerId Every(float seconds, std::function<void(Context&)> callback) const;
    TimerId Tween(float seconds, std::function<void(Context&, float)> apply, Ease ease = Ease::Linear) const;
    void Cancel(TimerId id) const;

private:
    void Log(int level, const std::string& message) const;
    std::string Text(const char* (*read)(void* user, EntityId id), EntityId id) const;
    std::string Arg(std::string_view value) const { return std::string(value); }
    bool ReadRawField(EntityId id, const std::string& behavior, const std::string& field, HykoValue& out) const;
    bool WriteRawField(EntityId id, const std::string& behavior, const std::string& field, const HykoValue& value) const;

    HykoHost* m_Host = nullptr;
    EntityId m_Entity = kNullEntity;
    void* m_Instance = nullptr;
};

class Behavior {
public:
    virtual ~Behavior() = default;
    virtual void OnStart(Context& ctx) { (void)ctx; }
    virtual void OnUpdate(Context& ctx, float dt) {
        (void)ctx;
        (void)dt;
    }
    // Once per physics step (1/60s of scaled time), immediately before that step.
    // `fixedDt` is always the fixed step, not the frame delta.
    virtual void OnFixedUpdate(Context& ctx, float fixedDt) {
        (void)ctx;
        (void)fixedDt;
    }
    virtual void OnDestroy(Context& ctx) { (void)ctx; }
    virtual void OnCollisionEnter(Context& ctx, EntityId other) {
        (void)ctx;
        (void)other;
    }
    virtual void OnCollisionExit(Context& ctx, EntityId other) {
        (void)ctx;
        (void)other;
    }
    virtual void OnCollisionEnter2D(Context& ctx, const ContactInfo2D& contact) {
        (void)ctx;
        (void)contact;
    }
    virtual void OnCollisionExit2D(Context& ctx, const ContactInfo2D& contact) {
        (void)ctx;
        (void)contact;
    }
    virtual void OnTriggerEnter2D(Context& ctx, EntityId other) {
        (void)ctx;
        (void)other;
    }
    virtual void OnTriggerExit2D(Context& ctx, EntityId other) {
        (void)ctx;
        (void)other;
    }
    virtual void OnCollisionEnter3D(Context& ctx, const ContactInfo3D& contact) {
        (void)ctx;
        (void)contact;
    }
    virtual void OnCollisionExit3D(Context& ctx, const ContactInfo3D& contact) {
        (void)ctx;
        (void)contact;
    }
    virtual void OnTriggerEnter3D(Context& ctx, EntityId other) {
        (void)ctx;
        (void)other;
    }
    virtual void OnTriggerExit3D(Context& ctx, EntityId other) {
        (void)ctx;
        (void)other;
    }
    virtual void OnEvent(Context& ctx, std::string_view name, std::string_view payload) {
        (void)ctx;
        (void)name;
        (void)payload;
    }
    // Fired when this entity's animator passes a keyed event such as "footstep".
    virtual void OnAnimationEvent(Context& ctx, std::string_view name) {
        (void)ctx;
        (void)name;
    }
    // Main thread, while a background scene load is in progress. `progress` is 0..1.
    virtual void OnSceneLoadProgress(Context& ctx, float progress, std::string_view status) {
        (void)ctx;
        (void)progress;
        (void)status;
    }
};

namespace detail {

inline std::vector<HykoBehaviorDesc>& RegisteredBehaviors() {
    static std::vector<HykoBehaviorDesc> behaviors;
    return behaviors;
}

inline std::vector<std::vector<HykoFieldDesc>>& FieldStorage() {
    static std::vector<std::vector<HykoFieldDesc>> storage;
    return storage;
}

template <typename T>
struct IsStdVector : std::false_type {};

template <typename T, typename Allocator>
struct IsStdVector<std::vector<T, Allocator>> : std::true_type {};

template <typename E, typename = void>
struct IsReflectedEnum : std::false_type {};

template <typename E>
struct IsReflectedEnum<
    E,
    std::void_t<
        decltype(HykoEnumNames(std::declval<E>())),
        decltype(HykoEnumCount(std::declval<E>())),
        decltype(HykoEnumJoined(std::declval<E>())),
        decltype(HykoEnumJoinedLength(std::declval<E>()))>> : std::bool_constant<std::is_enum_v<E>> {};

struct EnumNameTable {
    std::vector<std::string> owned;
    std::vector<const char*> views;
    std::string joined;
    int count = 0;

    explicit EnumNameTable(const char* text) {
        std::string current;
        const auto flush = [&] {
            std::size_t begin = 0;
            while (begin < current.size() && (current[begin] == ' ' || current[begin] == '\t')) {
                ++begin;
            }
            std::size_t end = current.size();
            while (end > begin && (current[end - 1] == ' ' || current[end - 1] == '\t')) {
                --end;
            }
            const std::size_t equals = current.find('=', begin);
            if (equals != std::string::npos && equals < end) {
                end = equals;
                while (end > begin && (current[end - 1] == ' ' || current[end - 1] == '\t')) {
                    --end;
                }
            }
            if (end > begin) {
                owned.push_back(current.substr(begin, end - begin));
            }
            current.clear();
        };
        if (text != nullptr) {
            for (const char* cursor = text; *cursor != '\0'; ++cursor) {
                if (*cursor == ',') {
                    flush();
                } else {
                    current.push_back(*cursor);
                }
            }
        }
        flush();
        views.reserve(owned.size());
        for (std::size_t index = 0; index < owned.size(); ++index) {
            if (index != 0) {
                joined.push_back('\n');
            }
            joined += owned[index];
        }
        for (const std::string& name : owned) {
            views.push_back(name.c_str());
        }
        count = static_cast<int>(owned.size());
    }
};

inline std::vector<std::string> SplitLines(const char* data, int length) {
    std::vector<std::string> names;
    if (data == nullptr || length <= 0) {
        return names;
    }
    std::string current;
    for (int index = 0; index < length; ++index) {
        if (data[index] == '\n') {
            if (!current.empty()) {
                names.push_back(current);
            }
            current.clear();
        } else {
            current.push_back(data[index]);
        }
    }
    if (!current.empty()) {
        names.push_back(std::move(current));
    }
    return names;
}

inline void AppendRaw(std::string& out, const void* data, std::size_t size) {
    const auto* bytes = static_cast<const char*>(data);
    out.append(bytes, bytes + size);
}

inline void AppendI32(std::string& out, std::int32_t value) {
    AppendRaw(out, &value, sizeof(value));
}

inline void AppendF32(std::string& out, float value) {
    AppendRaw(out, &value, sizeof(value));
}

inline void AppendU64(std::string& out, std::uint64_t value) {
    AppendRaw(out, &value, sizeof(value));
}

inline void AppendString(std::string& out, std::string_view value) {
    const auto size = static_cast<std::uint32_t>(value.size());
    AppendRaw(out, &size, sizeof(size));
    if (size > 0) {
        AppendRaw(out, value.data(), size);
    }
}

struct ByteReader {
    const char* data = nullptr;
    int size = 0;
    int pos = 0;
    bool ok = true;

    bool Need(int count) {
        if (!ok || count < 0 || pos < 0 || pos > size - count) {
            ok = false;
            return false;
        }
        return true;
    }

    std::int32_t I32() {
        std::int32_t value = 0;
        if (Need(static_cast<int>(sizeof(value)))) {
            std::memcpy(&value, data + pos, sizeof(value));
            pos += static_cast<int>(sizeof(value));
        }
        return value;
    }

    float F32() {
        float value = 0.0f;
        if (Need(static_cast<int>(sizeof(value)))) {
            std::memcpy(&value, data + pos, sizeof(value));
            pos += static_cast<int>(sizeof(value));
        }
        return value;
    }

    std::uint64_t U64() {
        std::uint64_t value = 0;
        if (Need(static_cast<int>(sizeof(value)))) {
            std::memcpy(&value, data + pos, sizeof(value));
            pos += static_cast<int>(sizeof(value));
        }
        return value;
    }

    std::string String() {
        const std::uint32_t length = static_cast<std::uint32_t>(I32());
        if (!ok || !Need(static_cast<int>(length))) {
            return {};
        }
        std::string value(data + pos, data + pos + static_cast<int>(length));
        pos += static_cast<int>(length);
        return value;
    }
};

inline std::string& VectorBlob() {
    thread_local std::string buffer;
    return buffer;
}

enum class TimerKind { After, Every, Tween };

struct ScheduledTimer {
    std::uint64_t id = 0;
    TimerKind kind = TimerKind::After;
    float remaining = 0.0f;
    float interval = 0.0f;
    float duration = 0.0f;
    float elapsed = 0.0f;
    Ease ease = Ease::Linear;
    bool pending = false;
    std::function<void(Context&)> callback;
    std::function<void(Context&, float)> tween;
};

struct TimerState {
    std::vector<ScheduledTimer> timers;
    std::uint64_t nextId = 1;
    bool ticking = false;
};

inline std::unordered_map<void*, TimerState>& TimerStates() {
    static std::unordered_map<void*, TimerState> states;
    return states;
}

inline void ClearTimers(void* instance) {
    if (instance != nullptr) {
        TimerStates().erase(instance);
    }
}

inline void CancelTimer(void* instance, std::uint64_t id) {
    if (instance == nullptr || id == 0) {
        return;
    }
    const auto found = TimerStates().find(instance);
    if (found == TimerStates().end()) {
        return;
    }
    std::erase_if(found->second.timers, [&](const ScheduledTimer& timer) { return timer.id == id; });
    if (found->second.timers.empty() && !found->second.ticking) {
        TimerStates().erase(found);
    }
}

inline ScheduledTimer* FindTimer(void* instance, std::uint64_t id) {
    const auto found = TimerStates().find(instance);
    if (found == TimerStates().end()) {
        return nullptr;
    }
    for (ScheduledTimer& timer : found->second.timers) {
        if (timer.id == id) {
            return &timer;
        }
    }
    return nullptr;
}

inline std::uint64_t PushTimer(void* instance, ScheduledTimer timer) {
    if (instance == nullptr) {
        return 0;
    }
    TimerState& state = TimerStates()[instance];
    timer.id = state.nextId++;
    if (timer.id == 0) {
        timer.id = state.nextId++;
    }
    timer.pending = state.ticking;
    const std::uint64_t id = timer.id;
    state.timers.push_back(std::move(timer));
    return id;
}

inline void TickTimers(void* instance, HykoHost* host, EntityId entity, float dt) {
    const auto found = TimerStates().find(instance);
    if (found == TimerStates().end()) {
        return;
    }
    found->second.ticking = true;
    std::vector<std::uint64_t> ids;
    ids.reserve(found->second.timers.size());
    for (const ScheduledTimer& timer : found->second.timers) {
        if (!timer.pending) {
            ids.push_back(timer.id);
        }
    }
    for (const std::uint64_t id : ids) {
        if (TimerStates().find(instance) == TimerStates().end()) {
            return;
        }
        ScheduledTimer* timer = FindTimer(instance, id);
        if (timer == nullptr || timer->pending) {
            continue;
        }
        if (timer->kind == TimerKind::After) {
            timer->remaining -= dt;
            if (timer->remaining > 0.0f) {
                continue;
            }
            std::function<void(Context&)> callback = std::move(timer->callback);
            CancelTimer(instance, id);
            if (callback) {
                Context ctx(host, entity, instance);
                callback(ctx);
            }
        } else if (timer->kind == TimerKind::Every) {
            timer->remaining -= dt;
            if (timer->remaining > 0.0f) {
                continue;
            }
            const float interval = timer->interval;
            timer->remaining += interval;
            if (timer->remaining < 0.0f) {
                timer->remaining = interval;
            }
            std::function<void(Context&)> callback = timer->callback;
            if (callback) {
                Context ctx(host, entity, instance);
                callback(ctx);
            }
        } else {
            const float duration = timer->duration;
            timer->elapsed += dt;
            const float elapsed = timer->elapsed;
            const Ease ease = timer->ease;
            const float u = duration <= 0.0f ? 1.0f : std::min(elapsed / duration, 1.0f);
            const bool done = u >= 1.0f;
            std::function<void(Context&, float)> apply = timer->tween;
            if (done) {
                CancelTimer(instance, id);
            }
            if (apply) {
                Context ctx(host, entity, instance);
                apply(ctx, ApplyEase(ease, u));
            }
        }
    }
    const auto again = TimerStates().find(instance);
    if (again == TimerStates().end()) {
        return;
    }
    for (ScheduledTimer& timer : again->second.timers) {
        timer.pending = false;
    }
    again->second.ticking = false;
    if (again->second.timers.empty()) {
        TimerStates().erase(again);
    }
}

template <typename T>
void* CreateBehavior() {
    return new T();
}

template <typename T>
void DestroyBehavior(void* instance) {
    delete static_cast<T*>(instance);
}

template <typename T>
void StartThunk(void* instance, HykoHost* host, EntityId entity) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnStart(ctx);
}

template <typename T>
void UpdateThunk(void* instance, HykoHost* host, EntityId entity, float dt) {
    TickTimers(instance, host, entity, dt);
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnUpdate(ctx, dt);
}

template <typename T>
void FixedUpdateThunk(void* instance, HykoHost* host, EntityId entity, float fixedDt) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnFixedUpdate(ctx, fixedDt);
}

template <typename T>
void DestroyThunk(void* instance, HykoHost* host, EntityId entity) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnDestroy(ctx);
    ClearTimers(instance);
}

template <typename T>
void EnterThunk(void* instance, HykoHost* host, EntityId entity, EntityId other) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnCollisionEnter(ctx, other);
}

template <typename T>
void ExitThunk(void* instance, HykoHost* host, EntityId entity, EntityId other) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnCollisionExit(ctx, other);
}

template <typename T>
void Enter2DThunk(void* instance, HykoHost* host, EntityId entity, const HykoContact2D* raw) {
    Context ctx(host, entity, instance);
    ContactInfo2D info;
    if (raw != nullptr) {
        info.other = raw->other;
        info.normal = Vec2{raw->nx, raw->ny};
        info.point = Vec2{raw->px, raw->py};
        info.isSensor = raw->isSensor != 0;
    }
    static_cast<T*>(instance)->OnCollisionEnter2D(ctx, info);
}

template <typename T>
void Exit2DThunk(void* instance, HykoHost* host, EntityId entity, const HykoContact2D* raw) {
    Context ctx(host, entity, instance);
    ContactInfo2D info;
    if (raw != nullptr) {
        info.other = raw->other;
        info.normal = Vec2{raw->nx, raw->ny};
        info.point = Vec2{raw->px, raw->py};
        info.isSensor = raw->isSensor != 0;
    }
    static_cast<T*>(instance)->OnCollisionExit2D(ctx, info);
}

template <typename T>
void TriggerEnter2DThunk(void* instance, HykoHost* host, EntityId entity, EntityId other) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnTriggerEnter2D(ctx, other);
}

template <typename T>
void TriggerExit2DThunk(void* instance, HykoHost* host, EntityId entity, EntityId other) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnTriggerExit2D(ctx, other);
}

template <typename T>
void Enter3DThunk(void* instance, HykoHost* host, EntityId entity, const HykoContact3D* raw) {
    Context ctx(host, entity, instance);
    ContactInfo3D info;
    if (raw != nullptr) {
        info.other = raw->other;
        info.normal = Vec3{raw->nx, raw->ny, raw->nz};
        info.point = Vec3{raw->px, raw->py, raw->pz};
        info.isSensor = raw->isSensor != 0;
    }
    static_cast<T*>(instance)->OnCollisionEnter3D(ctx, info);
}

template <typename T>
void Exit3DThunk(void* instance, HykoHost* host, EntityId entity, const HykoContact3D* raw) {
    Context ctx(host, entity, instance);
    ContactInfo3D info;
    if (raw != nullptr) {
        info.other = raw->other;
        info.normal = Vec3{raw->nx, raw->ny, raw->nz};
        info.point = Vec3{raw->px, raw->py, raw->pz};
        info.isSensor = raw->isSensor != 0;
    }
    static_cast<T*>(instance)->OnCollisionExit3D(ctx, info);
}

template <typename T>
void TriggerEnter3DThunk(void* instance, HykoHost* host, EntityId entity, EntityId other) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnTriggerEnter3D(ctx, other);
}

template <typename T>
void TriggerExit3DThunk(void* instance, HykoHost* host, EntityId entity, EntityId other) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnTriggerExit3D(ctx, other);
}

template <typename T>
void EventThunk(void* instance, HykoHost* host, EntityId entity, const char* name, const char* payload) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnEvent(
        ctx,
        name != nullptr ? std::string_view(name) : std::string_view(),
        payload != nullptr ? std::string_view(payload) : std::string_view());
}

template <typename T>
void AnimationEventThunk(void* instance, HykoHost* host, EntityId entity, const char* name) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnAnimationEvent(ctx, name != nullptr ? std::string_view(name) : std::string_view());
}

template <typename T>
void SceneLoadProgressThunk(void* instance, HykoHost* host, EntityId entity, float progress, const char* status) {
    Context ctx(host, entity, instance);
    static_cast<T*>(instance)->OnSceneLoadProgress(
        ctx,
        progress,
        status != nullptr ? std::string_view(status) : std::string_view());
}

template <typename M>
constexpr int FieldTypeOf() {
    if constexpr (std::is_same_v<M, bool>) {
        return HykoFieldBool;
    } else if constexpr (std::is_same_v<M, EntityId>) {
        return HykoFieldEntity;
    } else if constexpr (std::is_same_v<M, int>) {
        return HykoFieldInt;
    } else if constexpr (std::is_same_v<M, float>) {
        return HykoFieldFloat;
    } else if constexpr (std::is_same_v<M, std::string>) {
        return HykoFieldString;
    } else if constexpr (std::is_same_v<M, Vec2>) {
        return HykoFieldVec2;
    } else if constexpr (std::is_same_v<M, Vec3>) {
        return HykoFieldVec3;
    } else if constexpr (std::is_same_v<M, Color>) {
        return HykoFieldColor;
    } else if constexpr (std::is_same_v<M, AssetRef> || IsDataAssetRef<M>::value) {
        return HykoFieldAsset;
    } else if constexpr (std::is_enum_v<M>) {
        static_assert(IsReflectedEnum<M>::value, "Declare enums with HYKO_ENUM before using them as a HYKO_FIELD");
        return HykoFieldEnum;
    } else if constexpr (IsStdVector<M>::value) {
        using Element = typename M::value_type;
        static_assert(!IsStdVector<Element>::value, "Hyko fields do not support nested std::vector values");
        if constexpr (!IsStdVector<Element>::value) {
            static_assert(FieldTypeOf<Element>() >= 0, "Hyko vector elements must be a supported field type");
        }
        return HykoFieldVector;
    } else {
        static_assert(
            sizeof(M) == 0,
            "Hyko fields support bool, int, float, Vec2, Vec3, Color, string, EntityId, AssetRef, HYKO_ENUM, and std::vector<T>");
        return -1;
    }
}

template <typename T>
void AppendElement(std::string& out, const T& value) {
    if constexpr (std::is_same_v<T, bool>) {
        AppendI32(out, value ? 1 : 0);
    } else if constexpr (std::is_same_v<T, int>) {
        AppendI32(out, value);
    } else if constexpr (std::is_same_v<T, float>) {
        AppendF32(out, value);
    } else if constexpr (std::is_same_v<T, Vec2>) {
        AppendF32(out, value.x);
        AppendF32(out, value.y);
    } else if constexpr (std::is_same_v<T, Vec3>) {
        AppendF32(out, value.x);
        AppendF32(out, value.y);
        AppendF32(out, value.z);
    } else if constexpr (std::is_same_v<T, Color>) {
        AppendF32(out, value.r);
        AppendF32(out, value.g);
        AppendF32(out, value.b);
        AppendF32(out, value.a);
    } else if constexpr (std::is_same_v<T, std::string>) {
        AppendString(out, value);
    } else if constexpr (std::is_same_v<T, EntityId>) {
        AppendU64(out, value);
    } else if constexpr (std::is_same_v<T, AssetRef>) {
        AppendI32(out, static_cast<std::int32_t>(value.kind));
        AppendString(out, value.path);
    } else if constexpr (IsDataAssetRef<T>::value) {
        AppendI32(out, static_cast<std::int32_t>(AssetKind::DataAsset));
        AppendString(out, value.path);
    } else if constexpr (std::is_enum_v<T>) {
        AppendI32(out, static_cast<std::int32_t>(value));
    }
}

template <typename T>
bool ReadElement(ByteReader& reader, T& value) {
    if constexpr (std::is_same_v<T, bool>) {
        value = reader.I32() != 0;
    } else if constexpr (std::is_same_v<T, int>) {
        value = reader.I32();
    } else if constexpr (std::is_same_v<T, float>) {
        value = reader.F32();
    } else if constexpr (std::is_same_v<T, Vec2>) {
        value.x = reader.F32();
        value.y = reader.F32();
    } else if constexpr (std::is_same_v<T, Vec3>) {
        value.x = reader.F32();
        value.y = reader.F32();
        value.z = reader.F32();
    } else if constexpr (std::is_same_v<T, Color>) {
        value.r = reader.F32();
        value.g = reader.F32();
        value.b = reader.F32();
        value.a = reader.F32();
    } else if constexpr (std::is_same_v<T, std::string>) {
        value = reader.String();
    } else if constexpr (std::is_same_v<T, EntityId>) {
        value = reader.U64();
    } else if constexpr (std::is_same_v<T, AssetRef>) {
        value.kind = static_cast<AssetKind>(reader.I32());
        value.path = reader.String();
    } else if constexpr (IsDataAssetRef<T>::value) {
        (void)reader.I32();
        value.path = reader.String();
    } else if constexpr (std::is_enum_v<T>) {
        value = static_cast<T>(reader.I32());
    }
    return reader.ok;
}

template <typename M>
void StoreMember(HykoValue* out, const M& value) {
    out->type = FieldTypeOf<M>();
    if constexpr (std::is_same_v<M, bool>) {
        out->boolean = value ? 1 : 0;
    } else if constexpr (std::is_same_v<M, EntityId>) {
        out->entity = value;
    } else if constexpr (std::is_same_v<M, int>) {
        out->integer = value;
    } else if constexpr (std::is_same_v<M, float>) {
        out->number = value;
    } else if constexpr (std::is_same_v<M, std::string>) {
        out->string = value.c_str();
    } else if constexpr (std::is_same_v<M, Vec2>) {
        out->x = value.x;
        out->y = value.y;
    } else if constexpr (std::is_same_v<M, Vec3>) {
        out->x = value.x;
        out->y = value.y;
        out->z = value.z;
    } else if constexpr (std::is_same_v<M, Color>) {
        out->x = value.r;
        out->y = value.g;
        out->z = value.b;
        out->w = value.a;
    } else if constexpr (std::is_same_v<M, AssetRef>) {
        out->extra = static_cast<int>(value.kind);
        out->string = value.path.c_str();
    } else if constexpr (IsDataAssetRef<M>::value) {
        out->extra = static_cast<int>(AssetKind::DataAsset);
        out->string = value.path.c_str();
    } else if constexpr (IsReflectedEnum<M>::value) {
        out->integer = static_cast<int>(value);
        out->extra = HykoEnumCount(M{});
        out->list = HykoEnumJoined(M{});
        out->listLength = HykoEnumJoinedLength(M{});
    } else if constexpr (IsStdVector<M>::value) {
        using Element = typename M::value_type;
        out->extra = FieldTypeOf<Element>();
        std::string& blob = VectorBlob();
        blob.clear();
        AppendI32(blob, static_cast<std::int32_t>(value.size()));
        for (const Element& element : value) {
            AppendElement(blob, element);
        }
        out->list = blob.data();
        out->listLength = static_cast<int>(blob.size());
        if constexpr (IsReflectedEnum<Element>::value) {
            out->string = HykoEnumJoined(Element{});
        }
    }
}

template <typename M>
bool LoadMember(const HykoValue* in, M& value) {
    if (in == nullptr || in->type != FieldTypeOf<M>()) {
        return false;
    }
    if constexpr (std::is_same_v<M, bool>) {
        value = in->boolean != 0;
    } else if constexpr (std::is_same_v<M, EntityId>) {
        value = in->entity;
    } else if constexpr (std::is_same_v<M, int>) {
        value = in->integer;
    } else if constexpr (std::is_same_v<M, float>) {
        value = in->number;
    } else if constexpr (std::is_same_v<M, std::string>) {
        value = in->string != nullptr ? in->string : "";
    } else if constexpr (std::is_same_v<M, Vec2>) {
        value.x = in->x;
        value.y = in->y;
    } else if constexpr (std::is_same_v<M, Vec3>) {
        value.x = in->x;
        value.y = in->y;
        value.z = in->z;
    } else if constexpr (std::is_same_v<M, Color>) {
        value.r = in->x;
        value.g = in->y;
        value.b = in->z;
        value.a = in->w;
    } else if constexpr (std::is_same_v<M, AssetRef>) {
        value.kind = static_cast<AssetKind>(in->extra);
        value.path = in->string != nullptr ? in->string : "";
    } else if constexpr (IsDataAssetRef<M>::value) {
        value.path = in->string != nullptr ? in->string : "";
    } else if constexpr (IsReflectedEnum<M>::value) {
        value = static_cast<M>(in->integer);
    } else if constexpr (IsStdVector<M>::value) {
        using Element = typename M::value_type;
        if (in->extra != FieldTypeOf<Element>()) {
            return false;
        }
        if (in->list == nullptr || in->listLength <= 0) {
            value.clear();
            return true;
        }
        ByteReader reader{in->list, in->listLength, 0, true};
        const int count = reader.I32();
        if (!reader.ok || count < 0 || count > 1000000) {
            return false;
        }
        std::vector<Element> parsed;
        parsed.reserve(static_cast<std::size_t>(count));
        for (int index = 0; index < count; ++index) {
            Element element{};
            if (!ReadElement(reader, element)) {
                return false;
            }
            parsed.push_back(std::move(element));
        }
        if (!reader.ok || reader.pos != reader.size) {
            return false;
        }
        value = std::move(parsed);
    }
    return true;
}

template <typename T, auto Member>
void FieldGet(const void* instance, HykoValue* out) {
    *out = {};
    const auto& value = static_cast<const T*>(instance)->*Member;
    using M = std::remove_cvref_t<decltype(value)>;
    StoreMember<M>(out, value);
}

template <typename T, auto Member>
void FieldSet(void* instance, const HykoValue* in) {
    if (in == nullptr) {
        return;
    }
    auto& value = static_cast<T*>(instance)->*Member;
    using M = std::remove_cvref_t<decltype(value)>;
    LoadMember<M>(in, value);
}

template <typename T, auto Member>
HykoFieldDesc MakeField(const char* name) {
    using M = std::remove_cvref_t<decltype(std::declval<const T&>().*Member)>;
    HykoFieldDesc desc;
    desc.name = name;
    desc.type = FieldTypeOf<M>();
    desc.get = &FieldGet<T, Member>;
    desc.set = &FieldSet<T, Member>;
    return desc;
}

template <typename T>
void RegisterBehavior(const char* name, std::initializer_list<HykoFieldDesc> fields) {
    std::vector<HykoFieldDesc>& stored = FieldStorage().emplace_back(fields.begin(), fields.end());
    HykoBehaviorDesc desc;
    desc.name = name;
    desc.create = &CreateBehavior<T>;
    desc.destroy = &DestroyBehavior<T>;
    desc.onStart = &StartThunk<T>;
    desc.onUpdate = &UpdateThunk<T>;
    desc.onFixedUpdate = &FixedUpdateThunk<T>;
    desc.onDestroy = &DestroyThunk<T>;
    desc.onCollisionEnter = &EnterThunk<T>;
    desc.onCollisionExit = &ExitThunk<T>;
    desc.onCollisionEnter2D = &Enter2DThunk<T>;
    desc.onCollisionExit2D = &Exit2DThunk<T>;
    desc.onTriggerEnter2D = &TriggerEnter2DThunk<T>;
    desc.onTriggerExit2D = &TriggerExit2DThunk<T>;
    desc.onCollisionEnter3D = &Enter3DThunk<T>;
    desc.onCollisionExit3D = &Exit3DThunk<T>;
    desc.onTriggerEnter3D = &TriggerEnter3DThunk<T>;
    desc.onTriggerExit3D = &TriggerExit3DThunk<T>;
    desc.fields = stored.empty() ? nullptr : stored.data();
    desc.fieldCount = static_cast<int>(stored.size());
    desc.onEvent = &EventThunk<T>;
    desc.onAnimationEvent = &AnimationEventThunk<T>;
    desc.onSceneLoadProgress = &SceneLoadProgressThunk<T>;
    RegisteredBehaviors().push_back(desc);
}

inline std::vector<HykoDataAssetDesc>& RegisteredDataAssets() {
    static std::vector<HykoDataAssetDesc> assets;
    return assets;
}

template <typename T>
HykoDataAssetDesc*& DataAssetDescSlot() {
    static HykoDataAssetDesc* slot = nullptr;
    return slot;
}

template <typename T>
const HykoDataAssetDesc* DataAssetDescFor() {
    return DataAssetDescSlot<T>();
}

template <typename T>
void RegisterDataAsset(const char* name, std::initializer_list<HykoFieldDesc> fields) {
    std::vector<HykoFieldDesc>& stored = FieldStorage().emplace_back(fields.begin(), fields.end());
    HykoDataAssetDesc desc;
    desc.name = name;
    desc.create = &CreateBehavior<T>;
    desc.destroy = &DestroyBehavior<T>;
    desc.fields = stored.empty() ? nullptr : stored.data();
    desc.fieldCount = static_cast<int>(stored.size());
    RegisteredDataAssets().push_back(desc);
    static HykoDataAssetDesc persistentDesc = desc;
    DataAssetDescSlot<T>() = &persistentDesc;
}

inline void ExportBehaviors(HykoRegisterApi* api) {
    if (api == nullptr) {
        return;
    }
    for (const HykoBehaviorDesc& desc : RegisteredBehaviors()) {
        if (api->addSized != nullptr) {
            api->addSized(api->user, &desc, static_cast<int>(sizeof(desc)));
        } else if (api->add != nullptr) {
            api->add(api->user, &desc);
        }
    }
    if (api->addDataAsset != nullptr) {
        for (const HykoDataAssetDesc& desc : RegisteredDataAssets()) {
            api->addDataAsset(api->user, &desc);
        }
    }
}

}  // namespace detail

inline void Context::Log(int level, const std::string& message) const {
    if (m_Host != nullptr && m_Host->log != nullptr) {
        m_Host->log(m_Host->user, level, message.c_str());
    }
}

inline EntityId Context::Create(std::string_view name, EntityId parent) const {
    if (m_Host == nullptr || m_Host->createEntity == nullptr) {
        return kNullEntity;
    }
    const std::string text = Arg(name);
    return m_Host->createEntity(m_Host->user, text.c_str(), parent);
}

inline void Context::Destroy(EntityId id) const {
    if (m_Host != nullptr && m_Host->destroyEntity != nullptr) {
        m_Host->destroyEntity(m_Host->user, id);
    }
}

inline EntityId Context::Find(std::string_view name) const {
    if (m_Host == nullptr || m_Host->findEntity == nullptr) {
        return kNullEntity;
    }
    const std::string text = Arg(name);
    return m_Host->findEntity(m_Host->user, text.c_str());
}

inline std::string Context::Text(const char* (*read)(void*, EntityId), EntityId id) const {
    if (m_Host == nullptr || read == nullptr) {
        return {};
    }
    const char* value = read(m_Host->user, id);
    return value != nullptr ? std::string(value) : std::string();
}

inline std::string Context::Name(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->entityName : nullptr, id);
}

inline void Context::SetName(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->setEntityName == nullptr) {
        return;
    }
    const std::string text = Arg(name);
    m_Host->setEntityName(m_Host->user, id, text.c_str());
}

inline Vec2 Context::Position(EntityId id) const {
    Vec2 value;
    if (m_Host == nullptr || m_Host->getPosition == nullptr) {
        return value;
    }
    HykoVec2 raw;
    if (m_Host->getPosition(m_Host->user, id, &raw) != 0) {
        value.x = raw.x;
        value.y = raw.y;
    }
    return value;
}

inline void Context::SetPosition(EntityId id, Vec2 value) const {
    if (m_Host == nullptr || m_Host->setPosition == nullptr) {
        return;
    }
    const HykoVec2 raw{value.x, value.y};
    m_Host->setPosition(m_Host->user, id, &raw);
}

inline float Context::Rotation(EntityId id) const {
    if (m_Host == nullptr || m_Host->getRotation == nullptr) {
        return 0.0f;
    }
    float radians = 0.0f;
    if (m_Host->getRotation(m_Host->user, id, &radians) == 0) {
        return 0.0f;
    }
    return radians;
}

inline void Context::SetRotation(EntityId id, float radians) const {
    if (m_Host != nullptr && m_Host->setRotation != nullptr) {
        m_Host->setRotation(m_Host->user, id, radians);
    }
}

inline Vec2 Context::Scale(EntityId id) const {
    Vec2 value{1.0f, 1.0f};
    if (m_Host == nullptr || m_Host->getScale == nullptr) {
        return value;
    }
    HykoVec2 raw;
    if (m_Host->getScale(m_Host->user, id, &raw) != 0) {
        value.x = raw.x;
        value.y = raw.y;
    }
    return value;
}

inline void Context::SetScale(EntityId id, Vec2 value) const {
    if (m_Host == nullptr || m_Host->setScale == nullptr) {
        return;
    }
    const HykoVec2 raw{value.x, value.y};
    m_Host->setScale(m_Host->user, id, &raw);
}

inline Vec2 Context::WorldPosition(EntityId id) const {
    Vec2 value;
    if (m_Host == nullptr || m_Host->getWorldPosition == nullptr) {
        return value;
    }
    HykoVec2 raw;
    if (m_Host->getWorldPosition(m_Host->user, id, &raw) != 0) {
        value.x = raw.x;
        value.y = raw.y;
    }
    return value;
}

inline Vec3 Context::Position3D(EntityId id) const {
    Vec3 value;
    if (m_Host == nullptr || m_Host->getPosition3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getPosition3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline void Context::SetPosition3D(EntityId id, Vec3 value) const {
    if (m_Host == nullptr || m_Host->setPosition3D == nullptr) {
        return;
    }
    const HykoVec3 raw{value.x, value.y, value.z};
    m_Host->setPosition3D(m_Host->user, id, &raw);
}

inline void Context::Translate3D(EntityId id, Vec3 delta) const {
    SetPosition3D(id, Position3D(id) + delta);
}

inline Quat Context::Rotation3D(EntityId id) const {
    Quat value = Quat::Identity();
    if (m_Host == nullptr || m_Host->getRotation3D == nullptr) {
        return value;
    }
    HykoQuat raw;
    if (m_Host->getRotation3D(m_Host->user, id, &raw) != 0) {
        value = Quat{raw.w, raw.x, raw.y, raw.z};
    }
    return value;
}

inline void Context::SetRotation3D(EntityId id, Quat value) const {
    if (m_Host == nullptr || m_Host->setRotation3D == nullptr) {
        return;
    }
    const HykoQuat raw{value.w, value.x, value.y, value.z};
    m_Host->setRotation3D(m_Host->user, id, &raw);
}

inline Vec3 Context::Scale3D(EntityId id) const {
    Vec3 value{1.0f, 1.0f, 1.0f};
    if (m_Host == nullptr || m_Host->getScale3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getScale3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline void Context::SetScale3D(EntityId id, Vec3 value) const {
    if (m_Host == nullptr || m_Host->setScale3D == nullptr) {
        return;
    }
    const HykoVec3 raw{value.x, value.y, value.z};
    m_Host->setScale3D(m_Host->user, id, &raw);
}

inline Vec3 Context::WorldPosition3D(EntityId id) const {
    Vec3 value;
    if (m_Host == nullptr || m_Host->getWorldPosition3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getWorldPosition3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline Quat Context::WorldRotation3D(EntityId id) const {
    Quat value = Quat::Identity();
    if (m_Host == nullptr || m_Host->getWorldRotation3D == nullptr) {
        return value;
    }
    HykoQuat raw;
    if (m_Host->getWorldRotation3D(m_Host->user, id, &raw) != 0) {
        value = Quat{raw.w, raw.x, raw.y, raw.z};
    }
    return value;
}

inline Vec3 Context::WorldScale3D(EntityId id) const {
    Vec3 value{1.0f, 1.0f, 1.0f};
    if (m_Host == nullptr || m_Host->getWorldScale3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getWorldScale3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline std::string Context::Sprite(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->spritePath : nullptr, id);
}

inline void Context::SetSprite(EntityId id, std::string_view path) const {
    if (m_Host == nullptr || m_Host->setSpritePath == nullptr) {
        return;
    }
    const std::string text = Arg(path);
    m_Host->setSpritePath(m_Host->user, id, text.c_str());
}

inline bool Context::IsActionHeld(std::string_view name) const {
    if (m_Host == nullptr || m_Host->isActionHeld == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->isActionHeld(m_Host->user, text.c_str()) != 0;
}

inline bool Context::IsActionPressed(std::string_view name) const {
    if (m_Host == nullptr || m_Host->isActionPressed == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->isActionPressed(m_Host->user, text.c_str()) != 0;
}

inline bool Context::IsActionReleased(std::string_view name) const {
    if (m_Host == nullptr || m_Host->isActionReleased == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->isActionReleased(m_Host->user, text.c_str()) != 0;
}

inline float Context::ActionValue(std::string_view name) const {
    if (m_Host == nullptr || m_Host->actionValue == nullptr) {
        return 0.0f;
    }
    const std::string text = Arg(name);
    return m_Host->actionValue(m_Host->user, text.c_str());
}

inline bool Context::ClearActionBindings(std::string_view name) const {
    if (m_Host == nullptr || m_Host->clearActionBindings == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->clearActionBindings(m_Host->user, text.c_str()) != 0;
}

inline bool Context::BindActionKey(std::string_view name, int key, float scale) const {
    if (m_Host == nullptr || m_Host->bindActionKey == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->bindActionKey(m_Host->user, text.c_str(), key, scale) != 0;
}

inline bool Context::BindActionPadButton(std::string_view name, int button, int padSlot, float scale) const {
    if (m_Host == nullptr || m_Host->bindActionPadButton == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->bindActionPadButton(m_Host->user, text.c_str(), button, padSlot, scale) != 0;
}

inline bool Context::BindActionPadAxis(
    std::string_view name,
    int axis,
    int padSlot,
    float scale,
    float deadzone) const {
    if (m_Host == nullptr || m_Host->bindActionPadAxis == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->bindActionPadAxis(m_Host->user, text.c_str(), axis, padSlot, scale, deadzone) != 0;
}

inline bool Context::SaveInputOverrides() const {
    return m_Host != nullptr && m_Host->saveInputOverrides != nullptr &&
        m_Host->saveInputOverrides(m_Host->user) != 0;
}

inline bool Context::LoadInputOverrides() const {
    return m_Host != nullptr && m_Host->loadInputOverrides != nullptr &&
        m_Host->loadInputOverrides(m_Host->user) != 0;
}

inline void Context::BeginRebind(std::string_view name) const {
    if (m_Host == nullptr || m_Host->beginRebind == nullptr) {
        return;
    }
    const std::string text = Arg(name);
    m_Host->beginRebind(m_Host->user, text.c_str());
}

inline bool Context::PollRebind() const {
    return m_Host != nullptr && m_Host->pollRebind != nullptr && m_Host->pollRebind(m_Host->user) != 0;
}

inline void Context::CancelRebind() const {
    if (m_Host != nullptr && m_Host->cancelRebind != nullptr) {
        m_Host->cancelRebind(m_Host->user);
    }
}

inline void Context::SetGamepadRumble(int slot, float lowFreq, float highFreq, float durationSec) const {
    if (m_Host != nullptr && m_Host->setGamepadRumble != nullptr) {
        m_Host->setGamepadRumble(m_Host->user, slot, lowFreq, highFreq, durationSec);
    }
}

inline bool Context::SetLanguage(std::string_view language) const {
    if (m_Host == nullptr || m_Host->setLanguage == nullptr) {
        return false;
    }
    const std::string text = Arg(language);
    return m_Host->setLanguage(m_Host->user, text.c_str()) != 0;
}

inline std::string Context::Language() const {
    if (m_Host == nullptr || m_Host->language == nullptr) {
        return {};
    }
    const char* value = m_Host->language(m_Host->user);
    return value != nullptr ? std::string(value) : std::string{};
}

inline std::string Context::Localize(std::string_view id, std::string_view fallback) const {
    if (m_Host == nullptr || m_Host->localize == nullptr) {
        return std::string(fallback);
    }
    const std::string idText = Arg(id);
    const std::string fallbackText = Arg(fallback);
    const char* value = m_Host->localize(m_Host->user, idText.c_str(), fallbackText.c_str());
    return value != nullptr ? std::string(value) : fallbackText;
}

inline PointerState Context::Pointer() const {
    PointerState state;
    if (m_Host == nullptr || m_Host->pointer == nullptr) {
        return state;
    }
    HykoPointer raw;
    m_Host->pointer(m_Host->user, &raw);
    state.over = raw.over != 0;
    state.world = Vec2{raw.worldX, raw.worldY};
    state.left = raw.left != 0;
    state.right = raw.right != 0;
    state.middle = raw.middle != 0;
    state.scrollY = raw.scrollY;
    return state;
}

inline EntityId Context::Instantiate(std::string_view path, Vec2 position) const {
    if (m_Host == nullptr || m_Host->instantiate == nullptr) {
        return kNullEntity;
    }
    const std::string text = Arg(path);
    const HykoVec2 raw{position.x, position.y};
    return m_Host->instantiate(m_Host->user, text.c_str(), &raw);
}

inline bool Context::LoadScene(std::string_view id) const {
    if (m_Host == nullptr || m_Host->loadScene == nullptr) {
        return false;
    }
    const std::string text = Arg(id);
    return m_Host->loadScene(m_Host->user, text.c_str()) != 0;
}

inline bool Context::LoadSceneAsync(std::string_view id) const {
    if (m_Host == nullptr || m_Host->loadSceneAsync == nullptr) {
        return false;
    }
    const std::string text = Arg(id);
    return m_Host->loadSceneAsync(m_Host->user, text.c_str()) != 0;
}

inline float Context::SceneLoadProgress() const {
    if (m_Host == nullptr || m_Host->sceneLoadProgress == nullptr) {
        return 0.0f;
    }
    return m_Host->sceneLoadProgress(m_Host->user);
}

inline std::string Context::SceneLoadStatus() const {
    if (m_Host == nullptr || m_Host->sceneLoadStatus == nullptr) {
        return {};
    }
    const char* text = m_Host->sceneLoadStatus(m_Host->user);
    return text != nullptr ? std::string(text) : std::string();
}

inline void Context::DontDestroy(EntityId id) const {
    if (m_Host == nullptr || m_Host->dontDestroy == nullptr) {
        return;
    }
    m_Host->dontDestroy(m_Host->user, id);
}

inline bool Context::IsPersistent(EntityId id) const {
    if (m_Host == nullptr || m_Host->isPersistent == nullptr) {
        return false;
    }
    return m_Host->isPersistent(m_Host->user, id) != 0;
}

inline bool Context::LoadSceneAdditive(std::string_view id) const {
    if (m_Host == nullptr || m_Host->loadSceneAdditive == nullptr) {
        return false;
    }
    const std::string text = Arg(id);
    return m_Host->loadSceneAdditive(m_Host->user, text.c_str()) != 0;
}

inline bool Context::UnloadScene(std::string_view id) const {
    if (m_Host == nullptr || m_Host->unloadScene == nullptr) {
        return false;
    }
    const std::string text = Arg(id);
    return m_Host->unloadScene(m_Host->user, text.c_str()) != 0;
}

inline int Context::LoadedSceneCount() const {
    if (m_Host == nullptr || m_Host->loadedSceneCount == nullptr) {
        return 0;
    }
    return m_Host->loadedSceneCount(m_Host->user);
}

inline std::string Context::LoadedSceneAt(int index) const {
    if (m_Host == nullptr || m_Host->loadedSceneAt == nullptr) {
        return {};
    }
    const char* text = m_Host->loadedSceneAt(m_Host->user, index);
    return text != nullptr ? std::string(text) : std::string();
}

inline bool Context::IsSceneLoaded(std::string_view id) const {
    if (m_Host == nullptr || m_Host->isSceneLoaded == nullptr) {
        return false;
    }
    const std::string text = Arg(id);
    return m_Host->isSceneLoaded(m_Host->user, text.c_str()) != 0;
}

template <typename T>
inline bool Context::LoadDataAsset(std::string_view id, T& out) const {
    if (m_Host == nullptr || m_Host->loadDataAsset == nullptr || id.empty()) {
        return false;
    }
    const HykoDataAssetDesc* desc = detail::DataAssetDescFor<T>();
    if (desc == nullptr || desc->name == nullptr) {
        return false;
    }
    const std::string text = Arg(id);
    return m_Host->loadDataAsset(m_Host->user, text.c_str(), desc->name, &out, desc->fields, desc->fieldCount) != 0;
}

inline void Context::SetProgressBool(std::string_view key, bool value) const {
    if (m_Host == nullptr || m_Host->setProgressBool == nullptr) {
        return;
    }
    const std::string text = Arg(key);
    m_Host->setProgressBool(m_Host->user, text.c_str(), value ? 1 : 0);
}

inline void Context::SetProgressInt(std::string_view key, int value) const {
    if (m_Host == nullptr || m_Host->setProgressInt == nullptr) {
        return;
    }
    const std::string text = Arg(key);
    m_Host->setProgressInt(m_Host->user, text.c_str(), value);
}

inline void Context::SetProgressFloat(std::string_view key, float value) const {
    if (m_Host == nullptr || m_Host->setProgressFloat == nullptr) {
        return;
    }
    const std::string text = Arg(key);
    m_Host->setProgressFloat(m_Host->user, text.c_str(), value);
}

inline void Context::SetProgressVec2(std::string_view key, Vec2 value) const {
    if (m_Host == nullptr || m_Host->setProgressVec2 == nullptr) {
        return;
    }
    const std::string text = Arg(key);
    const HykoVec2 raw{value.x, value.y};
    m_Host->setProgressVec2(m_Host->user, text.c_str(), &raw);
}

inline void Context::SetProgressString(std::string_view key, std::string_view value) const {
    if (m_Host == nullptr || m_Host->setProgressString == nullptr) {
        return;
    }
    const std::string keyText = Arg(key);
    const std::string valueText = Arg(value);
    m_Host->setProgressString(m_Host->user, keyText.c_str(), valueText.c_str());
}

inline bool Context::ProgressBool(std::string_view key, bool fallback) const {
    if (m_Host == nullptr || m_Host->getProgressBool == nullptr) {
        return fallback;
    }
    const std::string text = Arg(key);
    return m_Host->getProgressBool(m_Host->user, text.c_str(), fallback ? 1 : 0) != 0;
}

inline int Context::ProgressInt(std::string_view key, int fallback) const {
    if (m_Host == nullptr || m_Host->getProgressInt == nullptr) {
        return fallback;
    }
    const std::string text = Arg(key);
    return m_Host->getProgressInt(m_Host->user, text.c_str(), fallback);
}

inline float Context::ProgressFloat(std::string_view key, float fallback) const {
    if (m_Host == nullptr || m_Host->getProgressFloat == nullptr) {
        return fallback;
    }
    const std::string text = Arg(key);
    return m_Host->getProgressFloat(m_Host->user, text.c_str(), fallback);
}

inline Vec2 Context::ProgressVec2(std::string_view key, Vec2 fallback) const {
    if (m_Host == nullptr || m_Host->getProgressVec2 == nullptr) {
        return fallback;
    }
    const std::string text = Arg(key);
    const HykoVec2 rawFallback{fallback.x, fallback.y};
    HykoVec2 out{};
    m_Host->getProgressVec2(m_Host->user, text.c_str(), &out, &rawFallback);
    return Vec2{out.x, out.y};
}

inline std::string Context::ProgressString(std::string_view key, std::string_view fallback) const {
    if (m_Host == nullptr || m_Host->getProgressString == nullptr) {
        return std::string(fallback);
    }
    const std::string keyText = Arg(key);
    const std::string fallbackText = Arg(fallback);
    const char* value = m_Host->getProgressString(m_Host->user, keyText.c_str(), fallbackText.c_str());
    return value != nullptr ? std::string(value) : std::string(fallback);
}

inline bool Context::SaveGame(std::string_view slot) const {
    if (m_Host == nullptr || m_Host->saveGame == nullptr) {
        return false;
    }
    const std::string text = Arg(slot);
    return m_Host->saveGame(m_Host->user, text.c_str()) != 0;
}

inline bool Context::LoadGame(std::string_view slot) const {
    if (m_Host == nullptr || m_Host->loadGame == nullptr) {
        return false;
    }
    const std::string text = Arg(slot);
    return m_Host->loadGame(m_Host->user, text.c_str()) != 0;
}

inline bool Context::SaveGameBinary(std::string_view slot) const {
    if (m_Host == nullptr || m_Host->saveGameBinary == nullptr) {
        return false;
    }
    const std::string text = Arg(slot);
    return m_Host->saveGameBinary(m_Host->user, text.c_str()) != 0;
}

inline bool Context::LoadGameBinary(std::string_view slot) const {
    if (m_Host == nullptr || m_Host->loadGameBinary == nullptr) {
        return false;
    }
    const std::string text = Arg(slot);
    return m_Host->loadGameBinary(m_Host->user, text.c_str()) != 0;
}

inline std::vector<Vec2> Context::FindPath2D(Vec2 start, Vec2 goal, bool allowDiagonal) const {
    std::vector<Vec2> path;
    if (m_Host == nullptr || m_Host->findPath2D == nullptr) {
        return path;
    }
    HykoVec2 rawStart{start.x, start.y};
    HykoVec2 rawGoal{goal.x, goal.y};
    HykoVec2 buffer[256];
    const int count = m_Host->findPath2D(
        m_Host->user,
        &rawStart,
        &rawGoal,
        allowDiagonal ? 1 : 0,
        buffer,
        256);
    if (count <= 0) {
        return path;
    }
    path.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        path.push_back(Vec2{buffer[i].x, buffer[i].y});
    }
    return path;
}

inline bool Context::SetNavDestination2D(Vec2 goal, EntityId id) const {
    if (m_Host == nullptr || m_Host->setNavDestination2D == nullptr) {
        return false;
    }
    const EntityId target = id == kNullEntity ? m_Entity : id;
    HykoVec2 raw{goal.x, goal.y};
    return m_Host->setNavDestination2D(m_Host->user, target, &raw) != 0;
}

inline void Context::ClearNavDestination2D(EntityId id) const {
    if (m_Host == nullptr || m_Host->clearNavDestination2D == nullptr) {
        return;
    }
    const EntityId target = id == kNullEntity ? m_Entity : id;
    m_Host->clearNavDestination2D(m_Host->user, target);
}

inline bool Context::NavAgentHasPath2D(EntityId id) const {
    if (m_Host == nullptr || m_Host->navAgentHasPath2D == nullptr) {
        return false;
    }
    const EntityId target = id == kNullEntity ? m_Entity : id;
    return m_Host->navAgentHasPath2D(m_Host->user, target) != 0;
}

inline std::vector<Vec3> Context::FindPath3D(Vec3 start, Vec3 goal) const {
    std::vector<Vec3> path;
    if (m_Host == nullptr || m_Host->findPath3D == nullptr) {
        return path;
    }
    HykoVec3 rawStart{start.x, start.y, start.z};
    HykoVec3 rawGoal{goal.x, goal.y, goal.z};
    HykoVec3 buffer[256];
    const int count = m_Host->findPath3D(m_Host->user, &rawStart, &rawGoal, buffer, 256);
    if (count <= 0) {
        return path;
    }
    path.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        path.push_back(Vec3{buffer[i].x, buffer[i].y, buffer[i].z});
    }
    return path;
}

inline bool Context::SetNavDestination3D(Vec3 goal, EntityId id) const {
    if (m_Host == nullptr || m_Host->setNavDestination3D == nullptr) {
        return false;
    }
    const EntityId target = id == kNullEntity ? m_Entity : id;
    HykoVec3 raw{goal.x, goal.y, goal.z};
    return m_Host->setNavDestination3D(m_Host->user, target, &raw) != 0;
}

inline void Context::ClearNavDestination3D(EntityId id) const {
    if (m_Host == nullptr || m_Host->clearNavDestination3D == nullptr) {
        return;
    }
    const EntityId target = id == kNullEntity ? m_Entity : id;
    m_Host->clearNavDestination3D(m_Host->user, target);
}

inline bool Context::NavAgentHasPath3D(EntityId id) const {
    if (m_Host == nullptr || m_Host->navAgentHasPath3D == nullptr) {
        return false;
    }
    const EntityId target = id == kNullEntity ? m_Entity : id;
    return m_Host->navAgentHasPath3D(m_Host->user, target) != 0;
}

inline bool Context::BakeNavMesh3D() const {
    if (m_Host == nullptr || m_Host->bakeNavMesh3D == nullptr) {
        return false;
    }
    return m_Host->bakeNavMesh3D(m_Host->user) != 0;
}

inline void Context::PlaySound(std::string_view path, float volume) const {
    if (m_Host == nullptr || m_Host->playSound == nullptr) {
        return;
    }
    const std::string text = Arg(path);
    m_Host->playSound(m_Host->user, text.c_str(), volume);
}

inline VoiceHandle Context::PlayMusic(std::string_view path, float volume, bool loop) const {
    if (m_Host == nullptr || m_Host->playMusic == nullptr) {
        return {};
    }
    const std::string text = Arg(path);
    return VoiceHandle::Unpack(m_Host->playMusic(m_Host->user, text.c_str(), volume, loop ? 1 : 0));
}

inline VoiceHandle Context::CrossfadeMusic(std::string_view path, float seconds, float volume) const {
    if (m_Host == nullptr || m_Host->crossfadeMusic == nullptr) {
        return {};
    }
    const std::string text = Arg(path);
    return VoiceHandle::Unpack(m_Host->crossfadeMusic(m_Host->user, text.c_str(), seconds, volume));
}

inline void Context::FadeOut(VoiceHandle voice, float seconds) const {
    if (m_Host != nullptr && m_Host->fadeOutVoice != nullptr) {
        m_Host->fadeOutVoice(m_Host->user, voice.Pack(), seconds);
    }
}

inline void Context::StopVoice(VoiceHandle voice) const {
    if (m_Host != nullptr && m_Host->stopVoice != nullptr) {
        m_Host->stopVoice(m_Host->user, voice.Pack());
    }
}

inline void Context::PauseVoice(VoiceHandle voice) const {
    if (m_Host != nullptr && m_Host->pauseVoice != nullptr) {
        m_Host->pauseVoice(m_Host->user, voice.Pack());
    }
}

inline void Context::ResumeVoice(VoiceHandle voice) const {
    if (m_Host != nullptr && m_Host->resumeVoice != nullptr) {
        m_Host->resumeVoice(m_Host->user, voice.Pack());
    }
}

inline void Context::SetVoiceVolume(VoiceHandle voice, float volume) const {
    if (m_Host != nullptr && m_Host->setVoiceVolume != nullptr) {
        m_Host->setVoiceVolume(m_Host->user, voice.Pack(), volume);
    }
}

inline void Context::SetVoicePitch(VoiceHandle voice, float pitch) const {
    if (m_Host != nullptr && m_Host->setVoicePitch != nullptr) {
        m_Host->setVoicePitch(m_Host->user, voice.Pack(), pitch);
    }
}

inline void Context::SetVoicePan(VoiceHandle voice, float pan) const {
    if (m_Host != nullptr && m_Host->setVoicePan != nullptr) {
        m_Host->setVoicePan(m_Host->user, voice.Pack(), pan);
    }
}

inline void Context::SetVoiceLooping(VoiceHandle voice, bool loop) const {
    if (m_Host != nullptr && m_Host->setVoiceLooping != nullptr) {
        m_Host->setVoiceLooping(m_Host->user, voice.Pack(), loop ? 1 : 0);
    }
}

inline void Context::SetAudioBusVolume(AudioBus bus, float volume) const {
    if (m_Host != nullptr && m_Host->setAudioBusVolume != nullptr) {
        m_Host->setAudioBusVolume(m_Host->user, static_cast<int>(bus), volume);
    }
}

inline float Context::AudioBusVolume(AudioBus bus) const {
    if (m_Host == nullptr || m_Host->audioBusVolume == nullptr) {
        return 1.0f;
    }
    return m_Host->audioBusVolume(m_Host->user, static_cast<int>(bus));
}

inline void Context::SetAudioBusMuted(AudioBus bus, bool muted) const {
    if (m_Host != nullptr && m_Host->setAudioBusMuted != nullptr) {
        m_Host->setAudioBusMuted(m_Host->user, static_cast<int>(bus), muted ? 1 : 0);
    }
}

inline bool Context::AudioBusMuted(AudioBus bus) const {
    if (m_Host == nullptr || m_Host->audioBusMuted == nullptr) {
        return false;
    }
    return m_Host->audioBusMuted(m_Host->user, static_cast<int>(bus)) != 0;
}

inline bool Context::SaveAudioSettings() const {
    if (m_Host == nullptr || m_Host->saveAudioSettings == nullptr) {
        return false;
    }
    return m_Host->saveAudioSettings(m_Host->user) != 0;
}

inline bool Context::LoadAudioSettings() const {
    if (m_Host == nullptr || m_Host->loadAudioSettings == nullptr) {
        return false;
    }
    return m_Host->loadAudioSettings(m_Host->user) != 0;
}

inline void Context::SetBool(EntityId id, std::string_view name, bool value) const {
    if (m_Host == nullptr || m_Host->setBool == nullptr) {
        return;
    }
    const std::string text = Arg(name);
    m_Host->setBool(m_Host->user, id, text.c_str(), value ? 1 : 0);
}

inline void Context::SetFloat(EntityId id, std::string_view name, float value) const {
    if (m_Host == nullptr || m_Host->setFloat == nullptr) {
        return;
    }
    const std::string text = Arg(name);
    m_Host->setFloat(m_Host->user, id, text.c_str(), value);
}

inline void Context::SetTrigger(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->setTrigger == nullptr) {
        return;
    }
    const std::string text = Arg(name);
    m_Host->setTrigger(m_Host->user, id, text.c_str());
}

inline bool Context::GetBool(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->getBool == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->getBool(m_Host->user, id, text.c_str()) != 0;
}

inline float Context::GetFloat(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->getFloat == nullptr) {
        return 0.0f;
    }
    const std::string text = Arg(name);
    return m_Host->getFloat(m_Host->user, id, text.c_str());
}

inline std::string Context::AnimatorState(EntityId id) const {
    if (m_Host == nullptr || m_Host->animatorState == nullptr) {
        return {};
    }
    const char* value = m_Host->animatorState(m_Host->user, id);
    return value != nullptr ? std::string(value) : std::string();
}

inline void Context::SetApplyRootMotion(EntityId id, bool enabled) const {
    if (m_Host == nullptr || m_Host->setApplyRootMotion == nullptr) {
        return;
    }
    m_Host->setApplyRootMotion(m_Host->user, id, enabled ? 1 : 0);
}

inline bool Context::GetApplyRootMotion(EntityId id) const {
    if (m_Host == nullptr || m_Host->getApplyRootMotion == nullptr) {
        return false;
    }
    return m_Host->getApplyRootMotion(m_Host->user, id) != 0;
}

inline Vec3 Context::RootMotionDelta(EntityId id) const {
    HykoVec3 out{0.0f, 0.0f, 0.0f};
    if (m_Host != nullptr && m_Host->rootMotionDelta != nullptr) {
        m_Host->rootMotionDelta(m_Host->user, id, &out);
    }
    return Vec3{out.x, out.y, out.z};
}

inline Quat Context::RootMotionRotation(EntityId id) const {
    HykoQuat out{1.0f, 0.0f, 0.0f, 0.0f};
    if (m_Host != nullptr && m_Host->rootMotionRotation != nullptr) {
        m_Host->rootMotionRotation(m_Host->user, id, &out);
    }
    return Quat{out.w, out.x, out.y, out.z};
}

inline void Context::SetTwoBoneIkTarget(EntityId id, EntityId targetEntity, Vec3 targetPosition, float weight) const {
    if (m_Host == nullptr || m_Host->setTwoBoneIkTarget == nullptr) {
        return;
    }
    const HykoVec3 position{targetPosition.x, targetPosition.y, targetPosition.z};
    m_Host->setTwoBoneIkTarget(m_Host->user, id, targetEntity, &position, weight);
}

inline void Context::SetLookAtIkTarget(EntityId id, EntityId targetEntity, Vec3 targetPosition, float weight) const {
    if (m_Host == nullptr || m_Host->setLookAtIkTarget == nullptr) {
        return;
    }
    const HykoVec3 position{targetPosition.x, targetPosition.y, targetPosition.z};
    m_Host->setLookAtIkTarget(m_Host->user, id, targetEntity, &position, weight);
}

inline void Context::SetVelocity(EntityId id, Vec2 velocity) const {
    if (m_Host == nullptr || m_Host->setVelocity == nullptr) {
        return;
    }
    const HykoVec2 raw{velocity.x, velocity.y};
    m_Host->setVelocity(m_Host->user, id, &raw);
}

inline Vec2 Context::Velocity(EntityId id) const {
    Vec2 value;
    if (m_Host == nullptr || m_Host->getVelocity == nullptr) {
        return value;
    }
    HykoVec2 raw;
    if (m_Host->getVelocity(m_Host->user, id, &raw) != 0) {
        value.x = raw.x;
        value.y = raw.y;
    }
    return value;
}

inline RayHit Context::Raycast(Vec2 origin, Vec2 translation, std::uint64_t maskBits) const {
    return Physics2D().Raycast(origin, translation, maskBits);
}

inline bool Context::UiClicked(EntityId id) const {
    if (m_Host == nullptr || m_Host->uiClicked == nullptr) {
        return false;
    }
    return m_Host->uiClicked(m_Host->user, id) != 0;
}

inline void Context::SetUiText(EntityId id, std::string_view text) const {
    if (m_Host == nullptr || m_Host->setUiText == nullptr) {
        return;
    }
    const std::string copy = Arg(text);
    m_Host->setUiText(m_Host->user, id, copy.c_str());
}

inline void Context::SetText(EntityId id, std::string_view text) const {
    if (m_Host == nullptr || m_Host->setText == nullptr) {
        return;
    }
    const std::string copy = Arg(text);
    m_Host->setText(m_Host->user, id, copy.c_str());
}

inline std::string Context::Text(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->getText : nullptr, id);
}

inline void Context::SetUiValue(EntityId id, float value) const {
    if (m_Host != nullptr && m_Host->setUiValue != nullptr) {
        m_Host->setUiValue(m_Host->user, id, value);
    }
}

inline std::string Context::UiText(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->getUiText : nullptr, id);
}

inline float Context::UiValue(EntityId id) const {
    if (m_Host == nullptr || m_Host->getUiValue == nullptr) {
        return 0.0f;
    }
    return m_Host->getUiValue(m_Host->user, id);
}

inline bool Context::UiHovered(EntityId id) const {
    if (m_Host == nullptr || m_Host->uiHovered == nullptr) {
        return false;
    }
    return m_Host->uiHovered(m_Host->user, id) != 0;
}

inline bool Context::UiFocused(EntityId id) const {
    if (m_Host == nullptr || m_Host->uiFocused == nullptr) {
        return false;
    }
    return m_Host->uiFocused(m_Host->user, id) != 0;
}

inline void Context::SetUiColor(EntityId id, Color color) const {
    if (m_Host == nullptr || m_Host->setUiColor == nullptr) {
        return;
    }
    const HykoColor raw{color.r, color.g, color.b, color.a};
    m_Host->setUiColor(m_Host->user, id, &raw);
}

inline void Context::SetUiFill(EntityId id, Color color) const {
    if (m_Host == nullptr || m_Host->setUiFill == nullptr) {
        return;
    }
    const HykoColor raw{color.r, color.g, color.b, color.a};
    m_Host->setUiFill(m_Host->user, id, &raw);
}

inline void Context::SetUiVisible(EntityId id, bool visible) const {
    if (m_Host == nullptr || m_Host->setUiVisible == nullptr) {
        return;
    }
    m_Host->setUiVisible(m_Host->user, id, visible ? 1 : 0);
}

inline bool Context::UiVisible(EntityId id) const {
    if (m_Host == nullptr || m_Host->uiVisible == nullptr) {
        return false;
    }
    return m_Host->uiVisible(m_Host->user, id) != 0;
}

inline bool Context::UiChecked(EntityId id) const {
    if (m_Host == nullptr || m_Host->uiChecked == nullptr) {
        return false;
    }
    return m_Host->uiChecked(m_Host->user, id) != 0;
}

inline void Context::SetUiChecked(EntityId id, bool checked) const {
    if (m_Host != nullptr && m_Host->setUiChecked != nullptr) {
        m_Host->setUiChecked(m_Host->user, id, checked ? 1 : 0);
    }
}

inline void Context::SetUiDisabled(EntityId id, bool disabled) const {
    if (m_Host != nullptr && m_Host->setUiDisabled != nullptr) {
        m_Host->setUiDisabled(m_Host->user, id, disabled ? 1 : 0);
    }
}

inline bool Context::UiDisabled(EntityId id) const {
    if (m_Host == nullptr || m_Host->uiDisabled == nullptr) {
        return false;
    }
    return m_Host->uiDisabled(m_Host->user, id) != 0;
}

inline Vec2 Context::UiScroll(EntityId id) const {
    Vec2 value;
    if (m_Host == nullptr || m_Host->getUiScroll == nullptr) {
        return value;
    }
    HykoVec2 raw{};
    m_Host->getUiScroll(m_Host->user, id, &raw);
    value.x = raw.x;
    value.y = raw.y;
    return value;
}

inline void Context::SetUiScroll(EntityId id, Vec2 scroll) const {
    if (m_Host != nullptr && m_Host->setUiScroll != nullptr) {
        const HykoVec2 raw{scroll.x, scroll.y};
        m_Host->setUiScroll(m_Host->user, id, &raw);
    }
}

inline void Context::SetUiTextColor(EntityId id, Color color) const {
    if (m_Host == nullptr || m_Host->setUiTextColor == nullptr) {
        return;
    }
    const HykoColor raw{color.r, color.g, color.b, color.a};
    m_Host->setUiTextColor(m_Host->user, id, &raw);
}

inline float Context::Time() const {
    if (m_Host == nullptr || m_Host->time == nullptr) {
        return 0.0f;
    }
    return m_Host->time(m_Host->user);
}

inline float Context::DeltaTime() const {
    if (m_Host == nullptr || m_Host->deltaTime == nullptr) {
        return 0.0f;
    }
    return m_Host->deltaTime(m_Host->user);
}

inline float Context::UnscaledDeltaTime() const {
    if (m_Host == nullptr || m_Host->unscaledDeltaTime == nullptr) {
        return 0.0f;
    }
    return m_Host->unscaledDeltaTime(m_Host->user);
}

inline float Context::TimeScale() const {
    if (m_Host == nullptr || m_Host->timeScale == nullptr) {
        return 1.0f;
    }
    return m_Host->timeScale(m_Host->user);
}

inline void Context::SetTimeScale(float scale) const {
    if (m_Host != nullptr && m_Host->setTimeScale != nullptr) {
        m_Host->setTimeScale(m_Host->user, scale);
    }
}

inline void Context::SetDisplayMode(DisplayMode mode) const {
    if (m_Host != nullptr && m_Host->setDisplayMode != nullptr) {
        m_Host->setDisplayMode(m_Host->user, static_cast<int>(mode));
    }
}

inline DisplayMode Context::GetDisplayMode() const {
    if (m_Host == nullptr || m_Host->displayMode == nullptr) {
        return DisplayMode::Windowed;
    }
    const int mode = m_Host->displayMode(m_Host->user);
    if (mode == static_cast<int>(DisplayMode::Fullscreen)) {
        return DisplayMode::Fullscreen;
    }
    if (mode == static_cast<int>(DisplayMode::Borderless)) {
        return DisplayMode::Borderless;
    }
    return DisplayMode::Windowed;
}

inline void Context::SetResolution(int width, int height) const {
    if (m_Host != nullptr && m_Host->setResolution != nullptr) {
        m_Host->setResolution(m_Host->user, width, height);
    }
}

inline int Context::WindowWidth() const {
    if (m_Host == nullptr || m_Host->windowWidth == nullptr) {
        return 0;
    }
    return m_Host->windowWidth(m_Host->user);
}

inline int Context::WindowHeight() const {
    if (m_Host == nullptr || m_Host->windowHeight == nullptr) {
        return 0;
    }
    return m_Host->windowHeight(m_Host->user);
}

inline bool Context::SetWindowIcon(std::string_view path) const {
    if (m_Host == nullptr || m_Host->setWindowIcon == nullptr) {
        return false;
    }
    const std::string text(path);
    return m_Host->setWindowIcon(m_Host->user, text.c_str()) != 0;
}

inline void Context::SetCursorVisible(bool visible) const {
    if (m_Host != nullptr && m_Host->setCursorVisible != nullptr) {
        m_Host->setCursorVisible(m_Host->user, visible ? 1 : 0);
    }
}

inline bool Context::CursorVisible() const {
    if (m_Host == nullptr || m_Host->cursorVisible == nullptr) {
        return true;
    }
    return m_Host->cursorVisible(m_Host->user) != 0;
}

inline void Context::SetCursorLocked(bool locked) const {
    if (m_Host != nullptr && m_Host->setCursorLocked != nullptr) {
        m_Host->setCursorLocked(m_Host->user, locked ? 1 : 0);
    }
}

inline bool Context::CursorLocked() const {
    if (m_Host == nullptr || m_Host->cursorLocked == nullptr) {
        return false;
    }
    return m_Host->cursorLocked(m_Host->user) != 0;
}

inline void Context::FadeOut(float seconds, Vec3 color) const {
    if (m_Host != nullptr && m_Host->fadeOut != nullptr) {
        const HykoVec3 raw{color.x, color.y, color.z};
        m_Host->fadeOut(m_Host->user, seconds, &raw);
    }
}

inline void Context::FadeIn(float seconds, Vec3 color) const {
    if (m_Host != nullptr && m_Host->fadeIn != nullptr) {
        const HykoVec3 raw{color.x, color.y, color.z};
        m_Host->fadeIn(m_Host->user, seconds, &raw);
    }
}

inline void Context::WipeOut(float seconds, Vec2 direction, Vec3 color) const {
    if (m_Host != nullptr && m_Host->wipeOut != nullptr) {
        const HykoVec2 rawDirection{direction.x, direction.y};
        const HykoVec3 rawColor{color.x, color.y, color.z};
        m_Host->wipeOut(m_Host->user, seconds, &rawDirection, &rawColor);
    }
}

inline void Context::WipeIn(float seconds, Vec2 direction, Vec3 color) const {
    if (m_Host != nullptr && m_Host->wipeIn != nullptr) {
        const HykoVec2 rawDirection{direction.x, direction.y};
        const HykoVec3 rawColor{color.x, color.y, color.z};
        m_Host->wipeIn(m_Host->user, seconds, &rawDirection, &rawColor);
    }
}

inline bool Context::Exists(EntityId id) const {
    if (m_Host == nullptr || m_Host->entityExists == nullptr) {
        return false;
    }
    return m_Host->entityExists(m_Host->user, id) != 0;
}

inline void Context::SetActive(EntityId id, bool active) const {
    if (m_Host != nullptr && m_Host->setActive != nullptr) {
        m_Host->setActive(m_Host->user, id, active ? 1 : 0);
    }
}

inline bool Context::IsActiveSelf(EntityId id) const {
    if (m_Host == nullptr || m_Host->isActiveSelf == nullptr) {
        return false;
    }
    return m_Host->isActiveSelf(m_Host->user, id) != 0;
}

inline bool Context::IsActive(EntityId id) const {
    if (m_Host == nullptr || m_Host->isActive == nullptr) {
        return false;
    }
    return m_Host->isActive(m_Host->user, id) != 0;
}

inline std::string Context::Tag(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->entityTag : nullptr, id);
}

inline void Context::SetTag(EntityId id, std::string_view tag) const {
    if (m_Host == nullptr || m_Host->setEntityTag == nullptr) {
        return;
    }
    const std::string text = Arg(tag);
    m_Host->setEntityTag(m_Host->user, id, text.c_str());
}

inline bool Context::HasTag(EntityId id, std::string_view tag) const {
    if (m_Host == nullptr || m_Host->hasTag == nullptr) {
        return false;
    }
    const std::string text = Arg(tag);
    return m_Host->hasTag(m_Host->user, id, text.c_str()) != 0;
}

inline std::vector<EntityId> Context::FindByTag(std::string_view tag) const {
    std::vector<EntityId> result;
    if (m_Host == nullptr || m_Host->findByTagCount == nullptr || m_Host->findByTagAt == nullptr) {
        return result;
    }
    const std::string text = Arg(tag);
    const int count = m_Host->findByTagCount(m_Host->user, text.c_str());
    result.reserve(static_cast<std::size_t>(count > 0 ? count : 0));
    for (int index = 0; index < count; ++index) {
        const EntityId found = m_Host->findByTagAt(m_Host->user, text.c_str(), index);
        if (found != kNullEntity) {
            result.push_back(found);
        }
    }
    return result;
}

inline EntityId Context::Parent(EntityId id) const {
    if (m_Host == nullptr || m_Host->getParent == nullptr) {
        return kNullEntity;
    }
    return m_Host->getParent(m_Host->user, id);
}

inline bool Context::SetParent(EntityId id, EntityId parent) const {
    if (m_Host == nullptr || m_Host->setParent == nullptr) {
        return false;
    }
    return m_Host->setParent(m_Host->user, id, parent) != 0;
}

inline int Context::ChildCount(EntityId id) const {
    if (m_Host == nullptr || m_Host->childCount == nullptr) {
        return 0;
    }
    return m_Host->childCount(m_Host->user, id);
}

inline EntityId Context::ChildAt(EntityId id, int index) const {
    if (m_Host == nullptr || m_Host->childAt == nullptr) {
        return kNullEntity;
    }
    return m_Host->childAt(m_Host->user, id, index);
}

inline std::vector<EntityId> Context::Children(EntityId id) const {
    std::vector<EntityId> result;
    const int count = ChildCount(id);
    result.reserve(static_cast<std::size_t>(count > 0 ? count : 0));
    for (int index = 0; index < count; ++index) {
        const EntityId child = ChildAt(id, index);
        if (child != kNullEntity) {
            result.push_back(child);
        }
    }
    return result;
}

inline std::vector<EntityId> Context::FindAll(std::string_view name) const {
    std::vector<EntityId> result;
    if (m_Host == nullptr || m_Host->findEntitiesCount == nullptr || m_Host->findEntitiesAt == nullptr) {
        return result;
    }
    const std::string text = Arg(name);
    const int count = m_Host->findEntitiesCount(m_Host->user, text.c_str());
    result.reserve(static_cast<std::size_t>(count > 0 ? count : 0));
    for (int index = 0; index < count; ++index) {
        const EntityId found = m_Host->findEntitiesAt(m_Host->user, text.c_str(), index);
        if (found != kNullEntity) {
            result.push_back(found);
        }
    }
    return result;
}

inline float Context::WorldRotation(EntityId id) const {
    if (m_Host == nullptr || m_Host->getWorldRotation == nullptr) {
        return 0.0f;
    }
    float radians = 0.0f;
    if (m_Host->getWorldRotation(m_Host->user, id, &radians) == 0) {
        return 0.0f;
    }
    return radians;
}

inline Vec2 Context::WorldScale(EntityId id) const {
    Vec2 value{1.0f, 1.0f};
    if (m_Host == nullptr || m_Host->getWorldScale == nullptr) {
        return value;
    }
    HykoVec2 raw;
    if (m_Host->getWorldScale(m_Host->user, id, &raw) != 0) {
        value.x = raw.x;
        value.y = raw.y;
    }
    return value;
}

inline void Context::Translate(EntityId id, Vec2 delta) const {
    SetPosition(id, Position(id) + delta);
}

inline bool Context::HasComponent(EntityId id, ComponentKind kind) const {
    if (m_Host == nullptr || m_Host->hasComponent == nullptr) {
        return false;
    }
    return m_Host->hasComponent(m_Host->user, id, static_cast<int>(kind)) != 0;
}

inline bool Context::AddComponent(EntityId id, ComponentKind kind) const {
    if (m_Host == nullptr || m_Host->addComponent == nullptr) {
        return false;
    }
    return m_Host->addComponent(m_Host->user, id, static_cast<int>(kind)) != 0;
}

inline bool Context::RemoveComponent(EntityId id, ComponentKind kind) const {
    if (m_Host == nullptr || m_Host->removeComponent == nullptr) {
        return false;
    }
    return m_Host->removeComponent(m_Host->user, id, static_cast<int>(kind)) != 0;
}

inline bool Context::HasBehavior(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->hasBehavior == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->hasBehavior(m_Host->user, id, text.c_str()) != 0;
}

inline bool Context::AddBehavior(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->addBehavior == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->addBehavior(m_Host->user, id, text.c_str()) != 0;
}

inline bool Context::RemoveBehavior(EntityId id, std::string_view name) const {
    if (m_Host == nullptr || m_Host->removeBehavior == nullptr) {
        return false;
    }
    const std::string text = Arg(name);
    return m_Host->removeBehavior(m_Host->user, id, text.c_str()) != 0;
}

inline Color Context::SpriteTint(EntityId id) const {
    Color value;
    if (m_Host == nullptr || m_Host->getSpriteTint == nullptr) {
        return value;
    }
    HykoColor raw;
    if (m_Host->getSpriteTint(m_Host->user, id, &raw) != 0) {
        value = Color{raw.r, raw.g, raw.b, raw.a};
    }
    return value;
}

inline void Context::SetSpriteTint(EntityId id, Color color) const {
    if (m_Host == nullptr || m_Host->setSpriteTint == nullptr) {
        return;
    }
    const HykoColor raw{color.r, color.g, color.b, color.a};
    m_Host->setSpriteTint(m_Host->user, id, &raw);
}

inline int Context::SpriteFrame(EntityId id) const {
    if (m_Host == nullptr || m_Host->getSpriteFrame == nullptr) {
        return 0;
    }
    return m_Host->getSpriteFrame(m_Host->user, id);
}

inline void Context::SetSpriteFrame(EntityId id, int frame) const {
    if (m_Host != nullptr && m_Host->setSpriteFrame != nullptr) {
        m_Host->setSpriteFrame(m_Host->user, id, frame);
    }
}

inline std::string Context::SpriteAnimation(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->getSpriteAnimation : nullptr, id);
}

inline void Context::SetSpriteAnimation(EntityId id, std::string_view clip) const {
    if (m_Host == nullptr || m_Host->setSpriteAnimation == nullptr) {
        return;
    }
    const std::string text = Arg(clip);
    m_Host->setSpriteAnimation(m_Host->user, id, text.c_str());
}

inline bool Context::SpriteFlipX(EntityId id) const {
    return m_Host != nullptr && m_Host->getSpriteFlipX != nullptr && m_Host->getSpriteFlipX(m_Host->user, id) != 0;
}

inline void Context::SetSpriteFlipX(EntityId id, bool flip) const {
    if (m_Host != nullptr && m_Host->setSpriteFlipX != nullptr) {
        m_Host->setSpriteFlipX(m_Host->user, id, flip ? 1 : 0);
    }
}

inline bool Context::SpriteFlipY(EntityId id) const {
    return m_Host != nullptr && m_Host->getSpriteFlipY != nullptr && m_Host->getSpriteFlipY(m_Host->user, id) != 0;
}

inline void Context::SetSpriteFlipY(EntityId id, bool flip) const {
    if (m_Host != nullptr && m_Host->setSpriteFlipY != nullptr) {
        m_Host->setSpriteFlipY(m_Host->user, id, flip ? 1 : 0);
    }
}

inline std::string Context::SortingLayer(EntityId id) const {
    return Text(m_Host != nullptr ? m_Host->getSortingLayer : nullptr, id);
}

inline void Context::SetSortingLayer(EntityId id, std::string_view layer) const {
    if (m_Host == nullptr || m_Host->setSortingLayer == nullptr) {
        return;
    }
    const std::string text = Arg(layer);
    m_Host->setSortingLayer(m_Host->user, id, text.c_str());
}

inline int Context::OrderInLayer(EntityId id) const {
    if (m_Host == nullptr || m_Host->getOrderInLayer == nullptr) {
        return 0;
    }
    return m_Host->getOrderInLayer(m_Host->user, id);
}

inline void Context::SetOrderInLayer(EntityId id, int order) const {
    if (m_Host != nullptr && m_Host->setOrderInLayer != nullptr) {
        m_Host->setOrderInLayer(m_Host->user, id, order);
    }
}

inline void Context::ApplyForce(EntityId id, Vec2 force) const {
    if (m_Host == nullptr || m_Host->applyForce == nullptr) {
        return;
    }
    const HykoVec2 raw{force.x, force.y};
    m_Host->applyForce(m_Host->user, id, &raw);
}

inline void Context::ApplyImpulse(EntityId id, Vec2 impulse) const {
    if (m_Host == nullptr || m_Host->applyImpulse == nullptr) {
        return;
    }
    const HykoVec2 raw{impulse.x, impulse.y};
    m_Host->applyImpulse(m_Host->user, id, &raw);
}

inline float Context::GravityScale(EntityId id) const {
    if (m_Host == nullptr || m_Host->getGravityScale == nullptr) {
        return 0.0f;
    }
    return m_Host->getGravityScale(m_Host->user, id);
}

inline void Context::SetGravityScale(EntityId id, float scale) const {
    if (m_Host != nullptr && m_Host->setGravityScale != nullptr) {
        m_Host->setGravityScale(m_Host->user, id, scale);
    }
}

inline float Context::AngularVelocity(EntityId id) const {
    if (m_Host == nullptr || m_Host->getAngularVelocity == nullptr) {
        return 0.0f;
    }
    return m_Host->getAngularVelocity(m_Host->user, id);
}

inline void Context::SetAngularVelocity(EntityId id, float radiansPerSecond) const {
    if (m_Host != nullptr && m_Host->setAngularVelocity != nullptr) {
        m_Host->setAngularVelocity(m_Host->user, id, radiansPerSecond);
    }
}

inline EntityId Context::PrimaryCamera() const {
    if (m_Host == nullptr || m_Host->primaryCamera == nullptr) {
        return kNullEntity;
    }
    return m_Host->primaryCamera(m_Host->user);
}

inline void Context::SetPrimaryCamera(EntityId id) const {
    if (m_Host != nullptr && m_Host->setPrimaryCamera != nullptr) {
        m_Host->setPrimaryCamera(m_Host->user, id);
    }
}

inline float Context::CameraSize(EntityId id) const {
    if (m_Host == nullptr || m_Host->getCameraSize == nullptr) {
        return 0.0f;
    }
    return m_Host->getCameraSize(m_Host->user, id);
}

inline void Context::SetCameraSize(EntityId id, float size) const {
    if (m_Host != nullptr && m_Host->setCameraSize != nullptr) {
        m_Host->setCameraSize(m_Host->user, id, size);
    }
}

inline int Context::TileAt(EntityId id, int x, int y) const {
    if (m_Host == nullptr || m_Host->tileAt == nullptr) {
        return -1;
    }
    return m_Host->tileAt(m_Host->user, id, x, y);
}

inline void Context::SetTile(EntityId id, int x, int y, int frame) const {
    if (m_Host != nullptr && m_Host->setTile != nullptr) {
        m_Host->setTile(m_Host->user, id, x, y, frame);
    }
}

inline float Context::ParticleRate(EntityId id) const {
    if (m_Host == nullptr || m_Host->getParticleRate == nullptr) {
        return 0.0f;
    }
    return m_Host->getParticleRate(m_Host->user, id);
}

inline void Context::SetParticleRate(EntityId id, float rate) const {
    if (m_Host != nullptr && m_Host->setParticleRate != nullptr) {
        m_Host->setParticleRate(m_Host->user, id, rate);
    }
}

inline int Context::ParticleCount(EntityId id) const {
    if (m_Host == nullptr || m_Host->particleCount == nullptr) {
        return 0;
    }
    return m_Host->particleCount(m_Host->user, id);
}

inline void Context::SetParticleColors(EntityId id, Color start, Color end) const {
    if (m_Host == nullptr || m_Host->setParticleColors == nullptr) {
        return;
    }
    const HykoColor s{start.r, start.g, start.b, start.a};
    const HykoColor e{end.r, end.g, end.b, end.a};
    m_Host->setParticleColors(m_Host->user, id, &s, &e);
}

inline void Context::PlayParticles(EntityId id) const {
    if (m_Host != nullptr && m_Host->playParticles != nullptr) {
        m_Host->playParticles(m_Host->user, id);
    }
}

inline void Context::StopParticles(EntityId id) const {
    if (m_Host != nullptr && m_Host->stopParticles != nullptr) {
        m_Host->stopParticles(m_Host->user, id);
    }
}

inline void Context::BurstParticles(EntityId id, int count) const {
    if (m_Host != nullptr && m_Host->burstParticles != nullptr) {
        m_Host->burstParticles(m_Host->user, id, count);
    }
}

inline void Context::DebugLine(Vec3 start, Vec3 end, Color color, float duration) const {
    if (m_Host == nullptr || m_Host->debugLine == nullptr) {
        return;
    }
    const HykoVec3 a{start.x, start.y, start.z};
    const HykoVec3 b{end.x, end.y, end.z};
    const HykoColor tint{color.r, color.g, color.b, color.a};
    m_Host->debugLine(m_Host->user, &a, &b, &tint, duration);
}

inline void Context::DebugLine(Vec2 start, Vec2 end, Color color, float duration) const {
    DebugLine(Vec3{start.x, start.y, 0.0f}, Vec3{end.x, end.y, 0.0f}, color, duration);
}

inline void Context::DebugRect(Vec2 center, Vec2 halfExtents, float rotationRadians, Color color, float duration) const {
    if (m_Host == nullptr || m_Host->debugRect == nullptr) {
        return;
    }
    const HykoVec2 origin{center.x, center.y};
    const HykoVec2 extents{halfExtents.x, halfExtents.y};
    const HykoColor tint{color.r, color.g, color.b, color.a};
    m_Host->debugRect(m_Host->user, &origin, &extents, rotationRadians, &tint, duration);
}

inline void Context::DebugCircle(Vec3 center, float radius, Color color, float duration) const {
    if (m_Host == nullptr || m_Host->debugCircle == nullptr) {
        return;
    }
    const HykoVec3 origin{center.x, center.y, center.z};
    const HykoColor tint{color.r, color.g, color.b, color.a};
    m_Host->debugCircle(m_Host->user, &origin, radius, &tint, duration);
}

inline void Context::DebugCircle(Vec2 center, float radius, Color color, float duration) const {
    DebugCircle(Vec3{center.x, center.y, 0.0f}, radius, color, duration);
}

inline void Context::DebugBox(Vec3 center, Vec3 halfExtents, Quat rotation, Color color, float duration) const {
    if (m_Host == nullptr || m_Host->debugBox == nullptr) {
        return;
    }
    const HykoVec3 origin{center.x, center.y, center.z};
    const HykoVec3 extents{halfExtents.x, halfExtents.y, halfExtents.z};
    const HykoQuat orient{rotation.w, rotation.x, rotation.y, rotation.z};
    const HykoColor tint{color.r, color.g, color.b, color.a};
    m_Host->debugBox(m_Host->user, &origin, &extents, &orient, &tint, duration);
}

inline void Context::DebugSphere(Vec3 center, float radius, Color color, float duration) const {
    if (m_Host == nullptr || m_Host->debugSphere == nullptr) {
        return;
    }
    const HykoVec3 origin{center.x, center.y, center.z};
    const HykoColor tint{color.r, color.g, color.b, color.a};
    m_Host->debugSphere(m_Host->user, &origin, radius, &tint, duration);
}

inline void Physics2DContext::SetGravity(Vec2 gravity) const {
    if (m_Host == nullptr || m_Host->setGravity2D == nullptr) {
        return;
    }
    const HykoVec2 raw{gravity.x, gravity.y};
    m_Host->setGravity2D(m_Host->user, &raw);
}

inline Vec2 Physics2DContext::Gravity() const {
    Vec2 result{0.0f, -10.0f};
    if (m_Host == nullptr || m_Host->getGravity2D == nullptr) {
        return result;
    }
    HykoVec2 raw;
    if (m_Host->getGravity2D(m_Host->user, &raw) != 0) {
        result = Vec2{raw.x, raw.y};
    }
    return result;
}

inline void Physics2DContext::SetVelocity(EntityId id, Vec2 velocity) const {
    if (m_Host == nullptr || m_Host->setVelocity == nullptr) {
        return;
    }
    const HykoVec2 raw{velocity.x, velocity.y};
    m_Host->setVelocity(m_Host->user, id, &raw);
}

inline Vec2 Physics2DContext::Velocity(EntityId id) const {
    Vec2 value;
    if (m_Host == nullptr || m_Host->getVelocity == nullptr) {
        return value;
    }
    HykoVec2 raw;
    if (m_Host->getVelocity(m_Host->user, id, &raw) != 0) {
        value.x = raw.x;
        value.y = raw.y;
    }
    return value;
}

inline void Physics2DContext::ApplyForce(EntityId id, Vec2 force) const {
    if (m_Host == nullptr || m_Host->applyForce == nullptr) {
        return;
    }
    const HykoVec2 raw{force.x, force.y};
    m_Host->applyForce(m_Host->user, id, &raw);
}

inline void Physics2DContext::ApplyImpulse(EntityId id, Vec2 impulse) const {
    if (m_Host == nullptr || m_Host->applyImpulse == nullptr) {
        return;
    }
    const HykoVec2 raw{impulse.x, impulse.y};
    m_Host->applyImpulse(m_Host->user, id, &raw);
}

inline float Physics2DContext::GravityScale(EntityId id) const {
    if (m_Host == nullptr || m_Host->getGravityScale == nullptr) {
        return 0.0f;
    }
    return m_Host->getGravityScale(m_Host->user, id);
}

inline void Physics2DContext::SetGravityScale(EntityId id, float scale) const {
    if (m_Host != nullptr && m_Host->setGravityScale != nullptr) {
        m_Host->setGravityScale(m_Host->user, id, scale);
    }
}

inline float Physics2DContext::AngularVelocity(EntityId id) const {
    if (m_Host == nullptr || m_Host->getAngularVelocity == nullptr) {
        return 0.0f;
    }
    return m_Host->getAngularVelocity(m_Host->user, id);
}

inline void Physics2DContext::SetAngularVelocity(EntityId id, float radiansPerSecond) const {
    if (m_Host != nullptr && m_Host->setAngularVelocity != nullptr) {
        m_Host->setAngularVelocity(m_Host->user, id, radiansPerSecond);
    }
}

inline RayHit2D Physics2DContext::Raycast(Vec2 origin, Vec2 translation, std::uint64_t maskBits) const {
    RayHit2D hit;
    if (m_Host == nullptr) {
        return hit;
    }
    const HykoVec2 from{origin.x, origin.y};
    const HykoVec2 delta{translation.x, translation.y};
    HykoRayHit raw;
    if (m_Host->raycastMasked2D != nullptr) {
        m_Host->raycastMasked2D(m_Host->user, &from, &delta, maskBits, &raw);
    } else if (m_Host->raycast != nullptr) {
        m_Host->raycast(m_Host->user, &from, &delta, &raw);
    } else {
        return hit;
    }
    hit.hit = raw.hit != 0;
    hit.entity = raw.entity;
    hit.point = Vec2{raw.x, raw.y};
    hit.normal = Vec2{raw.nx, raw.ny};
    hit.fraction = raw.fraction;
    return hit;
}

inline std::vector<RayHit2D> Physics2DContext::RaycastAll(
    Vec2 origin,
    Vec2 translation,
    std::uint64_t maskBits) const {
    std::vector<RayHit2D> result;
    if (m_Host == nullptr || m_Host->raycastAll2D == nullptr) {
        return result;
    }
    const HykoVec2 from{origin.x, origin.y};
    const HykoVec2 delta{translation.x, translation.y};
    const int total = m_Host->raycastAll2D(m_Host->user, &from, &delta, maskBits, nullptr, 0);
    if (total <= 0) {
        return result;
    }
    std::vector<HykoRayHit> raw(static_cast<std::size_t>(total));
    const int written = m_Host->raycastAll2D(m_Host->user, &from, &delta, maskBits, raw.data(), total);
    result.reserve(static_cast<std::size_t>(written));
    for (int i = 0; i < written; ++i) {
        RayHit2D hit;
        hit.hit = raw[static_cast<std::size_t>(i)].hit != 0;
        hit.entity = raw[static_cast<std::size_t>(i)].entity;
        hit.point = Vec2{raw[static_cast<std::size_t>(i)].x, raw[static_cast<std::size_t>(i)].y};
        hit.normal = Vec2{raw[static_cast<std::size_t>(i)].nx, raw[static_cast<std::size_t>(i)].ny};
        hit.fraction = raw[static_cast<std::size_t>(i)].fraction;
        result.push_back(hit);
    }
    return result;
}

inline std::vector<EntityId> Physics2DContext::OverlapCircle(
    Vec2 center,
    float radius,
    std::uint64_t maskBits) const {
    std::vector<EntityId> result;
    if (m_Host == nullptr || m_Host->overlapCircle2D == nullptr) {
        return result;
    }
    const HykoVec2 c{center.x, center.y};
    const int total = m_Host->overlapCircle2D(m_Host->user, &c, radius, maskBits, nullptr, 0);
    if (total <= 0) {
        return result;
    }
    result.resize(static_cast<std::size_t>(total));
    const int written = m_Host->overlapCircle2D(m_Host->user, &c, radius, maskBits, result.data(), total);
    result.resize(static_cast<std::size_t>(written));
    return result;
}

inline std::vector<EntityId> Physics2DContext::OverlapBox(
    Vec2 center,
    Vec2 halfExtents,
    float angleRadians,
    std::uint64_t maskBits) const {
    std::vector<EntityId> result;
    if (m_Host == nullptr || m_Host->overlapBox2D == nullptr) {
        return result;
    }
    const HykoVec2 c{center.x, center.y};
    const HykoVec2 h{halfExtents.x, halfExtents.y};
    const int total = m_Host->overlapBox2D(m_Host->user, &c, &h, angleRadians, maskBits, nullptr, 0);
    if (total <= 0) {
        return result;
    }
    result.resize(static_cast<std::size_t>(total));
    const int written = m_Host->overlapBox2D(m_Host->user, &c, &h, angleRadians, maskBits, result.data(), total);
    result.resize(static_cast<std::size_t>(written));
    return result;
}

inline void Physics3DContext::SetVelocity(EntityId id, Vec3 velocity) const {
    if (m_Host == nullptr || m_Host->setVelocity3D == nullptr) {
        return;
    }
    const HykoVec3 raw{velocity.x, velocity.y, velocity.z};
    m_Host->setVelocity3D(m_Host->user, id, &raw);
}

inline Vec3 Physics3DContext::Velocity(EntityId id) const {
    Vec3 value;
    if (m_Host == nullptr || m_Host->getVelocity3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getVelocity3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline void Physics3DContext::ApplyForce(EntityId id, Vec3 force) const {
    if (m_Host == nullptr || m_Host->applyForce3D == nullptr) {
        return;
    }
    const HykoVec3 raw{force.x, force.y, force.z};
    m_Host->applyForce3D(m_Host->user, id, &raw);
}

inline void Physics3DContext::ApplyImpulse(EntityId id, Vec3 impulse) const {
    if (m_Host == nullptr || m_Host->applyImpulse3D == nullptr) {
        return;
    }
    const HykoVec3 raw{impulse.x, impulse.y, impulse.z};
    m_Host->applyImpulse3D(m_Host->user, id, &raw);
}

inline float Physics3DContext::GravityScale(EntityId id) const {
    if (m_Host == nullptr || m_Host->getGravityScale3D == nullptr) {
        return 0.0f;
    }
    return m_Host->getGravityScale3D(m_Host->user, id);
}

inline void Physics3DContext::SetGravityScale(EntityId id, float scale) const {
    if (m_Host != nullptr && m_Host->setGravityScale3D != nullptr) {
        m_Host->setGravityScale3D(m_Host->user, id, scale);
    }
}

inline Vec3 Physics3DContext::AngularVelocity(EntityId id) const {
    Vec3 value;
    if (m_Host == nullptr || m_Host->getAngularVelocity3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getAngularVelocity3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline void Physics3DContext::SetAngularVelocity(EntityId id, Vec3 radiansPerSecond) const {
    if (m_Host == nullptr || m_Host->setAngularVelocity3D == nullptr) {
        return;
    }
    const HykoVec3 raw{radiansPerSecond.x, radiansPerSecond.y, radiansPerSecond.z};
    m_Host->setAngularVelocity3D(m_Host->user, id, &raw);
}

inline void Physics3DContext::SetGravity(Vec3 gravity) const {
    if (m_Host == nullptr || m_Host->setGravity3D == nullptr) {
        return;
    }
    const HykoVec3 raw{gravity.x, gravity.y, gravity.z};
    m_Host->setGravity3D(m_Host->user, &raw);
}

inline Vec3 Physics3DContext::Gravity() const {
    Vec3 value;
    if (m_Host == nullptr || m_Host->getGravity3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->getGravity3D(m_Host->user, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline RayHit3D ReadRayHit3D(const HykoRayHit3D& raw) {
    RayHit3D hit;
    hit.hit = raw.hit != 0;
    hit.entity = raw.entity;
    hit.point = Vec3{raw.x, raw.y, raw.z};
    hit.normal = Vec3{raw.nx, raw.ny, raw.nz};
    hit.fraction = raw.fraction;
    return hit;
}

inline RayHit3D Physics3DContext::Raycast(Vec3 origin, Vec3 translation, std::uint32_t maskBits) const {
    if (m_Host == nullptr) {
        return {};
    }
    const HykoVec3 from{origin.x, origin.y, origin.z};
    const HykoVec3 delta{translation.x, translation.y, translation.z};
    HykoRayHit3D raw{};
    if (m_Host->raycastMasked3D != nullptr) {
        m_Host->raycastMasked3D(m_Host->user, &from, &delta, maskBits, &raw);
        return ReadRayHit3D(raw);
    }
    if (m_Host->raycast3D == nullptr) {
        return {};
    }
    m_Host->raycast3D(m_Host->user, &from, &delta, &raw);
    return ReadRayHit3D(raw);
}

inline std::vector<RayHit3D> Physics3DContext::RaycastAll(Vec3 origin, Vec3 translation, std::uint32_t maskBits) const {
    std::vector<RayHit3D> result;
    if (m_Host == nullptr || m_Host->raycastAll3D == nullptr) {
        return result;
    }
    const HykoVec3 from{origin.x, origin.y, origin.z};
    const HykoVec3 delta{translation.x, translation.y, translation.z};
    const int total = m_Host->raycastAll3D(m_Host->user, &from, &delta, maskBits, nullptr, 0);
    if (total <= 0) {
        return result;
    }
    std::vector<HykoRayHit3D> raw(static_cast<std::size_t>(total));
    const int written = m_Host->raycastAll3D(m_Host->user, &from, &delta, maskBits, raw.data(), total);
    result.reserve(static_cast<std::size_t>(written));
    for (int index = 0; index < written; ++index) {
        result.push_back(ReadRayHit3D(raw[static_cast<std::size_t>(index)]));
    }
    return result;
}

inline RayHit3D Physics3DContext::SphereCast(Vec3 origin, float radius, Vec3 translation, std::uint32_t maskBits) const {
    if (m_Host == nullptr || m_Host->sphereCast3D == nullptr) {
        return {};
    }
    const HykoVec3 from{origin.x, origin.y, origin.z};
    const HykoVec3 delta{translation.x, translation.y, translation.z};
    HykoRayHit3D raw{};
    m_Host->sphereCast3D(m_Host->user, &from, radius, &delta, maskBits, &raw);
    return ReadRayHit3D(raw);
}

inline std::vector<EntityId> Physics3DContext::OverlapSphere(Vec3 center, float radius, std::uint32_t maskBits) const {
    std::vector<EntityId> result;
    if (m_Host == nullptr || m_Host->overlapSphere3D == nullptr) {
        return result;
    }
    const HykoVec3 point{center.x, center.y, center.z};
    const int total = m_Host->overlapSphere3D(m_Host->user, &point, radius, maskBits, nullptr, 0);
    if (total <= 0) {
        return result;
    }
    result.resize(static_cast<std::size_t>(total));
    const int written = m_Host->overlapSphere3D(m_Host->user, &point, radius, maskBits, result.data(), total);
    result.resize(static_cast<std::size_t>(written));
    return result;
}

inline std::vector<EntityId> Physics3DContext::OverlapBox(
    Vec3 center,
    Vec3 halfExtents,
    Quat rotation,
    std::uint32_t maskBits) const {
    std::vector<EntityId> result;
    if (m_Host == nullptr || m_Host->overlapBox3D == nullptr) {
        return result;
    }
    const HykoVec3 point{center.x, center.y, center.z};
    const HykoVec3 half{halfExtents.x, halfExtents.y, halfExtents.z};
    const HykoQuat quat{rotation.w, rotation.x, rotation.y, rotation.z};
    const int total = m_Host->overlapBox3D(m_Host->user, &point, &half, &quat, maskBits, nullptr, 0);
    if (total <= 0) {
        return result;
    }
    result.resize(static_cast<std::size_t>(total));
    const int written = m_Host->overlapBox3D(m_Host->user, &point, &half, &quat, maskBits, result.data(), total);
    result.resize(static_cast<std::size_t>(written));
    return result;
}

inline void Physics3DContext::SetCharacterVelocity(EntityId id, Vec3 velocity) const {
    if (m_Host == nullptr || m_Host->setCharacterVelocity3D == nullptr) {
        return;
    }
    const HykoVec3 raw{velocity.x, velocity.y, velocity.z};
    m_Host->setCharacterVelocity3D(m_Host->user, id, &raw);
}

inline bool Physics3DContext::CharacterGrounded(EntityId id) const {
    if (m_Host == nullptr || m_Host->characterGrounded3D == nullptr) {
        return false;
    }
    return m_Host->characterGrounded3D(m_Host->user, id) != 0;
}

inline Vec3 Physics3DContext::CharacterGroundNormal(EntityId id) const {
    Vec3 value{0.0f, 1.0f, 0.0f};
    if (m_Host == nullptr || m_Host->characterGroundNormal3D == nullptr) {
        return value;
    }
    HykoVec3 raw;
    if (m_Host->characterGroundNormal3D(m_Host->user, id, &raw) != 0) {
        value = Vec3{raw.x, raw.y, raw.z};
    }
    return value;
}

inline void Context::EmitEvent(std::string_view name, std::string_view payload) const {
    if (m_Host == nullptr || m_Host->emitEvent == nullptr) {
        return;
    }
    const std::string nameText = Arg(name);
    const std::string payloadText = Arg(payload);
    m_Host->emitEvent(m_Host->user, nameText.c_str(), payloadText.c_str());
}

inline bool Context::ReadRawField(EntityId id, const std::string& behavior, const std::string& field, HykoValue& out) const {
    out = {};
    if (m_Host == nullptr || m_Host->getScriptField == nullptr || behavior.empty() || field.empty()) {
        return false;
    }
    return m_Host->getScriptField(m_Host->user, id, behavior.c_str(), field.c_str(), &out) != 0;
}

inline bool Context::WriteRawField(
    EntityId id,
    const std::string& behavior,
    const std::string& field,
    const HykoValue& value) const {
    if (m_Host == nullptr || m_Host->setScriptField == nullptr || behavior.empty() || field.empty()) {
        return false;
    }
    return m_Host->setScriptField(m_Host->user, id, behavior.c_str(), field.c_str(), &value) != 0;
}

template <typename T>
inline bool Context::ReadField(EntityId id, std::string_view behavior, std::string_view field, T& out) const {
    HykoValue raw{};
    if (!ReadRawField(id, Arg(behavior), Arg(field), raw) || raw.type != detail::FieldTypeOf<T>()) {
        return false;
    }
    T parsed{};
    if (!detail::LoadMember<T>(&raw, parsed)) {
        return false;
    }
    out = std::move(parsed);
    return true;
}

template <typename T>
inline bool Context::WriteField(EntityId id, std::string_view behavior, std::string_view field, const T& value) const {
    HykoValue raw{};
    detail::StoreMember<T>(&raw, value);
    return WriteRawField(id, Arg(behavior), Arg(field), raw);
}

inline TimerId Context::After(float seconds, std::function<void(Context&)> callback) const {
    if (!callback) {
        return 0;
    }
    detail::ScheduledTimer timer;
    timer.kind = detail::TimerKind::After;
    timer.remaining = seconds > 0.0f ? seconds : 0.0f;
    timer.callback = std::move(callback);
    return detail::PushTimer(m_Instance, std::move(timer));
}

inline TimerId Context::Every(float seconds, std::function<void(Context&)> callback) const {
    if (!callback) {
        return 0;
    }
    const float interval = seconds > 0.0f ? seconds : 0.0f;
    detail::ScheduledTimer timer;
    timer.kind = detail::TimerKind::Every;
    timer.remaining = interval;
    timer.interval = interval;
    timer.callback = std::move(callback);
    return detail::PushTimer(m_Instance, std::move(timer));
}

inline TimerId Context::Tween(float seconds, std::function<void(Context&, float)> apply, Ease ease) const {
    if (!apply) {
        return 0;
    }
    if (!(seconds > 0.0f)) {
        Context ctx(m_Host, m_Entity, m_Instance);
        apply(ctx, ApplyEase(ease, 1.0f));
        return 0;
    }
    detail::ScheduledTimer timer;
    timer.kind = detail::TimerKind::Tween;
    timer.duration = seconds;
    timer.ease = ease;
    timer.tween = std::move(apply);
    return detail::PushTimer(m_Instance, std::move(timer));
}

inline void Context::Cancel(TimerId id) const {
    detail::CancelTimer(m_Instance, id);
}

}  // namespace hyko

#define HYKO_FIELD(member) hyko::detail::MakeField<self_type, &self_type::member>(#member)

// Defines an enum class whose values are 0..N-1 in declaration order, and registers dropdown names.
#define HYKO_ENUM(Type, ...)                                                                                          \
    enum class Type : int { __VA_ARGS__ };                                                                            \
    inline const hyko::detail::EnumNameTable& HykoEnumTable(Type) {                                                   \
        static const hyko::detail::EnumNameTable table(#__VA_ARGS__);                                                 \
        return table;                                                                                                 \
    }                                                                                                                 \
    inline const char* const* HykoEnumNames(Type) { return HykoEnumTable(Type{}).views.data(); }                      \
    inline int HykoEnumCount(Type) { return HykoEnumTable(Type{}).count; }                                            \
    inline const char* HykoEnumJoined(Type) { return HykoEnumTable(Type{}).joined.c_str(); }                          \
    inline int HykoEnumJoinedLength(Type) { return static_cast<int>(HykoEnumTable(Type{}).joined.size()); }

#define HYKO_BEHAVIOR(Type, ...) \
    [[maybe_unused]] static const bool hyko_behavior_##Type##_registered = [] { \
        using self_type = Type; \
        static_cast<void>(sizeof(self_type)); \
        hyko::detail::RegisterBehavior<Type>(#Type, {__VA_ARGS__}); \
        return true; \
    }()

#define HYKO_DATA_ASSET(Type, ...) \
    [[maybe_unused]] static const bool hyko_data_asset_##Type##_registered = [] { \
        using self_type = Type; \
        static_cast<void>(sizeof(self_type)); \
        hyko::detail::RegisterDataAsset<Type>(#Type, {__VA_ARGS__}); \
        return true; \
    }()

#define HYKO_EXPORT_BEHAVIORS() \
    extern "C" HYKO_SCRIPT_EXPORT void HykoRegister(hyko::HykoRegisterApi* api) { hyko::detail::ExportBehaviors(api); }

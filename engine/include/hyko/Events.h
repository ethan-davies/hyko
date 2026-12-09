#pragma once

#include "hyko/EntityId.h"
#include "hyko/Input.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <string>

namespace hyko {

// Bit values match GLFW's modifier flags.
inline constexpr int kModShift = 0x0001;
inline constexpr int kModControl = 0x0002;
inline constexpr int kModAlt = 0x0004;
inline constexpr int kModSuper = 0x0008;

struct WindowCloseEvent {};

struct WindowResizeEvent {
    int width = 0;
    int height = 0;
};

struct WindowFocusEvent {
    bool focused = false;
};

struct KeyPressedEvent {
    Key key = Key::Space;
    int mods = 0;
    bool repeat = false;
};

struct KeyReleasedEvent {
    Key key = Key::Space;
    int mods = 0;
};

struct MouseButtonPressedEvent {
    MouseButton button = MouseButton::Left;
    int mods = 0;
};

struct MouseButtonReleasedEvent {
    MouseButton button = MouseButton::Left;
    int mods = 0;
};

struct MouseMovedEvent {
    double x = 0.0;
    double y = 0.0;
};

struct MouseScrolledEvent {
    double x = 0.0;
    double y = 0.0;
};

struct GamepadConnectionEvent {
    int id = -1;
    bool connected = false;
    std::string name;
};

struct ActionPressedEvent {
    std::string name;
    float value = 0.0f;
};

struct ActionReleasedEvent {
    std::string name;
};

// `normal` points from `self` toward `other` on enter. Exit leaves it zero.
struct CollisionEvent {
    EntityId self = kNullEntity;
    EntityId other = kNullEntity;
    bool enter = true;
    glm::vec2 normal{0.0f, 0.0f};
    glm::vec2 point{0.0f, 0.0f};
    bool isSensor = false;
};

// `normal` points from `self` toward `other` on enter. Exit leaves it zero.
struct CollisionEvent3D {
    EntityId self = kNullEntity;
    EntityId other = kNullEntity;
    bool enter = true;
    glm::vec3 normal{0.0f};
    glm::vec3 point{0.0f};
    bool isSensor = false;
};

struct UiClickEvent {
    EntityId widget = kNullEntity;
};

}  // namespace hyko

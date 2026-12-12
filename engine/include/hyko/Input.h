#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct GLFWwindow;

namespace hyko {

class EventBus;

// Numeric values match GLFW, so the header does not need to include it.
enum class Key : int {
    Space = 32,
    Apostrophe = 39,
    Comma = 44,
    Minus = 45,
    Period = 46,
    Slash = 47,
    D0 = 48,
    D1 = 49,
    D2 = 50,
    D3 = 51,
    D4 = 52,
    D5 = 53,
    D6 = 54,
    D7 = 55,
    D8 = 56,
    D9 = 57,
    Semicolon = 59,
    Equal = 61,
    A = 65,
    B = 66,
    C = 67,
    D = 68,
    E = 69,
    F = 70,
    G = 71,
    H = 72,
    I = 73,
    J = 74,
    K = 75,
    L = 76,
    M = 77,
    N = 78,
    O = 79,
    P = 80,
    Q = 81,
    R = 82,
    S = 83,
    T = 84,
    U = 85,
    V = 86,
    W = 87,
    X = 88,
    Y = 89,
    Z = 90,
    LeftBracket = 91,
    Backslash = 92,
    RightBracket = 93,
    GraveAccent = 96,
    World1 = 161,
    World2 = 162,
    Escape = 256,
    Enter = 257,
    Tab = 258,
    Backspace = 259,
    Insert = 260,
    Delete = 261,
    Right = 262,
    Left = 263,
    Down = 264,
    Up = 265,
    PageUp = 266,
    PageDown = 267,
    Home = 268,
    End = 269,
    CapsLock = 280,
    ScrollLock = 281,
    NumLock = 282,
    PrintScreen = 283,
    Pause = 284,
    F1 = 290,
    F2 = 291,
    F3 = 292,
    F4 = 293,
    F5 = 294,
    F6 = 295,
    F7 = 296,
    F8 = 297,
    F9 = 298,
    F10 = 299,
    F11 = 300,
    F12 = 301,
    F13 = 302,
    F14 = 303,
    F15 = 304,
    F16 = 305,
    F17 = 306,
    F18 = 307,
    F19 = 308,
    F20 = 309,
    F21 = 310,
    F22 = 311,
    F23 = 312,
    F24 = 313,
    F25 = 314,
    Kp0 = 320,
    Kp1 = 321,
    Kp2 = 322,
    Kp3 = 323,
    Kp4 = 324,
    Kp5 = 325,
    Kp6 = 326,
    Kp7 = 327,
    Kp8 = 328,
    Kp9 = 329,
    KpDecimal = 330,
    KpDivide = 331,
    KpMultiply = 332,
    KpSubtract = 333,
    KpAdd = 334,
    KpEnter = 335,
    KpEqual = 336,
    LeftShift = 340,
    LeftControl = 341,
    LeftAlt = 342,
    LeftSuper = 343,
    RightShift = 344,
    RightControl = 345,
    RightAlt = 346,
    RightSuper = 347,
    Menu = 348,
};

enum class MouseButton : int {
    Left = 0,
    Right = 1,
    Middle = 2,
    Button4 = 3,
    Button5 = 4,
    Button6 = 5,
    Button7 = 6,
    Button8 = 7,
};

// Standard layout from GLFW. Button and axis indexes match the GLFW constants.
enum class GamepadButton : int {
    A = 0,
    B = 1,
    X = 2,
    Y = 3,
    LeftBumper = 4,
    RightBumper = 5,
    Back = 6,
    Start = 7,
    Guide = 8,
    LeftThumb = 9,
    RightThumb = 10,
    DpadUp = 11,
    DpadRight = 12,
    DpadDown = 13,
    DpadLeft = 14,
};

enum class GamepadAxis : int {
    LeftX = 0,
    LeftY = 1,
    RightX = 2,
    RightY = 3,
    LeftTrigger = 4,
    RightTrigger = 5,
};

inline constexpr int kKeySlotCount = 349;
inline constexpr int kMouseButtonCount = 8;
inline constexpr int kGamepadButtonCount = 15;
inline constexpr int kGamepadAxisCount = 6;
inline constexpr int kMaxGamepads = 4;

struct GamepadSnapshot {
    int id = -1;
    bool connected = false;
    std::string name;
    std::array<bool, kGamepadButtonCount> buttons{};
    std::array<float, kGamepadAxisCount> axes{};
};

// Keys and mouse buttons that are down, plus up to kMaxGamepads connected pads
// ordered by ascending GLFW joystick id. Slot 0 is the primary pad.
struct InputSnapshot {
    std::array<bool, kKeySlotCount> keys{};
    std::array<bool, kMouseButtonCount> mouse{};
    std::array<GamepadSnapshot, kMaxGamepads> pads{};
    double mouseX = 0.0;
    double mouseY = 0.0;

    GamepadSnapshot& pad() { return pads[0]; }
    const GamepadSnapshot& pad() const { return pads[0]; }
};

struct ConnectedPad {
    int id = -1;
    std::string name;
};

struct PadChange {
    int id = -1;
    bool connected = false;
    std::string name;
};

// Ids that appeared or disappeared. Order is by id. A renamed pad is not a change.
std::vector<PadChange> DiffGamepadConnections(
    std::span<const ConnectedPad> before,
    std::span<const ConnectedPad> after);

struct NamedKey {
    Key key;
    std::string_view name;
};

struct NamedMouseButton {
    MouseButton button;
    std::string_view name;
};

struct NamedGamepadButton {
    GamepadButton button;
    std::string_view name;
};

struct NamedGamepadAxis {
    GamepadAxis axis;
    std::string_view name;
};

std::span<const NamedKey> AllKeys();
std::span<const NamedMouseButton> AllMouseButtons();
std::span<const NamedGamepadButton> AllGamepadButtons();
std::span<const NamedGamepadAxis> AllGamepadAxes();

std::optional<Key> FindKey(std::string_view name);
std::string_view KeyName(Key key);
std::optional<MouseButton> FindMouseButton(std::string_view name);
std::string_view MouseButtonName(MouseButton button);
std::optional<GamepadButton> FindGamepadButton(std::string_view name);
std::string_view GamepadButtonName(GamepadButton button);
std::optional<GamepadAxis> FindGamepadAxis(std::string_view name);
std::string_view GamepadAxisName(GamepadAxis axis);

class Input {
public:
    explicit Input(GLFWwindow* window);
    ~Input();

    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    void SetEventBus(EventBus* events);

    bool IsKeyPressed(Key key) const;
    bool IsMouseButtonPressed(MouseButton button) const;
    void GetMousePosition(double& x, double& y) const;
    // Wheel movement since the last consume. Scroll up is a positive y.
    void ConsumeScroll(double& x, double& y);
    // UTF-8 typed since the last consume, including key repeat from the char callback.
    std::string ConsumeText();
    InputSnapshot Capture() const;
    // Connected pads in slot order (ascending GLFW id), capped at kMaxGamepads.
    std::span<const ConnectedPad> ConnectedPads() const;

    // Low/high frequency motors in [0, 1]. Duration <= 0 stops rumble for that slot.
    // Windows uses XInput for the matching user index; other platforms are no-ops.
    void SetRumble(int slot, float lowFreq, float highFreq, float durationSec);
    void UpdateRumble(float deltaSeconds);

    // GLFW callbacks. Game code uses Capture, actions, and the event bus.
    void OnScroll(double xoffset, double yoffset);
    void OnChar(unsigned int codepoint);
    void OnKey(int key, int action, int mods);
    void OnMouseButton(int button, int action, int mods);
    void OnFocus(int focused);
    void OnJoystick(int jid, int event);
    // One mouse-move event if the cursor moved, and a gamepad connect scan.
    void EmitFrameEvents(EventBus& events);

private:
    void PublishPads(std::vector<ConnectedPad> next, EventBus* events);
    void RemoveCallbacks();
    void ApplyRumble(int slot) const;
    void StopRumble(int slot) const;

    struct RumbleState {
        float low = 0.0f;
        float high = 0.0f;
        float remaining = 0.0f;
    };

    GLFWwindow* m_Window = nullptr;
    EventBus* m_Events = nullptr;
    double m_ScrollX = 0.0;
    double m_ScrollY = 0.0;
    std::string m_Typed;
    double m_LastMouseX = 0.0;
    double m_LastMouseY = 0.0;
    bool m_HasMouse = false;
    std::vector<ConnectedPad> m_Pads;
    std::array<RumbleState, kMaxGamepads> m_Rumble{};
    double m_LastRumbleTime = -1.0;
};

}  // namespace hyko

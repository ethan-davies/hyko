#include "hyko/Input.h"

#include "hyko/EventBus.h"
#include "hyko/Events.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Xinput.h>
#endif

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace hyko {

namespace {

constexpr NamedKey kKeys[] = {
    {Key::Space, "Space"},
    {Key::Apostrophe, "Apostrophe"},
    {Key::Comma, "Comma"},
    {Key::Minus, "Minus"},
    {Key::Period, "Period"},
    {Key::Slash, "Slash"},
    {Key::D0, "D0"},
    {Key::D1, "D1"},
    {Key::D2, "D2"},
    {Key::D3, "D3"},
    {Key::D4, "D4"},
    {Key::D5, "D5"},
    {Key::D6, "D6"},
    {Key::D7, "D7"},
    {Key::D8, "D8"},
    {Key::D9, "D9"},
    {Key::Semicolon, "Semicolon"},
    {Key::Equal, "Equal"},
    {Key::A, "A"},
    {Key::B, "B"},
    {Key::C, "C"},
    {Key::D, "D"},
    {Key::E, "E"},
    {Key::F, "F"},
    {Key::G, "G"},
    {Key::H, "H"},
    {Key::I, "I"},
    {Key::J, "J"},
    {Key::K, "K"},
    {Key::L, "L"},
    {Key::M, "M"},
    {Key::N, "N"},
    {Key::O, "O"},
    {Key::P, "P"},
    {Key::Q, "Q"},
    {Key::R, "R"},
    {Key::S, "S"},
    {Key::T, "T"},
    {Key::U, "U"},
    {Key::V, "V"},
    {Key::W, "W"},
    {Key::X, "X"},
    {Key::Y, "Y"},
    {Key::Z, "Z"},
    {Key::LeftBracket, "LeftBracket"},
    {Key::Backslash, "Backslash"},
    {Key::RightBracket, "RightBracket"},
    {Key::GraveAccent, "GraveAccent"},
    {Key::World1, "World1"},
    {Key::World2, "World2"},
    {Key::Escape, "Escape"},
    {Key::Enter, "Enter"},
    {Key::Tab, "Tab"},
    {Key::Backspace, "Backspace"},
    {Key::Insert, "Insert"},
    {Key::Delete, "Delete"},
    {Key::Right, "Right"},
    {Key::Left, "Left"},
    {Key::Down, "Down"},
    {Key::Up, "Up"},
    {Key::PageUp, "PageUp"},
    {Key::PageDown, "PageDown"},
    {Key::Home, "Home"},
    {Key::End, "End"},
    {Key::CapsLock, "CapsLock"},
    {Key::ScrollLock, "ScrollLock"},
    {Key::NumLock, "NumLock"},
    {Key::PrintScreen, "PrintScreen"},
    {Key::Pause, "Pause"},
    {Key::F1, "F1"},
    {Key::F2, "F2"},
    {Key::F3, "F3"},
    {Key::F4, "F4"},
    {Key::F5, "F5"},
    {Key::F6, "F6"},
    {Key::F7, "F7"},
    {Key::F8, "F8"},
    {Key::F9, "F9"},
    {Key::F10, "F10"},
    {Key::F11, "F11"},
    {Key::F12, "F12"},
    {Key::F13, "F13"},
    {Key::F14, "F14"},
    {Key::F15, "F15"},
    {Key::F16, "F16"},
    {Key::F17, "F17"},
    {Key::F18, "F18"},
    {Key::F19, "F19"},
    {Key::F20, "F20"},
    {Key::F21, "F21"},
    {Key::F22, "F22"},
    {Key::F23, "F23"},
    {Key::F24, "F24"},
    {Key::F25, "F25"},
    {Key::Kp0, "Kp0"},
    {Key::Kp1, "Kp1"},
    {Key::Kp2, "Kp2"},
    {Key::Kp3, "Kp3"},
    {Key::Kp4, "Kp4"},
    {Key::Kp5, "Kp5"},
    {Key::Kp6, "Kp6"},
    {Key::Kp7, "Kp7"},
    {Key::Kp8, "Kp8"},
    {Key::Kp9, "Kp9"},
    {Key::KpDecimal, "KpDecimal"},
    {Key::KpDivide, "KpDivide"},
    {Key::KpMultiply, "KpMultiply"},
    {Key::KpSubtract, "KpSubtract"},
    {Key::KpAdd, "KpAdd"},
    {Key::KpEnter, "KpEnter"},
    {Key::KpEqual, "KpEqual"},
    {Key::LeftShift, "LeftShift"},
    {Key::LeftControl, "LeftControl"},
    {Key::LeftAlt, "LeftAlt"},
    {Key::LeftSuper, "LeftSuper"},
    {Key::RightShift, "RightShift"},
    {Key::RightControl, "RightControl"},
    {Key::RightAlt, "RightAlt"},
    {Key::RightSuper, "RightSuper"},
    {Key::Menu, "Menu"},
};

constexpr NamedMouseButton kMouseButtons[] = {
    {MouseButton::Left, "Left"},
    {MouseButton::Right, "Right"},
    {MouseButton::Middle, "Middle"},
    {MouseButton::Button4, "Button4"},
    {MouseButton::Button5, "Button5"},
    {MouseButton::Button6, "Button6"},
    {MouseButton::Button7, "Button7"},
    {MouseButton::Button8, "Button8"},
};

constexpr NamedGamepadButton kPadButtons[] = {
    {GamepadButton::A, "A"},
    {GamepadButton::B, "B"},
    {GamepadButton::X, "X"},
    {GamepadButton::Y, "Y"},
    {GamepadButton::LeftBumper, "LeftBumper"},
    {GamepadButton::RightBumper, "RightBumper"},
    {GamepadButton::Back, "Back"},
    {GamepadButton::Start, "Start"},
    {GamepadButton::Guide, "Guide"},
    {GamepadButton::LeftThumb, "LeftThumb"},
    {GamepadButton::RightThumb, "RightThumb"},
    {GamepadButton::DpadUp, "DpadUp"},
    {GamepadButton::DpadRight, "DpadRight"},
    {GamepadButton::DpadDown, "DpadDown"},
    {GamepadButton::DpadLeft, "DpadLeft"},
};

constexpr NamedGamepadAxis kPadAxes[] = {
    {GamepadAxis::LeftX, "LeftX"},
    {GamepadAxis::LeftY, "LeftY"},
    {GamepadAxis::RightX, "RightX"},
    {GamepadAxis::RightY, "RightY"},
    {GamepadAxis::LeftTrigger, "LeftTrigger"},
    {GamepadAxis::RightTrigger, "RightTrigger"},
};

// ImGui treats the GLFW user pointer as shared, so callbacks look the window
// up here instead of storing the Input on the window.
std::unordered_map<GLFWwindow*, Input*> g_InputByWindow;
Input* g_JoystickInput = nullptr;
GLFWjoystickfun g_PreviousJoystick = nullptr;

std::optional<Key> KeyFromCode(int code) {
    for (const NamedKey& entry : kKeys) {
        if (static_cast<int>(entry.key) == code) {
            return entry.key;
        }
    }
    return std::nullopt;
}

bool KnownMouse(int button) {
    return button >= 0 && button < kMouseButtonCount;
}

std::vector<ConnectedPad> EnumerateGamepads() {
    std::vector<ConnectedPad> pads;
    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id) {
        if (glfwJoystickPresent(id) != GLFW_TRUE || glfwJoystickIsGamepad(id) != GLFW_TRUE) {
            continue;
        }
        const char* name = glfwGetGamepadName(id);
        pads.push_back(ConnectedPad{id, name != nullptr ? name : ""});
    }
    return pads;
}

void ScrollCallback(GLFWwindow* window, double xoffset, double yoffset) {
    const auto it = g_InputByWindow.find(window);
    if (it == g_InputByWindow.end() || it->second == nullptr) {
        return;
    }
    it->second->OnScroll(xoffset, yoffset);
}

void CharCallback(GLFWwindow* window, unsigned int codepoint) {
    const auto it = g_InputByWindow.find(window);
    if (it == g_InputByWindow.end() || it->second == nullptr) {
        return;
    }
    it->second->OnChar(codepoint);
}

void KeyCallback(GLFWwindow* window, int key, int scancode, int action, int mods) {
    (void)scancode;
    const auto it = g_InputByWindow.find(window);
    if (it == g_InputByWindow.end() || it->second == nullptr) {
        return;
    }
    it->second->OnKey(key, action, mods);
}

void MouseButtonCallback(GLFWwindow* window, int button, int action, int mods) {
    const auto it = g_InputByWindow.find(window);
    if (it == g_InputByWindow.end() || it->second == nullptr) {
        return;
    }
    it->second->OnMouseButton(button, action, mods);
}

void FocusCallback(GLFWwindow* window, int focused) {
    const auto it = g_InputByWindow.find(window);
    if (it == g_InputByWindow.end() || it->second == nullptr) {
        return;
    }
    it->second->OnFocus(focused);
}

void JoystickCallback(int jid, int event) {
    if (g_JoystickInput == nullptr) {
        return;
    }
    g_JoystickInput->OnJoystick(jid, event);
}

}  // namespace

std::vector<PadChange> DiffGamepadConnections(
    std::span<const ConnectedPad> before,
    std::span<const ConnectedPad> after) {
    std::vector<ConnectedPad> oldPads(before.begin(), before.end());
    std::vector<ConnectedPad> newPads(after.begin(), after.end());
    const auto byId = [](const ConnectedPad& a, const ConnectedPad& b) { return a.id < b.id; };
    std::sort(oldPads.begin(), oldPads.end(), byId);
    std::sort(newPads.begin(), newPads.end(), byId);

    std::vector<PadChange> changes;
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < oldPads.size() || j < newPads.size()) {
        const bool takeOld = j == newPads.size() || (i < oldPads.size() && oldPads[i].id < newPads[j].id);
        const bool takeNew = i == oldPads.size() || (j < newPads.size() && newPads[j].id < oldPads[i].id);
        if (takeOld) {
            changes.push_back(PadChange{oldPads[i].id, false, oldPads[i].name});
            ++i;
        } else if (takeNew) {
            changes.push_back(PadChange{newPads[j].id, true, newPads[j].name});
            ++j;
        } else {
            ++i;
            ++j;
        }
    }
    return changes;
}

std::span<const NamedKey> AllKeys() {
    return kKeys;
}

std::span<const NamedMouseButton> AllMouseButtons() {
    return kMouseButtons;
}

std::span<const NamedGamepadButton> AllGamepadButtons() {
    return kPadButtons;
}

std::span<const NamedGamepadAxis> AllGamepadAxes() {
    return kPadAxes;
}

std::optional<Key> FindKey(std::string_view name) {
    for (const NamedKey& entry : kKeys) {
        if (entry.name == name) {
            return entry.key;
        }
    }
    return std::nullopt;
}

std::string_view KeyName(Key key) {
    for (const NamedKey& entry : kKeys) {
        if (entry.key == key) {
            return entry.name;
        }
    }
    return {};
}

std::optional<MouseButton> FindMouseButton(std::string_view name) {
    for (const NamedMouseButton& entry : kMouseButtons) {
        if (entry.name == name) {
            return entry.button;
        }
    }
    return std::nullopt;
}

std::string_view MouseButtonName(MouseButton button) {
    for (const NamedMouseButton& entry : kMouseButtons) {
        if (entry.button == button) {
            return entry.name;
        }
    }
    return {};
}

std::optional<GamepadButton> FindGamepadButton(std::string_view name) {
    for (const NamedGamepadButton& entry : kPadButtons) {
        if (entry.name == name) {
            return entry.button;
        }
    }
    return std::nullopt;
}

std::string_view GamepadButtonName(GamepadButton button) {
    for (const NamedGamepadButton& entry : kPadButtons) {
        if (entry.button == button) {
            return entry.name;
        }
    }
    return {};
}

std::optional<GamepadAxis> FindGamepadAxis(std::string_view name) {
    for (const NamedGamepadAxis& entry : kPadAxes) {
        if (entry.name == name) {
            return entry.axis;
        }
    }
    return std::nullopt;
}

std::string_view GamepadAxisName(GamepadAxis axis) {
    for (const NamedGamepadAxis& entry : kPadAxes) {
        if (entry.axis == axis) {
            return entry.name;
        }
    }
    return {};
}

Input::Input(GLFWwindow* window)
    : m_Window(window) {
    g_InputByWindow[m_Window] = this;
    glfwSetScrollCallback(m_Window, ScrollCallback);
    glfwSetCharCallback(m_Window, CharCallback);
    glfwSetKeyCallback(m_Window, KeyCallback);
    glfwSetMouseButtonCallback(m_Window, MouseButtonCallback);
    glfwSetWindowFocusCallback(m_Window, FocusCallback);
    g_JoystickInput = this;
    g_PreviousJoystick = glfwSetJoystickCallback(JoystickCallback);
    PublishPads(EnumerateGamepads(), nullptr);
}

Input::~Input() {
    for (int slot = 0; slot < kMaxGamepads; ++slot) {
        StopRumble(slot);
    }
    if (g_JoystickInput == this) {
        glfwSetJoystickCallback(g_PreviousJoystick);
        g_JoystickInput = nullptr;
        g_PreviousJoystick = nullptr;
    }
    g_InputByWindow.erase(m_Window);
    RemoveCallbacks();
}

void Input::RemoveCallbacks() {
    if (m_Window == nullptr) {
        return;
    }
    // If another backend (ImGui) replaced the callback, put that one back.
    const GLFWscrollfun scroll = glfwSetScrollCallback(m_Window, nullptr);
    if (scroll != nullptr && scroll != ScrollCallback) {
        glfwSetScrollCallback(m_Window, scroll);
    }
    const GLFWkeyfun key = glfwSetKeyCallback(m_Window, nullptr);
    if (key != nullptr && key != KeyCallback) {
        glfwSetKeyCallback(m_Window, key);
    }
    const GLFWcharfun chars = glfwSetCharCallback(m_Window, nullptr);
    if (chars != nullptr && chars != CharCallback) {
        glfwSetCharCallback(m_Window, chars);
    }
    const GLFWmousebuttonfun mouse = glfwSetMouseButtonCallback(m_Window, nullptr);
    if (mouse != nullptr && mouse != MouseButtonCallback) {
        glfwSetMouseButtonCallback(m_Window, mouse);
    }
    const GLFWwindowfocusfun focus = glfwSetWindowFocusCallback(m_Window, nullptr);
    if (focus != nullptr && focus != FocusCallback) {
        glfwSetWindowFocusCallback(m_Window, focus);
    }
}

void Input::SetEventBus(EventBus* events) {
    m_Events = events;
}

bool Input::IsKeyPressed(Key key) const {
    const int state = glfwGetKey(m_Window, static_cast<int>(key));
    return state == GLFW_PRESS || state == GLFW_REPEAT;
}

bool Input::IsMouseButtonPressed(MouseButton button) const {
    const int state = glfwGetMouseButton(m_Window, static_cast<int>(button));
    return state == GLFW_PRESS;
}

void Input::GetMousePosition(double& x, double& y) const {
    glfwGetCursorPos(m_Window, &x, &y);
}

void Input::ConsumeScroll(double& x, double& y) {
    x = m_ScrollX;
    y = m_ScrollY;
    m_ScrollX = 0.0;
    m_ScrollY = 0.0;
}

std::string Input::ConsumeText() {
    std::string out = std::move(m_Typed);
    m_Typed.clear();
    return out;
}

InputSnapshot Input::Capture() const {
    InputSnapshot snapshot;
    for (const NamedKey& entry : kKeys) {
        const int code = static_cast<int>(entry.key);
        if (code < 0 || code >= kKeySlotCount) {
            continue;
        }
        const int state = glfwGetKey(m_Window, code);
        snapshot.keys[static_cast<std::size_t>(code)] = state == GLFW_PRESS || state == GLFW_REPEAT;
    }
    for (int button = 0; button < kMouseButtonCount; ++button) {
        const int state = glfwGetMouseButton(m_Window, button);
        snapshot.mouse[static_cast<std::size_t>(button)] = state == GLFW_PRESS;
    }
    GetMousePosition(snapshot.mouseX, snapshot.mouseY);

    const std::size_t count = std::min(m_Pads.size(), static_cast<std::size_t>(kMaxGamepads));
    for (std::size_t slot = 0; slot < count; ++slot) {
        const ConnectedPad& pad = m_Pads[slot];
        GLFWgamepadstate state{};
        if (glfwGetGamepadState(pad.id, &state) != GLFW_TRUE) {
            continue;
        }
        GamepadSnapshot& out = snapshot.pads[slot];
        out.connected = true;
        out.id = pad.id;
        out.name = pad.name;
        for (int button = 0; button < kGamepadButtonCount; ++button) {
            out.buttons[static_cast<std::size_t>(button)] = state.buttons[button] == GLFW_PRESS;
        }
        for (int axis = 0; axis < kGamepadAxisCount; ++axis) {
            out.axes[static_cast<std::size_t>(axis)] = state.axes[axis];
        }
    }
    return snapshot;
}

std::span<const ConnectedPad> Input::ConnectedPads() const {
    const std::size_t count = std::min(m_Pads.size(), static_cast<std::size_t>(kMaxGamepads));
    return std::span<const ConnectedPad>(m_Pads.data(), count);
}

void Input::SetRumble(int slot, float lowFreq, float highFreq, float durationSec) {
    if (slot < 0 || slot >= kMaxGamepads) {
        return;
    }
    RumbleState& rumble = m_Rumble[static_cast<std::size_t>(slot)];
    if (durationSec <= 0.0f) {
        rumble = {};
        StopRumble(slot);
        return;
    }
    rumble.low = std::clamp(lowFreq, 0.0f, 1.0f);
    rumble.high = std::clamp(highFreq, 0.0f, 1.0f);
    rumble.remaining = durationSec;
    ApplyRumble(slot);
}

void Input::UpdateRumble(float deltaSeconds) {
    if (deltaSeconds <= 0.0f) {
        return;
    }
    for (int slot = 0; slot < kMaxGamepads; ++slot) {
        RumbleState& rumble = m_Rumble[static_cast<std::size_t>(slot)];
        if (rumble.remaining <= 0.0f) {
            continue;
        }
        rumble.remaining -= deltaSeconds;
        if (rumble.remaining <= 0.0f) {
            rumble = {};
            StopRumble(slot);
        }
    }
}

void Input::ApplyRumble(int slot) const {
#if defined(_WIN32)
    if (slot < 0 || slot >= kMaxGamepads) {
        return;
    }
    const RumbleState& rumble = m_Rumble[static_cast<std::size_t>(slot)];
    XINPUT_VIBRATION vibration{};
    vibration.wLeftMotorSpeed = static_cast<WORD>(std::lround(rumble.low * 65535.0f));
    vibration.wRightMotorSpeed = static_cast<WORD>(std::lround(rumble.high * 65535.0f));
    XInputSetState(static_cast<DWORD>(slot), &vibration);
#else
    (void)slot;
#endif
}

void Input::StopRumble(int slot) const {
#if defined(_WIN32)
    if (slot < 0 || slot >= kMaxGamepads) {
        return;
    }
    XINPUT_VIBRATION vibration{};
    XInputSetState(static_cast<DWORD>(slot), &vibration);
#else
    (void)slot;
#endif
}

void Input::OnChar(unsigned int codepoint) {
    if (codepoint < 32u || (codepoint >= 0xD800u && codepoint <= 0xDFFFu) || codepoint > 0x10FFFFu) {
        return;
    }
    if (codepoint < 0x80u) {
        m_Typed.push_back(static_cast<char>(codepoint));
    } else if (codepoint < 0x800u) {
        m_Typed.push_back(static_cast<char>(0xC0u | (codepoint >> 6)));
        m_Typed.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    } else if (codepoint < 0x10000u) {
        m_Typed.push_back(static_cast<char>(0xE0u | (codepoint >> 12)));
        m_Typed.push_back(static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)));
        m_Typed.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    } else {
        m_Typed.push_back(static_cast<char>(0xF0u | (codepoint >> 18)));
        m_Typed.push_back(static_cast<char>(0x80u | ((codepoint >> 12) & 0x3Fu)));
        m_Typed.push_back(static_cast<char>(0x80u | ((codepoint >> 6) & 0x3Fu)));
        m_Typed.push_back(static_cast<char>(0x80u | (codepoint & 0x3Fu)));
    }
}

void Input::OnScroll(double xoffset, double yoffset) {
    m_ScrollX += xoffset;
    m_ScrollY += yoffset;
    if (m_Events != nullptr) {
        m_Events->Enqueue(MouseScrolledEvent{xoffset, yoffset});
    }
}

void Input::OnKey(int key, int action, int mods) {
    if (m_Events == nullptr) {
        return;
    }
    const std::optional<Key> named = KeyFromCode(key);
    if (!named) {
        return;
    }
    if (action == GLFW_RELEASE) {
        m_Events->Enqueue(KeyReleasedEvent{*named, mods});
        return;
    }
    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        m_Events->Enqueue(KeyPressedEvent{*named, mods, action == GLFW_REPEAT});
    }
}

void Input::OnMouseButton(int button, int action, int mods) {
    if (m_Events == nullptr || !KnownMouse(button)) {
        return;
    }
    const MouseButton named = static_cast<MouseButton>(button);
    if (action == GLFW_PRESS) {
        m_Events->Enqueue(MouseButtonPressedEvent{named, mods});
    } else if (action == GLFW_RELEASE) {
        m_Events->Enqueue(MouseButtonReleasedEvent{named, mods});
    }
}

void Input::OnFocus(int focused) {
    if (m_Events == nullptr) {
        return;
    }
    m_Events->Enqueue(WindowFocusEvent{focused == GLFW_TRUE});
}

void Input::OnJoystick(int jid, int event) {
    std::vector<ConnectedPad> next = m_Pads;
    std::erase_if(next, [jid](const ConnectedPad& pad) { return pad.id == jid; });
    if (event == GLFW_CONNECTED && glfwJoystickPresent(jid) == GLFW_TRUE && glfwJoystickIsGamepad(jid) == GLFW_TRUE) {
        const char* name = glfwGetGamepadName(jid);
        next.push_back(ConnectedPad{jid, name != nullptr ? name : ""});
        std::sort(next.begin(), next.end(), [](const ConnectedPad& a, const ConnectedPad& b) { return a.id < b.id; });
    }
    PublishPads(std::move(next), m_Events);
}

void Input::EmitFrameEvents(EventBus& events) {
    double x = 0.0;
    double y = 0.0;
    GetMousePosition(x, y);
    if (m_HasMouse && (x != m_LastMouseX || y != m_LastMouseY)) {
        events.Enqueue(MouseMovedEvent{x, y});
    }
    m_HasMouse = true;
    m_LastMouseX = x;
    m_LastMouseY = y;
    PublishPads(EnumerateGamepads(), &events);

    const double now = glfwGetTime();
    if (m_LastRumbleTime >= 0.0) {
        UpdateRumble(static_cast<float>(now - m_LastRumbleTime));
    }
    m_LastRumbleTime = now;
}

void Input::PublishPads(std::vector<ConnectedPad> next, EventBus* events) {
    if (events != nullptr) {
        for (const PadChange& change : DiffGamepadConnections(m_Pads, next)) {
            events->Enqueue(GamepadConnectionEvent{change.id, change.connected, change.name});
        }
    }
    m_Pads = std::move(next);
}

}  // namespace hyko

#pragma once

#include "hyko/EventBus.h"
#include "hyko/Input.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hyko {

// Sticks below this are zero unless a binding sets its own deadzone.
inline constexpr float kDefaultDeadzone = 0.15f;

// Which devices feed actions this frame. Window and key events still dispatch.
struct InputGate {
    bool keyboard = true;
    bool mouseButtons = true;
    bool gamepad = true;
};

class ActionMap {
public:
    enum class Control { Key, Mouse, PadButton, PadAxis };

    struct Binding {
        Control control = Control::Key;
        int code = 0;
        float scale = 1.0f;
        float deadzone = kDefaultDeadzone;
    };

    struct Action {
        std::string name;
        std::vector<Binding> bindings;
        float value = 0.0f;
        bool held = false;
        bool pressed = false;
        bool released = false;
    };

    bool Load(const std::filesystem::path& path);
    bool Save(const std::filesystem::path& path) const;
    void Clear();
    // Adds ui_left, ui_right, ui_up, ui_down, ui_submit, and ui_click when those names are absent.
    void EnsureUiDefaults();

    // Samples actions, then enqueues press and release events. Does not dispatch.
    void Update(const InputSnapshot& snapshot, EventBus& events);

    bool IsActionHeld(std::string_view name) const;
    bool IsActionPressed(std::string_view name) const;
    bool IsActionReleased(std::string_view name) const;
    float ActionValue(std::string_view name) const;

    std::vector<Action>& Actions() { return m_Actions; }
    const std::vector<Action>& Actions() const { return m_Actions; }
    bool AddAction(std::string name);
    bool RemoveAction(std::string_view name);
    bool RenameAction(std::string_view oldName, std::string newName);

private:
    const Action* Find(std::string_view name) const;

    std::vector<Action> m_Actions;
};

// After glfwPollEvents: mouse motion, gamepad scan, action edges, then Dispatch.
void PumpInput(Input& input, ActionMap& actions, EventBus& events, InputGate gate = {});

}  // namespace hyko

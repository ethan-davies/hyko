#include "hyko/ActionMap.h"

#include "hyko/Events.h"
#include "hyko/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <optional>
#include <utility>

namespace hyko {

namespace {

using json = nlohmann::json;

// GLFW triggers rest at -1 and reach +1 when pressed.
float ApplyTrigger(float raw, float deadzone) {
    const float pressed = std::clamp((raw + 1.0f) * 0.5f, 0.0f, 1.0f);
    if (pressed < deadzone || deadzone >= 1.0f) {
        return 0.0f;
    }
    return (pressed - deadzone) / (1.0f - deadzone);
}

float ApplyRadialStick(float rawX, float rawY, int axisCode, float deadzone) {
    const float magnitude = std::sqrt(rawX * rawX + rawY * rawY);
    if (magnitude < deadzone || deadzone >= 1.0f || magnitude <= 0.00001f) {
        return 0.0f;
    }
    const float scaled = (magnitude - deadzone) / (1.0f - deadzone);
    const float axis = (axisCode == static_cast<int>(GamepadAxis::LeftX) || axisCode == static_cast<int>(GamepadAxis::RightX))
        ? rawX
        : rawY;
    return (axis / magnitude) * scaled;
}

bool Nearly(float value, float target) {
    return std::abs(value - target) <= 0.0001f;
}

bool KeyDown(const InputSnapshot& snapshot, int code) {
    if (code < 0 || code >= kKeySlotCount) {
        return false;
    }
    return snapshot.keys[static_cast<std::size_t>(code)];
}

bool MouseDown(const InputSnapshot& snapshot, int code) {
    if (code < 0 || code >= kMouseButtonCount) {
        return false;
    }
    return snapshot.mouse[static_cast<std::size_t>(code)];
}

const GamepadSnapshot* ResolvePad(const InputSnapshot& snapshot, int padSlot) {
    if (padSlot >= 0) {
        if (padSlot >= kMaxGamepads) {
            return nullptr;
        }
        const GamepadSnapshot& pad = snapshot.pads[static_cast<std::size_t>(padSlot)];
        return pad.connected ? &pad : nullptr;
    }
    for (const GamepadSnapshot& pad : snapshot.pads) {
        if (pad.connected) {
            return &pad;
        }
    }
    return nullptr;
}

bool PadButtonDown(const InputSnapshot& snapshot, int code, int padSlot) {
    const GamepadSnapshot* pad = ResolvePad(snapshot, padSlot);
    if (pad == nullptr || code < 0 || code >= kGamepadButtonCount) {
        return false;
    }
    return pad->buttons[static_cast<std::size_t>(code)];
}

float PadAxisValue(const InputSnapshot& snapshot, int code, float deadzone, int padSlot) {
    const GamepadSnapshot* pad = ResolvePad(snapshot, padSlot);
    if (pad == nullptr || code < 0 || code >= kGamepadAxisCount) {
        return 0.0f;
    }
    if (code == static_cast<int>(GamepadAxis::LeftTrigger) || code == static_cast<int>(GamepadAxis::RightTrigger)) {
        return ApplyTrigger(pad->axes[static_cast<std::size_t>(code)], deadzone);
    }

    float rawX = 0.0f;
    float rawY = 0.0f;
    if (code == static_cast<int>(GamepadAxis::LeftX) || code == static_cast<int>(GamepadAxis::LeftY)) {
        rawX = pad->axes[static_cast<std::size_t>(GamepadAxis::LeftX)];
        rawY = pad->axes[static_cast<std::size_t>(GamepadAxis::LeftY)];
    } else {
        rawX = pad->axes[static_cast<std::size_t>(GamepadAxis::RightX)];
        rawY = pad->axes[static_cast<std::size_t>(GamepadAxis::RightY)];
    }
    return ApplyRadialStick(rawX, rawY, code, deadzone);
}

bool ParseBinding(const json& entry, const std::string& actionName, const std::filesystem::path& path, ActionMap::Binding& binding) {
    const bool hasKey = entry.contains("key");
    const bool hasMouse = entry.contains("mouseButton");
    const bool hasButton = entry.contains("padButton");
    const bool hasAxis = entry.contains("padAxis");
    const int controls = static_cast<int>(hasKey) + static_cast<int>(hasMouse) + static_cast<int>(hasButton) +
        static_cast<int>(hasAxis);
    if (controls != 1) {
        Error("A binding for '{}' in {} needs one control", actionName, path.generic_string());
        return false;
    }

    if (hasKey) {
        if (!entry["key"].is_string()) {
            Error("A key binding for '{}' in {} is not a name", actionName, path.generic_string());
            return false;
        }
        const std::optional<Key> key = FindKey(entry["key"].get<std::string>());
        if (!key) {
            Error("Unknown key '{}' in {}", entry["key"].get<std::string>(), path.generic_string());
            return false;
        }
        binding.control = ActionMap::Control::Key;
        binding.code = static_cast<int>(*key);
    } else if (hasMouse) {
        if (!entry["mouseButton"].is_string()) {
            Error("A mouse binding for '{}' in {} is not a name", actionName, path.generic_string());
            return false;
        }
        const std::optional<MouseButton> button = FindMouseButton(entry["mouseButton"].get<std::string>());
        if (!button) {
            Error("Unknown mouse button '{}' in {}", entry["mouseButton"].get<std::string>(), path.generic_string());
            return false;
        }
        binding.control = ActionMap::Control::Mouse;
        binding.code = static_cast<int>(*button);
    } else if (hasButton) {
        if (!entry["padButton"].is_string()) {
            Error("A gamepad binding for '{}' in {} is not a name", actionName, path.generic_string());
            return false;
        }
        const std::optional<GamepadButton> button = FindGamepadButton(entry["padButton"].get<std::string>());
        if (!button) {
            Error("Unknown gamepad button '{}' in {}", entry["padButton"].get<std::string>(), path.generic_string());
            return false;
        }
        binding.control = ActionMap::Control::PadButton;
        binding.code = static_cast<int>(*button);
    } else {
        if (!entry["padAxis"].is_string()) {
            Error("A gamepad axis for '{}' in {} is not a name", actionName, path.generic_string());
            return false;
        }
        const std::optional<GamepadAxis> axis = FindGamepadAxis(entry["padAxis"].get<std::string>());
        if (!axis) {
            Error("Unknown gamepad axis '{}' in {}", entry["padAxis"].get<std::string>(), path.generic_string());
            return false;
        }
        binding.control = ActionMap::Control::PadAxis;
        binding.code = static_cast<int>(*axis);
    }

    if (entry.contains("scale")) {
        if (!entry["scale"].is_number()) {
            Error("Scale for '{}' in {} is not a number", actionName, path.generic_string());
            return false;
        }
        binding.scale = entry["scale"].get<float>();
    }
    if (entry.contains("deadzone")) {
        if (binding.control != ActionMap::Control::PadAxis || !entry["deadzone"].is_number()) {
            Error("Deadzone for '{}' in {} is not valid", actionName, path.generic_string());
            return false;
        }
        binding.deadzone = entry["deadzone"].get<float>();
        if (binding.deadzone < 0.0f || binding.deadzone >= 1.0f) {
            Error("Deadzone for '{}' in {} must be in [0, 1)", actionName, path.generic_string());
            return false;
        }
    }
    if (entry.contains("padSlot")) {
        if ((binding.control != ActionMap::Control::PadButton && binding.control != ActionMap::Control::PadAxis) ||
            !entry["padSlot"].is_number_integer()) {
            Error("padSlot for '{}' in {} is not valid", actionName, path.generic_string());
            return false;
        }
        binding.padSlot = entry["padSlot"].get<int>();
        if (binding.padSlot < -1 || binding.padSlot >= kMaxGamepads) {
            Error("padSlot for '{}' in {} must be in [-1, {})", actionName, path.generic_string(), kMaxGamepads);
            return false;
        }
    }
    return true;
}

json WriteBinding(const ActionMap::Binding& binding) {
    json entry = json::object();
    switch (binding.control) {
    case ActionMap::Control::Key:
        entry["key"] = std::string(KeyName(static_cast<Key>(binding.code)));
        break;
    case ActionMap::Control::Mouse:
        entry["mouseButton"] = std::string(MouseButtonName(static_cast<MouseButton>(binding.code)));
        break;
    case ActionMap::Control::PadButton:
        entry["padButton"] = std::string(GamepadButtonName(static_cast<GamepadButton>(binding.code)));
        break;
    case ActionMap::Control::PadAxis:
        entry["padAxis"] = std::string(GamepadAxisName(static_cast<GamepadAxis>(binding.code)));
        break;
    }
    if (!Nearly(binding.scale, 1.0f)) {
        entry["scale"] = binding.scale;
    }
    if (binding.control == ActionMap::Control::PadAxis && !Nearly(binding.deadzone, kDefaultDeadzone)) {
        entry["deadzone"] = binding.deadzone;
    }
    if ((binding.control == ActionMap::Control::PadButton || binding.control == ActionMap::Control::PadAxis) &&
        binding.padSlot >= 0) {
        entry["padSlot"] = binding.padSlot;
    }
    return entry;
}

}  // namespace

const ActionMap::Action* ActionMap::Find(std::string_view name) const {
    for (const Action& action : m_Actions) {
        if (action.name == name) {
            return &action;
        }
    }
    return nullptr;
}

bool ActionMap::Load(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        Error("Could not read {}", path.generic_string());
        return false;
    }

    json document;
    try {
        document = json::parse(in);
    } catch (const json::exception& ex) {
        Error("Could not read {}: {}", path.generic_string(), ex.what());
        return false;
    }
    if (!document.is_object() || !document.contains("version") || !document["version"].is_number_integer() ||
        document["version"].get<int>() != 1 || !document.contains("actions") || !document["actions"].is_object()) {
        Error("{} is not an input map", path.generic_string());
        return false;
    }

    std::vector<Action> loaded;
    for (auto it = document["actions"].begin(); it != document["actions"].end(); ++it) {
        if (!it.value().is_array()) {
            Error("Action '{}' in {} is not a binding list", it.key(), path.generic_string());
            return false;
        }
        Action action;
        action.name = it.key();
        if (action.name.empty()) {
            Error("An action in {} has no name", path.generic_string());
            return false;
        }
        for (const json& entry : it.value()) {
            if (!entry.is_object()) {
                Error("A binding for '{}' in {} is not an object", action.name, path.generic_string());
                return false;
            }
            Binding binding;
            if (!ParseBinding(entry, action.name, path, binding)) {
                return false;
            }
            action.bindings.push_back(binding);
        }
        loaded.push_back(std::move(action));
    }

    m_Actions = std::move(loaded);
    return true;
}

void ActionMap::EnsureUiDefaults() {
    const auto add = [&](const char* name, std::vector<Binding> bindings) {
        if (Find(name) != nullptr) {
            return;
        }
        Action action;
        action.name = name;
        action.bindings = std::move(bindings);
        m_Actions.push_back(std::move(action));
    };
    const auto key = [](Key code, float scale = 1.0f) {
        Binding binding;
        binding.control = Control::Key;
        binding.code = static_cast<int>(code);
        binding.scale = scale;
        return binding;
    };
    const auto mouse = [](MouseButton button) {
        Binding binding;
        binding.control = Control::Mouse;
        binding.code = static_cast<int>(button);
        return binding;
    };
    const auto pad = [](GamepadButton button) {
        Binding binding;
        binding.control = Control::PadButton;
        binding.code = static_cast<int>(button);
        return binding;
    };
    const auto axis = [](GamepadAxis code, float scale) {
        Binding binding;
        binding.control = Control::PadAxis;
        binding.code = static_cast<int>(code);
        binding.scale = scale;
        binding.deadzone = 0.5f;
        return binding;
    };

    add("ui_left", {key(Key::Left), pad(GamepadButton::DpadLeft), axis(GamepadAxis::LeftX, -1.0f)});
    add("ui_right", {key(Key::Right), pad(GamepadButton::DpadRight), axis(GamepadAxis::LeftX, 1.0f)});
    add("ui_up", {key(Key::Up), pad(GamepadButton::DpadUp), axis(GamepadAxis::LeftY, -1.0f)});
    add("ui_down", {key(Key::Down), pad(GamepadButton::DpadDown), axis(GamepadAxis::LeftY, 1.0f)});
    add("ui_submit", {key(Key::Enter), pad(GamepadButton::A)});
    add("ui_click", {mouse(MouseButton::Left)});
    add("ui_cancel", {key(Key::Escape), pad(GamepadButton::B)});
    add("ui_tab", {key(Key::Tab)});
}

bool ActionMap::Save(const std::filesystem::path& path) const {
    json actions = json::object();
    for (const Action& action : m_Actions) {
        json bindings = json::array();
        for (const Binding& binding : action.bindings) {
            bindings.push_back(WriteBinding(binding));
        }
        actions[action.name] = std::move(bindings);
    }

    const json document = {{"version", 1}, {"actions", std::move(actions)}};
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        Error("Could not write {}", path.generic_string());
        return false;
    }
    out << document.dump(2) << '\n';
    if (!out) {
        Error("Could not write {}", path.generic_string());
        return false;
    }
    return true;
}

bool ActionMap::LoadOverrides(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }

    json document;
    try {
        document = json::parse(in);
    } catch (const json::exception& ex) {
        Error("Could not read {}: {}", path.generic_string(), ex.what());
        return false;
    }
    if (!document.is_object() || !document.contains("version") || !document["version"].is_number_integer() ||
        document["version"].get<int>() != 1 || !document.contains("actions") || !document["actions"].is_object()) {
        Error("{} is not an input override map", path.generic_string());
        return false;
    }

    for (auto it = document["actions"].begin(); it != document["actions"].end(); ++it) {
        if (!it.value().is_array()) {
            Error("Action '{}' in {} is not a binding list", it.key(), path.generic_string());
            return false;
        }
        Action* action = nullptr;
        for (Action& candidate : m_Actions) {
            if (candidate.name == it.key()) {
                action = &candidate;
                break;
            }
        }
        if (action == nullptr) {
            Action created;
            created.name = it.key();
            m_Actions.push_back(std::move(created));
            action = &m_Actions.back();
        }

        std::vector<Binding> bindings;
        for (const json& entry : it.value()) {
            if (!entry.is_object()) {
                Error("A binding for '{}' in {} is not an object", action->name, path.generic_string());
                return false;
            }
            Binding binding;
            if (!ParseBinding(entry, action->name, path, binding)) {
                return false;
            }
            bindings.push_back(binding);
        }
        action->bindings = std::move(bindings);
    }
    return true;
}

bool ActionMap::SaveOverrides(const std::filesystem::path& path) const {
    return Save(path);
}

void ActionMap::Clear() {
    m_Actions.clear();
}

void ActionMap::Update(const InputSnapshot& snapshot, EventBus& events) {
    for (Action& action : m_Actions) {
        float digital = 0.0f;
        float axisValue = 0.0f;
        float axisAbs = 0.0f;
        bool anyAxis = false;
        for (const Binding& binding : action.bindings) {
            switch (binding.control) {
            case Control::Key:
                if (KeyDown(snapshot, binding.code)) {
                    digital += binding.scale;
                }
                break;
            case Control::Mouse:
                if (MouseDown(snapshot, binding.code)) {
                    digital += binding.scale;
                }
                break;
            case Control::PadButton:
                if (PadButtonDown(snapshot, binding.code, binding.padSlot)) {
                    digital += binding.scale;
                }
                break;
            case Control::PadAxis: {
                const float contribution =
                    PadAxisValue(snapshot, binding.code, binding.deadzone, binding.padSlot) * binding.scale;
                if (!anyAxis || std::abs(contribution) > axisAbs) {
                    anyAxis = true;
                    axisValue = contribution;
                    axisAbs = std::abs(contribution);
                }
                break;
            }
            }
        }
        digital = std::clamp(digital, -1.0f, 1.0f);
        const float value = anyAxis && axisAbs > std::abs(digital) ? axisValue : digital;
        const bool held = value != 0.0f;
        action.pressed = held && !action.held;
        action.released = !held && action.held;
        action.held = held;
        action.value = value;
        if (action.pressed) {
            events.Enqueue(ActionPressedEvent{action.name, value});
        }
        if (action.released) {
            events.Enqueue(ActionReleasedEvent{action.name});
        }
    }
}

bool ActionMap::IsActionHeld(std::string_view name) const {
    const Action* action = Find(name);
    return action != nullptr && action->held;
}

bool ActionMap::IsActionPressed(std::string_view name) const {
    const Action* action = Find(name);
    return action != nullptr && action->pressed;
}

bool ActionMap::IsActionReleased(std::string_view name) const {
    const Action* action = Find(name);
    return action != nullptr && action->released;
}

float ActionMap::ActionValue(std::string_view name) const {
    const Action* action = Find(name);
    return action != nullptr ? action->value : 0.0f;
}

bool ActionMap::AddAction(std::string name) {
    if (name.empty() || Find(name) != nullptr) {
        return false;
    }
    Action action;
    action.name = std::move(name);
    m_Actions.push_back(std::move(action));
    return true;
}

bool ActionMap::RemoveAction(std::string_view name) {
    const auto it = std::find_if(m_Actions.begin(), m_Actions.end(), [&](const Action& action) {
        return action.name == name;
    });
    if (it == m_Actions.end()) {
        return false;
    }
    m_Actions.erase(it);
    return true;
}

bool ActionMap::RenameAction(std::string_view oldName, std::string newName) {
    if (newName.empty()) {
        return false;
    }
    if (oldName == newName) {
        return true;
    }
    if (Find(newName) != nullptr) {
        return false;
    }
    for (Action& action : m_Actions) {
        if (action.name == oldName) {
            action.name = std::move(newName);
            return true;
        }
    }
    return false;
}

bool ActionMap::ClearBindings(std::string_view name) {
    for (Action& action : m_Actions) {
        if (action.name == name) {
            action.bindings.clear();
            return true;
        }
    }
    return false;
}

bool ActionMap::AddBinding(std::string_view name, Binding binding) {
    for (Action& action : m_Actions) {
        if (action.name == name) {
            action.bindings.push_back(std::move(binding));
            return true;
        }
    }
    return false;
}

void PumpInput(Input& input, ActionMap& actions, EventBus& events, InputGate gate) {
    input.EmitFrameEvents(events);
    InputSnapshot snapshot = input.Capture();
    if (!gate.keyboard) {
        snapshot.keys.fill(false);
    }
    if (!gate.mouseButtons) {
        snapshot.mouse.fill(false);
    }
    if (!gate.gamepad) {
        snapshot.pads = {};
    }
    actions.Update(snapshot, events);
    events.Dispatch();
}

}  // namespace hyko

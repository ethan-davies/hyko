#include "tools/InputEditor.h"

#include "EditorUtil.h"

#include "hyko/Log.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

const char* ControlTypeName(hyko::ActionMap::Control control) {
    switch (control) {
    case hyko::ActionMap::Control::Key:
        return "Key";
    case hyko::ActionMap::Control::Mouse:
        return "Mouse";
    case hyko::ActionMap::Control::PadButton:
        return "Gamepad Button";
    case hyko::ActionMap::Control::PadAxis:
        return "Gamepad Axis";
    }
    return "Key";
}

std::string BindingControlLabel(const hyko::ActionMap::Binding& binding) {
    switch (binding.control) {
    case hyko::ActionMap::Control::Key: {
        const std::string_view name = hyko::KeyName(static_cast<hyko::Key>(binding.code));
        return name.empty() ? std::string("Unknown") : std::string(name);
    }
    case hyko::ActionMap::Control::Mouse: {
        const std::string_view name = hyko::MouseButtonName(static_cast<hyko::MouseButton>(binding.code));
        return name.empty() ? std::string("Unknown") : std::string(name);
    }
    case hyko::ActionMap::Control::PadButton: {
        const std::string_view name = hyko::GamepadButtonName(static_cast<hyko::GamepadButton>(binding.code));
        return name.empty() ? std::string("Unknown") : std::string(name);
    }
    case hyko::ActionMap::Control::PadAxis: {
        const std::string_view name = hyko::GamepadAxisName(static_cast<hyko::GamepadAxis>(binding.code));
        return name.empty() ? std::string("Unknown") : std::string(name);
    }
    }
    return "Unknown";
}

float EvaluateActionLive(const hyko::ActionMap::Action& action, const hyko::InputSnapshot& snapshot) {
    float digital = 0.0f;
    float axisValue = 0.0f;
    float axisAbs = 0.0f;
    bool anyAxis = false;
    for (const hyko::ActionMap::Binding& binding : action.bindings) {
        switch (binding.control) {
        case hyko::ActionMap::Control::Key:
            if (binding.code >= 0 && binding.code < hyko::kKeySlotCount &&
                snapshot.keys[static_cast<std::size_t>(binding.code)]) {
                digital += binding.scale;
            }
            break;
        case hyko::ActionMap::Control::Mouse:
            if (binding.code >= 0 && binding.code < hyko::kMouseButtonCount &&
                snapshot.mouse[static_cast<std::size_t>(binding.code)]) {
                digital += binding.scale;
            }
            break;
        case hyko::ActionMap::Control::PadButton: {
            const hyko::GamepadSnapshot* pad = nullptr;
            if (binding.padSlot >= 0 && binding.padSlot < hyko::kMaxGamepads) {
                pad = snapshot.pads[static_cast<std::size_t>(binding.padSlot)].connected
                    ? &snapshot.pads[static_cast<std::size_t>(binding.padSlot)]
                    : nullptr;
            } else {
                for (const hyko::GamepadSnapshot& candidate : snapshot.pads) {
                    if (candidate.connected) {
                        pad = &candidate;
                        break;
                    }
                }
            }
            if (pad != nullptr && binding.code >= 0 && binding.code < hyko::kGamepadButtonCount &&
                pad->buttons[static_cast<std::size_t>(binding.code)]) {
                digital += binding.scale;
            }
            break;
        }
        case hyko::ActionMap::Control::PadAxis: {
            const hyko::GamepadSnapshot* pad = nullptr;
            if (binding.padSlot >= 0 && binding.padSlot < hyko::kMaxGamepads) {
                pad = snapshot.pads[static_cast<std::size_t>(binding.padSlot)].connected
                    ? &snapshot.pads[static_cast<std::size_t>(binding.padSlot)]
                    : nullptr;
            } else {
                for (const hyko::GamepadSnapshot& candidate : snapshot.pads) {
                    if (candidate.connected) {
                        pad = &candidate;
                        break;
                    }
                }
            }
            if (pad == nullptr || binding.code < 0 || binding.code >= hyko::kGamepadAxisCount) {
                break;
            }
            float cooked = 0.0f;
            if (binding.code == static_cast<int>(hyko::GamepadAxis::LeftTrigger) ||
                binding.code == static_cast<int>(hyko::GamepadAxis::RightTrigger)) {
                const float raw = pad->axes[static_cast<std::size_t>(binding.code)];
                const float pressed = std::clamp((raw + 1.0f) * 0.5f, 0.0f, 1.0f);
                if (pressed >= binding.deadzone && binding.deadzone < 1.0f) {
                    cooked = (pressed - binding.deadzone) / (1.0f - binding.deadzone);
                }
            } else {
                const float rawX = (binding.code == static_cast<int>(hyko::GamepadAxis::LeftX) ||
                                       binding.code == static_cast<int>(hyko::GamepadAxis::LeftY))
                    ? pad->axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftX)]
                    : pad->axes[static_cast<std::size_t>(hyko::GamepadAxis::RightX)];
                const float rawY = (binding.code == static_cast<int>(hyko::GamepadAxis::LeftX) ||
                                       binding.code == static_cast<int>(hyko::GamepadAxis::LeftY))
                    ? pad->axes[static_cast<std::size_t>(hyko::GamepadAxis::LeftY)]
                    : pad->axes[static_cast<std::size_t>(hyko::GamepadAxis::RightY)];
                const float mag = std::sqrt(rawX * rawX + rawY * rawY);
                if (mag >= binding.deadzone && binding.deadzone < 1.0f && mag > 0.00001f) {
                    const float scaled = (mag - binding.deadzone) / (1.0f - binding.deadzone);
                    const float axis = (binding.code == static_cast<int>(hyko::GamepadAxis::LeftX) ||
                                           binding.code == static_cast<int>(hyko::GamepadAxis::RightX))
                        ? rawX
                        : rawY;
                    cooked = (axis / mag) * scaled;
                }
            }
            const float contribution = cooked * binding.scale;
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
    return anyAxis && axisAbs > std::abs(digital) ? axisValue : digital;
}

}  // namespace

InputEditor::InputEditor(hyko::ActionMap& actions, hyko::Input& input)
    : m_Actions(&actions)
    , m_Input(&input) {}

void InputEditor::SetInputPath(const std::filesystem::path& path) {
    m_Path = path;
    m_Dirty = false;
    m_ListeningBinding = -1;
    m_SelectedAction.clear();
    m_RenameTarget.clear();
    m_Status.clear();
}

bool InputEditor::Save() {
    if (m_Actions == nullptr || m_Path.empty()) {
        return false;
    }
    if (!m_Actions->Save(m_Path)) {
        m_Status = "Failed to save input.json";
        return false;
    }
    m_Dirty = false;
    m_Status = "Saved " + m_Path.filename().string();
    hyko::Info("Saved input map {}", m_Path.generic_string());
    return true;
}

bool InputEditor::Reload() {
    if (m_Actions == nullptr || m_Path.empty()) {
        return false;
    }
    m_ListeningBinding = -1;
    if (!m_Actions->Load(m_Path)) {
        m_Status = "Failed to reload input.json";
        return false;
    }
    m_Dirty = false;
    m_Status = "Reloaded from disk";
    return true;
}

void InputEditor::Draw() {
    m_Focused = false;
    if (!m_Open) {
        m_ListeningBinding = -1;
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 120.0f, viewport->Pos.y + 90.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(820.0f, 540.0f), ImGuiCond_FirstUseEver);

    const std::string title = "Input Map###HykoInputEditor";
    if (!ImGui::Begin(title.c_str(), &m_Open, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }
    m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    if (m_Path.empty()) {
        ImGui::TextDisabled("Open a project to edit input bindings (input.json).");
        ImGui::End();
        return;
    }

    const hyko::InputSnapshot snapshot = m_Input != nullptr ? m_Input->Capture() : hyko::InputSnapshot{};

    if (ImGui::Button("Reload")) {
        Reload();
    }
    ImGui::SameLine();
    int connectedPads = 0;
    for (int slot = 0; slot < hyko::kMaxGamepads; ++slot) {
        if (snapshot.pads[static_cast<std::size_t>(slot)].connected) {
            if (connectedPads == 0) {
                ImGui::TextColored(
                    ImVec4(0.45f, 0.88f, 0.50f, 1.0f),
                    "Gamepad %d: %s",
                    slot,
                    snapshot.pads[static_cast<std::size_t>(slot)].name.c_str());
            } else {
                ImGui::SameLine();
                ImGui::TextColored(
                    ImVec4(0.45f, 0.88f, 0.50f, 1.0f),
                    "| %d: %s",
                    slot,
                    snapshot.pads[static_cast<std::size_t>(slot)].name.c_str());
            }
            ++connectedPads;
        }
    }
    if (connectedPads == 0) {
        ImGui::TextDisabled("Gamepad: not connected");
    }

    if (!m_Status.empty()) {
        ImGui::SameLine();
        ImGui::TextDisabled("| %s", m_Status.c_str());
    } else {
        ImGui::SameLine();
        ImGui::TextDisabled("| Changes auto-save to input.json");
    }
    ImGui::Separator();

    ImGui::BeginChild("InputActionList", ImVec2(230.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawActionList();
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("InputActionDetails", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders);
    DrawActionDetails(snapshot);
    ImGui::EndChild();

    if (m_Dirty && !ImGui::IsAnyItemActive()) {
        Save();
    }

    ImGui::End();
}

void InputEditor::DrawActionList() {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##action-filter", "Filter actions...", m_Filter, sizeof(m_Filter));
    const std::string filter = LowerCopy(m_Filter);

    ImGui::BeginChild("ActionScroll", ImVec2(0.0f, -ImGui::GetFrameHeightWithSpacing() * 2.2f), ImGuiChildFlags_None);
    auto& actions = m_Actions->Actions();
    if (m_SelectedAction.empty() && !actions.empty()) {
        m_SelectedAction = actions.front().name;
    }

    for (const hyko::ActionMap::Action& action : actions) {
        if (!filter.empty() && LowerCopy(action.name).find(filter) == std::string::npos) {
            continue;
        }
        const bool selected = action.name == m_SelectedAction;
        std::string label = action.name + " (" + std::to_string(action.bindings.size()) + ")###" + action.name;
        if (ImGui::Selectable(label.c_str(), selected)) {
            if (m_SelectedAction != action.name) {
                m_SelectedAction = action.name;
                m_ListeningBinding = -1;
            }
        }
    }
    ImGui::EndChild();

    ImGui::Separator();
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool submitted = ImGui::InputTextWithHint(
        "##new-action",
        "New action name",
        m_NewActionName,
        sizeof(m_NewActionName),
        ImGuiInputTextFlags_EnterReturnsTrue);
    if ((ImGui::Button("Add Action", ImVec2(-FLT_MIN, 0.0f)) || submitted) && m_NewActionName[0] != '\0') {
        const std::string name(m_NewActionName);
        if (m_Actions->AddAction(name)) {
            m_SelectedAction = name;
            m_NewActionName[0] = '\0';
            m_Dirty = true;
            m_ListeningBinding = -1;
            m_Status = "Added action '" + name + "'";
        } else {
            m_Status = "Action '" + name + "' already exists";
        }
    }
}

void InputEditor::PollListen(hyko::ActionMap::Action& action, const hyko::InputSnapshot& snapshot) {
    if (m_ListeningBinding < 0 || m_ListeningBinding >= static_cast<int>(action.bindings.size())) {
        m_ListeningBinding = -1;
        return;
    }
    if (snapshot.keys[static_cast<std::size_t>(hyko::Key::Escape)] &&
        !m_ListenBaseline.keys[static_cast<std::size_t>(hyko::Key::Escape)]) {
        m_ListeningBinding = -1;
        m_Status = "Cancelled binding capture";
        return;
    }

    hyko::ActionMap::Binding& binding = action.bindings[static_cast<std::size_t>(m_ListeningBinding)];
    for (const hyko::NamedKey& entry : hyko::AllKeys()) {
        const std::size_t idx = static_cast<std::size_t>(entry.key);
        if (idx < hyko::kKeySlotCount && snapshot.keys[idx] && !m_ListenBaseline.keys[idx]) {
            binding.control = hyko::ActionMap::Control::Key;
            binding.code = static_cast<int>(entry.key);
            m_ListeningBinding = -1;
            m_Dirty = true;
            m_Status = "Bound to key " + std::string(entry.name);
            return;
        }
    }
    for (int slot = 0; slot < hyko::kMaxGamepads; ++slot) {
        const hyko::GamepadSnapshot& pad = snapshot.pads[static_cast<std::size_t>(slot)];
        const hyko::GamepadSnapshot& baseline = m_ListenBaseline.pads[static_cast<std::size_t>(slot)];
        if (!pad.connected) {
            continue;
        }
        for (const hyko::NamedGamepadButton& entry : hyko::AllGamepadButtons()) {
            const std::size_t idx = static_cast<std::size_t>(entry.button);
            if (idx < hyko::kGamepadButtonCount && pad.buttons[idx] && !baseline.buttons[idx]) {
                binding.control = hyko::ActionMap::Control::PadButton;
                binding.code = static_cast<int>(entry.button);
                binding.padSlot = slot;
                m_ListeningBinding = -1;
                m_Dirty = true;
                m_Status = "Bound to gamepad " + std::string(entry.name) + " (slot " + std::to_string(slot) + ")";
                return;
            }
        }
        for (const hyko::NamedGamepadAxis& entry : hyko::AllGamepadAxes()) {
            const std::size_t idx = static_cast<std::size_t>(entry.axis);
            if (idx >= hyko::kGamepadAxisCount) {
                continue;
            }
            const float delta = std::abs(pad.axes[idx] - baseline.axes[idx]);
            if (delta > 0.45f) {
                binding.control = hyko::ActionMap::Control::PadAxis;
                binding.code = static_cast<int>(entry.axis);
                binding.padSlot = slot;
                m_ListeningBinding = -1;
                m_Dirty = true;
                m_Status = "Bound to axis " + std::string(entry.name) + " (slot " + std::to_string(slot) + ")";
                return;
            }
        }
    }
}

void InputEditor::DrawActionDetails(const hyko::InputSnapshot& snapshot) {
    auto& actions = m_Actions->Actions();
    hyko::ActionMap::Action* selected = nullptr;
    for (hyko::ActionMap::Action& action : actions) {
        if (action.name == m_SelectedAction) {
            selected = &action;
            break;
        }
    }
    if (selected == nullptr) {
        ImGui::TextDisabled("Select an action on the left, or create a new one.");
        return;
    }

    if (m_RenameTarget != selected->name) {
        m_RenameTarget = selected->name;
        std::snprintf(m_RenameBuffer, sizeof(m_RenameBuffer), "%s", selected->name.c_str());
    }

    ImGui::TextUnformatted("Action Name");
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 110.0f);
    const bool renamed = ImGui::InputText(
        "##rename-action",
        m_RenameBuffer,
        sizeof(m_RenameBuffer),
        ImGuiInputTextFlags_EnterReturnsTrue);
    if (renamed || ImGui::IsItemDeactivatedAfterEdit()) {
        const std::string next(m_RenameBuffer);
        if (!next.empty() && next != selected->name) {
            if (m_Actions->RenameAction(selected->name, next)) {
                m_SelectedAction = next;
                m_RenameTarget = next;
                m_Dirty = true;
                m_Status = "Renamed action to '" + next + "'";
            } else {
                std::snprintf(m_RenameBuffer, sizeof(m_RenameBuffer), "%s", selected->name.c_str());
                m_Status = "Action name '" + next + "' is already in use";
            }
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete Action", ImVec2(-FLT_MIN, 0.0f))) {
        const std::string removed = selected->name;
        m_Actions->RemoveAction(removed);
        m_SelectedAction.clear();
        m_RenameTarget.clear();
        m_ListeningBinding = -1;
        m_Dirty = true;
        m_Status = "Removed action '" + removed + "'";
        return;
    }

    const float liveValue = EvaluateActionLive(*selected, snapshot);
    ImGui::Spacing();
    ImGui::Text("Live value: %.2f%s", static_cast<double>(liveValue), liveValue != 0.0f ? "  (active)" : "");
    ImGui::ProgressBar(std::clamp((liveValue + 1.0f) * 0.5f, 0.0f, 1.0f), ImVec2(-FLT_MIN, 6.0f), "");

    PollListen(*selected, snapshot);

    ImGui::SeparatorText("Bindings");
    if (m_ListeningBinding >= 0) {
        ImGui::TextColored(
            ImVec4(0.95f, 0.80f, 0.30f, 1.0f),
            "Press a key, gamepad button, or move a stick... (Escape to cancel)");
    }

    for (int index = 0; index < static_cast<int>(selected->bindings.size()); ++index) {
        hyko::ActionMap::Binding& binding = selected->bindings[static_cast<std::size_t>(index)];
        ImGui::PushID(index);

        ImGui::SetNextItemWidth(135.0f);
        if (ImGui::BeginCombo("##type", ControlTypeName(binding.control))) {
            const hyko::ActionMap::Control types[] = {
                hyko::ActionMap::Control::Key,
                hyko::ActionMap::Control::Mouse,
                hyko::ActionMap::Control::PadButton,
                hyko::ActionMap::Control::PadAxis,
            };
            for (const hyko::ActionMap::Control type : types) {
                if (ImGui::Selectable(ControlTypeName(type), binding.control == type)) {
                    if (binding.control != type) {
                        binding.control = type;
                        switch (type) {
                        case hyko::ActionMap::Control::Key:
                            binding.code = static_cast<int>(hyko::Key::Space);
                            break;
                        case hyko::ActionMap::Control::Mouse:
                            binding.code = static_cast<int>(hyko::MouseButton::Left);
                            break;
                        case hyko::ActionMap::Control::PadButton:
                            binding.code = static_cast<int>(hyko::GamepadButton::A);
                            break;
                        case hyko::ActionMap::Control::PadAxis:
                            binding.code = static_cast<int>(hyko::GamepadAxis::LeftX);
                            break;
                        }
                        m_Dirty = true;
                    }
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine();
        ImGui::SetNextItemWidth(145.0f);
        const std::string controlLabel = BindingControlLabel(binding);
        if (ImGui::BeginCombo("##control", controlLabel.c_str())) {
            switch (binding.control) {
            case hyko::ActionMap::Control::Key:
                for (const hyko::NamedKey& entry : hyko::AllKeys()) {
                    const int code = static_cast<int>(entry.key);
                    if (ImGui::Selectable(entry.name.data(), binding.code == code)) {
                        binding.code = code;
                        m_Dirty = true;
                    }
                }
                break;
            case hyko::ActionMap::Control::Mouse:
                for (const hyko::NamedMouseButton& entry : hyko::AllMouseButtons()) {
                    const int code = static_cast<int>(entry.button);
                    if (ImGui::Selectable(entry.name.data(), binding.code == code)) {
                        binding.code = code;
                        m_Dirty = true;
                    }
                }
                break;
            case hyko::ActionMap::Control::PadButton:
                for (const hyko::NamedGamepadButton& entry : hyko::AllGamepadButtons()) {
                    const int code = static_cast<int>(entry.button);
                    if (ImGui::Selectable(entry.name.data(), binding.code == code)) {
                        binding.code = code;
                        m_Dirty = true;
                    }
                }
                break;
            case hyko::ActionMap::Control::PadAxis:
                for (const hyko::NamedGamepadAxis& entry : hyko::AllGamepadAxes()) {
                    const int code = static_cast<int>(entry.axis);
                    if (ImGui::Selectable(entry.name.data(), binding.code == code)) {
                        binding.code = code;
                        m_Dirty = true;
                    }
                }
                break;
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine();
        const bool listening = m_ListeningBinding == index;
        if (ImGui::Button(listening ? "Listening..." : "Listen")) {
            if (listening) {
                m_ListeningBinding = -1;
            } else {
                m_ListeningBinding = index;
                m_ListenBaseline = snapshot;
            }
        }

        ImGui::SameLine();
        ImGui::SetNextItemWidth(70.0f);
        if (ImGui::DragFloat("Scale", &binding.scale, 0.05f, -10.0f, 10.0f, "%.2f")) {
            m_Dirty = true;
        }

        if (binding.control == hyko::ActionMap::Control::PadButton ||
            binding.control == hyko::ActionMap::Control::PadAxis) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(70.0f);
            if (ImGui::DragInt("Slot", &binding.padSlot, 0.1f, -1, hyko::kMaxGamepads - 1)) {
                binding.padSlot = std::clamp(binding.padSlot, -1, hyko::kMaxGamepads - 1);
                m_Dirty = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Pad slot (-1 = any connected)");
            }
        }

        if (binding.control == hyko::ActionMap::Control::PadAxis) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(75.0f);
            if (ImGui::SliderFloat("DZ", &binding.deadzone, 0.0f, 0.95f, "%.2f")) {
                m_Dirty = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Radial stick / trigger deadzone [0, 0.95]");
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("X")) {
            selected->bindings.erase(selected->bindings.begin() + index);
            if (m_ListeningBinding == index) {
                m_ListeningBinding = -1;
            } else if (m_ListeningBinding > index) {
                --m_ListeningBinding;
            }
            m_Dirty = true;
            ImGui::PopID();
            break;
        }

        ImGui::PopID();
    }

    if (selected->bindings.empty()) {
        ImGui::TextDisabled("No bindings yet.");
    }

    ImGui::Spacing();
    if (ImGui::Button("+ Add Binding")) {
        hyko::ActionMap::Binding binding;
        binding.control = hyko::ActionMap::Control::Key;
        binding.code = static_cast<int>(hyko::Key::Space);
        selected->bindings.push_back(binding);
        m_Dirty = true;
    }
}

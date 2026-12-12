#pragma once

#include "Editor.h"

#include "EditorUtil.h"

#include "tools/NativeFileDialog.h"

#include "hyko/AssetPath.h"
#include "hyko/Mesh.h"
#include "hyko/Shader.h"
#include "hyko/SpriteAsset.h"
#include "hyko/TilemapOps.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace hyko::editor_detail {


constexpr float kPi = 3.14159265f;

inline void SectionNote(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

inline void ClampField(float* value, float minValue, float maxValue) {
    if (maxValue > minValue) {
        *value = std::clamp(*value, minValue, maxValue);
    }
}

inline void ClampField(int* value, int minValue, int maxValue) {
    if (maxValue > minValue) {
        *value = std::clamp(*value, minValue, maxValue);
    }
}

inline void DragHandle(const char* label, ImU32 color) {
    const float height = ImGui::GetFrameHeight();
    const ImVec2 text = ImGui::CalcTextSize(label);
    const float width = std::max(text.x + 10.0f, height);
    ImGui::InvisibleButton("##drag", ImVec2(width, height));
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImU32 frame = ImGui::GetColorU32(ImGui::IsItemActive() ? ImGuiCol_FrameBgActive : ImGuiCol_FrameBg);
    drawList->AddRectFilled(min, max, frame, ImGui::GetStyle().FrameRounding);
    drawList->AddText(
        ImVec2(min.x + (width - text.x) * 0.5f, min.y + (height - text.y) * 0.5f),
        color,
        label);
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
}

inline bool ScrubFloat(float* value, float speed, float minValue, float maxValue) {
    if (!ImGui::IsItemActive()) {
        return false;
    }
    const float delta = ImGui::GetIO().MouseDelta.x * speed;
    if (delta == 0.0f) {
        return false;
    }
    *value += delta;
    ClampField(value, minValue, maxValue);
    return true;
}

inline bool ScrubInt(int* value, float speed, int minValue, int maxValue) {
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID accumId = ImGui::GetID("##scrub");
    if (!ImGui::IsItemActive()) {
        storage->SetFloat(accumId, 0.0f);
        return false;
    }
    float accum = storage->GetFloat(accumId, 0.0f) + ImGui::GetIO().MouseDelta.x * speed;
    const int steps = static_cast<int>(std::trunc(accum));
    if (steps == 0) {
        storage->SetFloat(accumId, accum);
        return false;
    }
    *value += steps;
    accum -= static_cast<float>(steps);
    storage->SetFloat(accumId, accum);
    ClampField(value, minValue, maxValue);
    return true;
}

inline bool DragLabeled(
    const char* id,
    const char* axis,
    float* value,
    float speed,
    float minValue,
    float maxValue,
    bool* active = nullptr) {
    ImGui::PushID(id);
    ImU32 color = IM_COL32(210, 80, 80, 255);
    if (axis[0] == 'Y') {
        color = IM_COL32(90, 190, 90, 255);
    } else if (axis[0] == 'Z') {
        color = IM_COL32(90, 140, 220, 255);
    }
    DragHandle(axis, color);
    if (active != nullptr && ImGui::IsItemActive()) {
        *active = true;
    }
    const bool dragged = ScrubFloat(value, speed, minValue, maxValue);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x));
    const bool typed = ImGui::InputFloat("##value", value, 0.0f, 0.0f, "%.3f");
    if (active != nullptr && ImGui::IsItemActive()) {
        *active = true;
    }
    if (typed) {
        ClampField(value, minValue, maxValue);
    }
    ImGui::PopID();
    return dragged || typed;
}

inline bool DragInputFloat(
    const char* id,
    const char* label,
    float* value,
    float speed,
    float minValue,
    float maxValue,
    const char* format) {
    ImGui::PushID(id);
    DragHandle(label, ImGui::GetColorU32(ImGuiCol_Text));
    const bool dragged = ScrubFloat(value, speed, minValue, maxValue);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x));
    const bool typed = ImGui::InputFloat("##value", value, 0.0f, 0.0f, format);
    if (typed) {
        ClampField(value, minValue, maxValue);
    }
    ImGui::PopID();
    return dragged || typed;
}

inline bool DragInputInt(const char* id, const char* label, int* value, float speed, int minValue, int maxValue) {
    ImGui::PushID(id);
    DragHandle(label, ImGui::GetColorU32(ImGuiCol_Text));
    const bool dragged = ScrubInt(value, speed, minValue, maxValue);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x));
    const bool typed = ImGui::InputInt("##value", value, 0, 0);
    if (typed) {
        ClampField(value, minValue, maxValue);
    }
    ImGui::PopID();
    return dragged || typed;
}

struct AxisEdit {
    bool x = false;
    bool y = false;
};

struct AxisEdit3 {
    bool x = false;
    bool y = false;
    bool z = false;
    bool active = false;
};

inline AxisEdit DragAxes(const char* id, float* xy, float speed, float minValue, float maxValue) {
    AxisEdit edit;
    if (ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        edit.x = DragLabeled("x", "X", &xy[0], speed, minValue, maxValue);
        ImGui::TableNextColumn();
        edit.y = DragLabeled("y", "Y", &xy[1], speed, minValue, maxValue);
        ImGui::EndTable();
    }
    return edit;
}

inline AxisEdit3 DragAxes3(const char* id, float* xyz, float speed, float minValue, float maxValue) {
    AxisEdit3 edit;
    if (ImGui::BeginTable(id, 3, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableNextColumn();
        edit.x = DragLabeled("x", "X", &xyz[0], speed, minValue, maxValue, &edit.active);
        ImGui::TableNextColumn();
        edit.y = DragLabeled("y", "Y", &xyz[1], speed, minValue, maxValue, &edit.active);
        ImGui::TableNextColumn();
        edit.z = DragLabeled("z", "Z", &xyz[2], speed, minValue, maxValue, &edit.active);
        ImGui::EndTable();
    }
    return edit;
}

struct SectionMenu {
    bool open = false;
    bool reset = false;
    bool remove = false;
};

inline SectionMenu DrawSectionHeader(const char* label, bool canRemove) {
    SectionMenu result;
    result.open = ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const float height = max.y - min.y;
    const float button = std::max(4.0f, height - 4.0f);
    const ImVec2 saved = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(max.x - button - 4.0f, min.y + (height - button) * 0.5f));
    ImGui::PushID(label);
    const bool pressed = ImGui::InvisibleButton("##section-menu", ImVec2(button, button));
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 buttonMin = ImGui::GetItemRectMin();
    const ImVec2 buttonMax = ImGui::GetItemRectMax();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    if (hovered || ImGui::IsPopupOpen("section-menu")) {
        draw->AddRectFilled(buttonMin, buttonMax, ImGui::GetColorU32(ImGuiCol_HeaderHovered), 3.0f);
    }
    if (hovered) {
        ImGui::SetTooltip(canRemove ? "Reset or remove" : "Reset");
    }
    const ImU32 dot = ImGui::GetColorU32(ImGuiCol_Text);
    const float centerX = (buttonMin.x + buttonMax.x) * 0.5f;
    const float centerY = (buttonMin.y + buttonMax.y) * 0.5f;
    draw->AddCircleFilled(ImVec2(centerX, centerY - 3.6f), 1.35f, dot);
    draw->AddCircleFilled(ImVec2(centerX, centerY), 1.35f, dot);
    draw->AddCircleFilled(ImVec2(centerX, centerY + 3.6f), 1.35f, dot);
    if (pressed) {
        ImGui::OpenPopup("section-menu");
    }
    if (ImGui::BeginPopup("section-menu")) {
        if (ImGui::MenuItem("Reset")) {
            result.reset = true;
        }
        if (canRemove && ImGui::MenuItem("Remove")) {
            result.remove = true;
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(saved);
    return result;
}

inline void EditLayerBits(const char* label, std::uint32_t& bits) {
    ImGui::InputScalar(label, ImGuiDataType_U32, &bits);
}

inline void EditColliderSurface(float& friction, float& restitution, float* density, bool& sensor, std::uint32_t& category, std::uint32_t& mask) {
    DragInputFloat("friction", "Friction", &friction, 0.01f, 0.0f, 5.0f, "%.2f");
    DragInputFloat("restitution", "Bounce", &restitution, 0.01f, 0.0f, 1.0f, "%.2f");
    if (density != nullptr) {
        DragInputFloat("density", "Density", density, 0.01f, 0.0f, 50.0f, "%.2f");
    }
    ImGui::Checkbox("Sensor", &sensor);
    EditLayerBits("Category bits", category);
    EditLayerBits("Mask bits", mask);
}

inline bool EditText(const char* id, std::string& text, std::size_t capacity = 64) {
    std::string buffer(capacity, '\0');
    std::snprintf(buffer.data(), capacity, "%s", text.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText(id, buffer.data(), capacity)) {
        text = buffer.c_str();
        return true;
    }
    return false;
}

inline void DrawClipField(const char* id, std::string& clip, const hyko::SpriteAsset* asset, const hyko::Skeleton* skeleton) {
    const bool spriteClips = asset != nullptr && !asset->Clips().empty();
    const bool skeletalClips = skeleton != nullptr && !skeleton->clips.empty();
    if (!spriteClips && !skeletalClips) {
        EditText(id, clip);
        return;
    }
    const std::string preview = clip.empty() ? std::string("None") : clip;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::BeginCombo(id, preview.c_str())) {
        return;
    }
    if (ImGui::Selectable("None", clip.empty())) {
        clip.clear();
    }
    if (spriteClips) {
        for (const hyko::SpriteClip& item : asset->Clips()) {
            if (ImGui::Selectable(item.name.c_str(), clip == item.name)) {
                clip = item.name;
            }
        }
    }
    if (skeletalClips) {
        for (const hyko::SkeletalClip& item : skeleton->clips) {
            const std::string label = item.name + " (skeletal)";
            if (ImGui::Selectable(label.c_str(), clip == item.name)) {
                clip = item.name;
            }
        }
    }
    ImGui::EndCombo();
}

inline float AuthoredClipDuration(
    const hyko::SpriteAsset* asset,
    const hyko::Skeleton* skeleton,
    const std::string& clip,
    float spriteFps) {
    if (skeleton != nullptr) {
        if (const hyko::SkeletalClip* found = skeleton->FindClip(clip)) {
            return found->duration > 0.0f ? found->duration : 0.0f;
        }
    }
    if (asset == nullptr) {
        return 0.0f;
    }
    const hyko::SpriteClip* found = asset->FindClip(clip);
    if (found == nullptr || found->frames.empty()) {
        return 0.0f;
    }
    const float fps = spriteFps > 0.0f ? spriteFps : found->framesPerSecond;
    if (!(fps > 0.0f)) {
        return 0.0f;
    }
    return static_cast<float>(found->frames.size()) / fps;
}

inline void DrawExitTime(hyko::AnimatorTransition& transition) {
    ImGui::Checkbox("Exit time", &transition.hasExitTime);
    if (!transition.hasExitTime) {
        return;
    }
    transition.exitTime = std::clamp(transition.exitTime, 0.0f, 1.0f);
    DragInputFloat("exit", "Exit at", &transition.exitTime, 0.01f, 0.0f, 1.0f, "%.2f");
    transition.exitTime = std::clamp(transition.exitTime, 0.0f, 1.0f);
    if (transition.exitTime >= 0.999f) {
        ImGui::TextDisabled("When the clip finishes");
    }
}

inline void DrawStateEvents(
    hyko::AnimatorState& state,
    const hyko::SpriteAsset* asset,
    const hyko::Skeleton* skeleton,
    float spriteFps) {
    ImGui::TextUnformatted("Events");
    const float duration = AuthoredClipDuration(asset, skeleton, state.clip, spriteFps);
    const bool skeletal = skeleton != nullptr && skeleton->FindClip(state.clip) != nullptr;
    const hyko::SpriteClip* spriteClip = !skeletal && asset != nullptr ? asset->FindClip(state.clip) : nullptr;
    float fps = 0.0f;
    int frameCount = 0;
    if (spriteClip != nullptr && !spriteClip->frames.empty()) {
        fps = spriteFps > 0.0f ? spriteFps : spriteClip->framesPerSecond;
        frameCount = static_cast<int>(spriteClip->frames.size());
    }
    const bool frames = fps > 0.0f && frameCount > 0;
    for (int index = 0; index < static_cast<int>(state.events.size()); ++index) {
        hyko::AnimationEvent& event = state.events[static_cast<std::size_t>(index)];
        ImGui::PushID(index + 4000);
        EditText("##event-name", event.name);
        if (frames) {
            int frame = static_cast<int>(std::lround(event.time * fps));
            frame = std::clamp(frame, 0, frameCount - 1);
            ImGui::TextUnformatted("Frame");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::DragInt("##frame", &frame, 0.08f, 0, frameCount - 1)) {
                event.time = static_cast<float>(frame) / fps;
            }
        } else if (duration > 0.0f) {
            DragInputFloat("event-time", "Time", &event.time, 0.01f, 0.0f, duration, "%.3f s");
            event.time = std::clamp(event.time, 0.0f, duration);
        } else {
            DragInputFloat("event-time", "Time", &event.time, 0.01f, 0.0f, 0.0f, "%.3f s");
            event.time = std::max(event.time, 0.0f);
        }
        if (ImGui::SmallButton("Remove event")) {
            state.events.erase(state.events.begin() + index);
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }
    if (ImGui::SmallButton("Add event")) {
        hyko::AnimationEvent event;
        event.name = "event";
        state.events.push_back(std::move(event));
    }
}

inline void DrawAnimatorStateBody(
    hyko::AnimatorState& state,
    hyko::AnimatorComponent& animator,
    const std::vector<hyko::AnimatorState>& siblings,
    const hyko::SpriteAsset* asset,
    const hyko::Skeleton* skeleton,
    float spriteFps) {
    ImGui::TextUnformatted("Name");
    EditText("##state-name", state.name);
    const char* kinds[] = {"Clip", "Blend Tree 1D", "Blend Tree 2D"};
    int kind = static_cast<int>(state.kind);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##kind", &kind, kinds, 3)) {
        state.kind = static_cast<hyko::AnimatorStateKind>(kind);
    }
    if (state.kind == hyko::AnimatorStateKind::Clip) {
        ImGui::TextUnformatted("Clip");
        DrawClipField("##clip", state.clip, asset, skeleton);
    } else {
        ImGui::TextUnformatted("Blend X");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##blendX", state.blendParameter.empty() ? "Parameter" : state.blendParameter.c_str())) {
            for (const hyko::AnimatorParameter& parameter : animator.parameters) {
                if (parameter.type != hyko::AnimatorParamType::Float) {
                    continue;
                }
                if (ImGui::Selectable(parameter.name.c_str(), state.blendParameter == parameter.name)) {
                    state.blendParameter = parameter.name;
                }
            }
            ImGui::EndCombo();
        }
        if (state.kind == hyko::AnimatorStateKind::BlendTree2D) {
            ImGui::TextUnformatted("Blend Y");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo(
                    "##blendY",
                    state.blendParameterY.empty() ? "Parameter" : state.blendParameterY.c_str())) {
                for (const hyko::AnimatorParameter& parameter : animator.parameters) {
                    if (parameter.type != hyko::AnimatorParamType::Float) {
                        continue;
                    }
                    if (ImGui::Selectable(parameter.name.c_str(), state.blendParameterY == parameter.name)) {
                        state.blendParameterY = parameter.name;
                    }
                }
                ImGui::EndCombo();
            }
        }
        ImGui::SeparatorText("Motions");
        for (int motion = 0; motion < static_cast<int>(state.motions.size()); ++motion) {
            hyko::BlendTreeMotion& entry = state.motions[static_cast<std::size_t>(motion)];
            ImGui::PushID(motion + 5000);
            DrawClipField("##motion-clip", entry.clip, asset, skeleton);
            if (state.kind == hyko::AnimatorStateKind::BlendTree1D) {
                DragInputFloat("threshold", "Threshold", &entry.threshold, 0.02f, 0.0f, 0.0f, "%.3f");
            } else {
                DragInputFloat("posX", "X", &entry.positionX, 0.02f, 0.0f, 0.0f, "%.3f");
                DragInputFloat("posY", "Y", &entry.positionY, 0.02f, 0.0f, 0.0f, "%.3f");
            }
            if (ImGui::SmallButton("Remove motion")) {
                state.motions.erase(state.motions.begin() + motion);
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        if (ImGui::SmallButton("Add motion")) {
            state.motions.push_back(hyko::BlendTreeMotion{});
        }
    }
    ImGui::Checkbox("Loop", &state.loop);
    DragInputFloat("speed", "Speed", &state.speed, 0.01f, 0.0f, 8.0f, "%.2f");
    DrawStateEvents(state, asset, skeleton, spriteFps);
    for (int edge = 0; edge < static_cast<int>(state.transitions.size()); ++edge) {
        hyko::AnimatorTransition& transition = state.transitions[static_cast<std::size_t>(edge)];
        ImGui::PushID(edge);
        ImGui::TextUnformatted("To");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##to", transition.to.empty() ? "State" : transition.to.c_str())) {
            for (const hyko::AnimatorState& other : siblings) {
                if (other.name == state.name) {
                    continue;
                }
                if (ImGui::Selectable(other.name.c_str(), transition.to == other.name)) {
                    transition.to = other.name;
                }
            }
            ImGui::EndCombo();
        }
        DragInputFloat("blend", "Blend", &transition.blendDuration, 0.01f, 0.0f, 5.0f, "%.2f s");
        DrawExitTime(transition);
        for (int test = 0; test < static_cast<int>(transition.conditions.size()); ++test) {
            hyko::AnimatorCondition& condition = transition.conditions[static_cast<std::size_t>(test)];
            ImGui::PushID(test);
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
            if (ImGui::BeginCombo("##param", condition.parameter.empty() ? "Parameter" : condition.parameter.c_str())) {
                for (const hyko::AnimatorParameter& parameter : animator.parameters) {
                    if (ImGui::Selectable(parameter.name.c_str(), condition.parameter == parameter.name)) {
                        condition.parameter = parameter.name;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            const char* ops[] = {"Greater", "Less", "True", "False"};
            int op = static_cast<int>(condition.op);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##op", &op, ops, 4)) {
                condition.op = static_cast<hyko::AnimatorCompare>(op);
            }
            if (condition.op == hyko::AnimatorCompare::Greater || condition.op == hyko::AnimatorCompare::Less) {
                DragInputFloat("threshold", "Threshold", &condition.threshold, 0.02f, 0.0f, 0.0f, "%.3f");
            }
            if (ImGui::SmallButton("Remove condition")) {
                transition.conditions.erase(transition.conditions.begin() + test);
                ImGui::PopID();
                break;
            }
            ImGui::PopID();
        }
        if (ImGui::SmallButton("Add condition")) {
            transition.conditions.push_back(hyko::AnimatorCondition{});
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Remove transition")) {
            state.transitions.erase(state.transitions.begin() + edge);
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }
    if (ImGui::SmallButton("Add transition")) {
        state.transitions.push_back(hyko::AnimatorTransition{});
    }
}

inline void DrawAnimatorEditor(
    hyko::AnimatorComponent& animator,
    const hyko::SpriteAsset* asset,
    const hyko::Skeleton* skeleton,
    float spriteFps = 0.0f) {
    ImGui::Checkbox("Apply Root Motion", &animator.applyRootMotion);
    ImGui::TextUnformatted("Entry");
    if (animator.states.empty()) {
        EditText("##entry", animator.entry);
    } else {
        const std::string preview = animator.entry.empty() ? std::string("None") : animator.entry;
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::BeginCombo("##entry", preview.c_str())) {
            for (const hyko::AnimatorState& state : animator.states) {
                if (ImGui::Selectable(state.name.c_str(), animator.entry == state.name)) {
                    animator.entry = state.name;
                }
            }
            ImGui::EndCombo();
        }
    }

    ImGui::SeparatorText("Parameters");
    for (int index = 0; index < static_cast<int>(animator.parameters.size()); ++index) {
        hyko::AnimatorParameter& parameter = animator.parameters[static_cast<std::size_t>(index)];
        ImGui::PushID(index);
        EditText("##param", parameter.name);
        const char* types[] = {"Bool", "Float", "Trigger"};
        int type = static_cast<int>(parameter.type);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::Combo("##type", &type, types, 3)) {
            parameter.type = static_cast<hyko::AnimatorParamType>(type);
        }
        if (parameter.type == hyko::AnimatorParamType::Bool) {
            ImGui::Checkbox("Default", &parameter.boolean);
        } else if (parameter.type == hyko::AnimatorParamType::Float) {
            DragInputFloat("default", "Default", &parameter.number, 0.02f, 0.0f, 0.0f, "%.3f");
        }
        if (ImGui::SmallButton("Remove parameter")) {
            animator.parameters.erase(animator.parameters.begin() + index);
            ImGui::PopID();
            break;
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Add parameter")) {
        hyko::AnimatorParameter parameter;
        parameter.name = "param";
        animator.parameters.push_back(std::move(parameter));
    }

    ImGui::SeparatorText("States");
    for (int index = 0; index < static_cast<int>(animator.states.size()); ++index) {
        hyko::AnimatorState& state = animator.states[static_cast<std::size_t>(index)];
        ImGui::PushID(index + 1000);
        const std::string title = state.name.empty() ? std::string("State") : state.name;
        if (ImGui::TreeNodeEx("state", ImGuiTreeNodeFlags_DefaultOpen, "%s", title.c_str())) {
            DrawAnimatorStateBody(state, animator, animator.states, asset, skeleton, spriteFps);
            if (ImGui::SmallButton("Remove state")) {
                if (animator.entry == state.name) {
                    animator.entry.clear();
                }
                animator.states.erase(animator.states.begin() + index);
                ImGui::TreePop();
                ImGui::PopID();
                break;
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Add state")) {
        hyko::AnimatorState state;
        state.name = "State";
        animator.states.push_back(std::move(state));
    }

    ImGui::SeparatorText("Layers");
    for (int index = 0; index < static_cast<int>(animator.layers.size()); ++index) {
        hyko::AnimatorLayer& layer = animator.layers[static_cast<std::size_t>(index)];
        ImGui::PushID(index + 8000);
        const std::string title = layer.name.empty() ? std::string("Layer") : layer.name;
        if (ImGui::TreeNodeEx("layer", ImGuiTreeNodeFlags_DefaultOpen, "%s", title.c_str())) {
            EditText("##layer-name", layer.name);
            DragInputFloat("layerWeight", "Weight", &layer.weight, 0.01f, 0.0f, 1.0f, "%.2f");
            const char* blends[] = {"Override", "Additive"};
            int blend = static_cast<int>(layer.blend);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("##layerBlend", &blend, blends, 2)) {
                layer.blend = static_cast<hyko::AnimatorLayerBlend>(blend);
            }
            ImGui::TextUnformatted("Entry");
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##layerEntry", layer.entry.empty() ? "None" : layer.entry.c_str())) {
                for (const hyko::AnimatorState& state : layer.states) {
                    if (ImGui::Selectable(state.name.c_str(), layer.entry == state.name)) {
                        layer.entry = state.name;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::TextUnformatted("Bone mask");
            if (skeleton != nullptr) {
                for (const hyko::SkeletonJoint& joint : skeleton->joints) {
                    const bool selected = std::find(layer.mask.joints.begin(), layer.mask.joints.end(), joint.name) !=
                        layer.mask.joints.end();
                    bool checked = selected;
                    if (ImGui::Checkbox(joint.name.c_str(), &checked)) {
                        if (checked && !selected) {
                            layer.mask.joints.push_back(joint.name);
                        } else if (!checked && selected) {
                            layer.mask.joints.erase(
                                std::remove(layer.mask.joints.begin(), layer.mask.joints.end(), joint.name),
                                layer.mask.joints.end());
                        }
                    }
                }
            } else {
                ImGui::TextDisabled("Assign a skinned mesh to edit bone masks.");
            }
            for (int stateIndex = 0; stateIndex < static_cast<int>(layer.states.size()); ++stateIndex) {
                hyko::AnimatorState& state = layer.states[static_cast<std::size_t>(stateIndex)];
                ImGui::PushID(stateIndex + 9000);
                if (ImGui::TreeNodeEx("layer-state", 0, "%s", state.name.empty() ? "State" : state.name.c_str())) {
                    DrawAnimatorStateBody(state, animator, layer.states, asset, skeleton, spriteFps);
                    if (ImGui::SmallButton("Remove layer state")) {
                        layer.states.erase(layer.states.begin() + stateIndex);
                        ImGui::TreePop();
                        ImGui::PopID();
                        break;
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            if (ImGui::SmallButton("Add layer state")) {
                hyko::AnimatorState state;
                state.name = "State";
                layer.states.push_back(std::move(state));
            }
            if (ImGui::SmallButton("Remove layer")) {
                animator.layers.erase(animator.layers.begin() + index);
                ImGui::TreePop();
                ImGui::PopID();
                break;
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Add layer")) {
        hyko::AnimatorLayer layer;
        layer.name = "Layer";
        animator.layers.push_back(std::move(layer));
    }
}

inline void EditTextDecoration(float& outline, glm::vec4& outlineColor, glm::vec2& shadowOffset, glm::vec4& shadowColor) {
    DragInputFloat("outline", "Outline", &outline, 0.005f, 0.0f, 2.0f, "%.3f");
    outline = std::max(outline, 0.0f);
    if (outline > 0.0f) {
        float color[4] = {outlineColor.r, outlineColor.g, outlineColor.b, outlineColor.a};
        if (ImGui::ColorEdit4("Outline Color", color, ImGuiColorEditFlags_AlphaBar)) {
            outlineColor = glm::vec4(color[0], color[1], color[2], color[3]);
        }
    }
    ImGui::TextUnformatted("Shadow");
    DragAxes("shadow", &shadowOffset.x, 0.005f, -4.0f, 4.0f);
    float shadow[4] = {shadowColor.r, shadowColor.g, shadowColor.b, shadowColor.a};
    if (ImGui::ColorEdit4("Shadow Color", shadow, ImGuiColorEditFlags_AlphaBar)) {
        shadowColor = glm::vec4(shadow[0], shadow[1], shadow[2], shadow[3]);
    }
}

inline void DrawUiEditor(
    hyko::UiComponent& widget,
    const hyko::Aabb& parentBounds,
    const hyko::ResourceManager& resources,
    const std::function<void()>& openUiEditor,
    const std::function<void()>& pickSprite,
    const std::function<void()>& browseFont) {
    if (openUiEditor && ImGui::Button("Open in UI Editor", ImVec2(-FLT_MIN, 0.0f))) {
        openUiEditor();
    }
    ImGui::Spacing();
    const char* kinds[] = {
        "Panel", "Label", "Button", "Bar", "Image",
        "Slider", "Toggle", "Text Input", "Scroll View",
        "Horizontal Layout", "Vertical Layout", "Grid Layout"};
    int kind = static_cast<int>(widget.kind);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##kind", &kind, kinds, 12)) {
        widget.kind = static_cast<hyko::UiWidget>(kind);
    }
    ImGui::Checkbox("Visible", &widget.visible);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::DragInt("Z-Order", &widget.zOrder, 0.2f);

    ImGui::TextUnformatted("Anchor presets");
    UiEditor::DrawAnchorPresets(widget, parentBounds, true);

    ImGui::TextUnformatted("Anchor min");
    DragAxes("anchor-min", &widget.anchorMin.x, 0.01f, 0.0f, 1.0f);
    ImGui::TextUnformatted("Anchor max");
    DragAxes("anchor-max", &widget.anchorMax.x, 0.01f, 0.0f, 1.0f);
    ImGui::TextUnformatted("Pivot");
    DragAxes("pivot", &widget.pivot.x, 0.01f, 0.0f, 1.0f);
    ImGui::TextUnformatted("Offset");
    DragAxes("offset", &widget.offset.x, 0.02f, 0.0f, 0.0f);
    ImGui::TextUnformatted("Size");
    DragAxes("size", &widget.size.x, 0.02f, -100.0f, 100.0f);
    float color[4] = {widget.color.r, widget.color.g, widget.color.b, widget.color.a};
    if (ImGui::ColorEdit4("Color", color, ImGuiColorEditFlags_AlphaBar)) {
        widget.color = glm::vec4(color[0], color[1], color[2], color[3]);
    }
    if (hyko::IsUiFocusable(widget.kind)) {
        ImGui::Checkbox("Disabled", &widget.disabled);
        float hover[4] = {widget.hoverColor.r, widget.hoverColor.g, widget.hoverColor.b, widget.hoverColor.a};
        if (ImGui::ColorEdit4("Hover Color", hover, ImGuiColorEditFlags_AlphaBar)) {
            widget.hoverColor = glm::vec4(hover[0], hover[1], hover[2], hover[3]);
        }
        float focused[4] = {
            widget.focusedColor.r,
            widget.focusedColor.g,
            widget.focusedColor.b,
            widget.focusedColor.a};
        if (ImGui::ColorEdit4("Focused Color", focused, ImGuiColorEditFlags_AlphaBar)) {
            widget.focusedColor = glm::vec4(focused[0], focused[1], focused[2], focused[3]);
        }
        float pressed[4] = {
            widget.pressedColor.r,
            widget.pressedColor.g,
            widget.pressedColor.b,
            widget.pressedColor.a};
        if (ImGui::ColorEdit4("Pressed Color", pressed, ImGuiColorEditFlags_AlphaBar)) {
            widget.pressedColor = glm::vec4(pressed[0], pressed[1], pressed[2], pressed[3]);
        }
        float disabledColor[4] = {
            widget.disabledColor.r,
            widget.disabledColor.g,
            widget.disabledColor.b,
            widget.disabledColor.a};
        if (ImGui::ColorEdit4("Disabled Color", disabledColor, ImGuiColorEditFlags_AlphaBar)) {
            widget.disabledColor = glm::vec4(disabledColor[0], disabledColor[1], disabledColor[2], disabledColor[3]);
        }
        int navUp = static_cast<int>(widget.navUp);
        int navDown = static_cast<int>(widget.navDown);
        int navLeft = static_cast<int>(widget.navLeft);
        int navRight = static_cast<int>(widget.navRight);
        if (ImGui::DragInt("Nav Up", &navUp, 0.2f, 0, 100000)) {
            widget.navUp = navUp > 0 ? static_cast<hyko::EntityId>(navUp) : hyko::kNullEntity;
        }
        if (ImGui::DragInt("Nav Down", &navDown, 0.2f, 0, 100000)) {
            widget.navDown = navDown > 0 ? static_cast<hyko::EntityId>(navDown) : hyko::kNullEntity;
        }
        if (ImGui::DragInt("Nav Left", &navLeft, 0.2f, 0, 100000)) {
            widget.navLeft = navLeft > 0 ? static_cast<hyko::EntityId>(navLeft) : hyko::kNullEntity;
        }
        if (ImGui::DragInt("Nav Right", &navRight, 0.2f, 0, 100000)) {
            widget.navRight = navRight > 0 ? static_cast<hyko::EntityId>(navRight) : hyko::kNullEntity;
        }
    }
    if (widget.kind != hyko::UiWidget::Label) {
        DragInputFloat("border-width", "Border", &widget.borderWidth, 0.01f, 0.0f, 2.0f, "%.2f");
        widget.borderWidth = std::max(widget.borderWidth, 0.0f);
        if (widget.borderWidth > 0.0f) {
            float border[4] = {widget.borderColor.r, widget.borderColor.g, widget.borderColor.b, widget.borderColor.a};
            if (ImGui::ColorEdit4("Border Color", border, ImGuiColorEditFlags_AlphaBar)) {
                widget.borderColor = glm::vec4(border[0], border[1], border[2], border[3]);
            }
        }
    }
    if (hyko::IsUiLayout(widget.kind)) {
        ImGui::TextDisabled("Direct children use Size and ignore anchors.");
        DragInputFloat("layout-spacing", "Spacing", &widget.spacing, 0.01f, 0.0f, 20.0f, "%.2f");
        widget.spacing = std::max(widget.spacing, 0.0f);
        ImGui::TextUnformatted("Padding");
        DragAxes("layout-padding", &widget.padding.x, 0.01f, 0.0f, 20.0f);
        widget.padding = glm::max(widget.padding, glm::vec2(0.0f));
        if (widget.kind == hyko::UiWidget::GridLayout) {
            ImGui::DragInt("Columns", &widget.columns, 0.1f, 1, 32);
            widget.columns = std::max(widget.columns, 1);
        }
    }
    if (widget.kind == hyko::UiWidget::ScrollView) {
        ImGui::TextUnformatted("Content size");
        DragAxes("content-size", &widget.contentSize.x, 0.05f, 0.0f, 0.0f);
        widget.contentSize = glm::max(widget.contentSize, glm::vec2(0.0f));
        ImGui::TextUnformatted("Scroll");
        DragAxes("scroll", &widget.scroll.x, 0.05f, 0.0f, 0.0f);
        widget.scroll = glm::max(widget.scroll, glm::vec2(0.0f));
    }
    if (widget.kind == hyko::UiWidget::Toggle) {
        ImGui::Checkbox("Checked", &widget.checked);
    }
    if (widget.kind == hyko::UiWidget::Image || widget.kind == hyko::UiWidget::Panel || widget.kind == hyko::UiWidget::Button) {
        ImGui::TextDisabled("Sprite: %s", widget.spritePath.empty() ? "(none)" : widget.spritePath.c_str());
        if (pickSprite && ImGui::SmallButton("Pick Sprite...")) {
            pickSprite();
        }
        if (!widget.spritePath.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Clear##ui-sprite")) {
                widget.spritePath.clear();
                widget.asset = {};
                widget.frame = 0;
            }
            if (const hyko::SpriteAsset* sprite = resources.Get(widget.asset)) {
                const int maxFrame = std::max(sprite->FrameCount() - 1, 0);
                if (maxFrame > 0) {
                    ImGui::SliderInt("Frame##ui-frame", &widget.frame, 0, maxFrame);
                }
            }
            ImGui::Checkbox("9-Slice", &widget.nineSlice);
            if (widget.nineSlice) {
                ImGui::TextUnformatted("Slice L R B T");
                DragAxes("slice-x", &widget.slice.x, 0.1f, 0.0f, 4096.0f);
                DragAxes("slice-y", &widget.slice.z, 0.1f, 0.0f, 4096.0f);
                widget.slice = glm::max(widget.slice, glm::vec4(0.0f));
            }
        }
    }
    if (widget.kind == hyko::UiWidget::Bar || widget.kind == hyko::UiWidget::Slider || widget.kind == hyko::UiWidget::Toggle) {
        float fill[4] = {widget.fill.r, widget.fill.g, widget.fill.b, widget.fill.a};
        if (ImGui::ColorEdit4("Fill", fill, ImGuiColorEditFlags_AlphaBar)) {
            widget.fill = glm::vec4(fill[0], fill[1], fill[2], fill[3]);
        }
        if (widget.kind == hyko::UiWidget::Slider) {
            DragInputFloat("min-value", "Min", &widget.minValue, 0.01f, -100000.0f, 100000.0f, "%.2f");
            DragInputFloat("max-value", "Max", &widget.maxValue, 0.01f, -100000.0f, 100000.0f, "%.2f");
            const float lo = std::min(widget.minValue, widget.maxValue);
            const float hi = std::max(widget.minValue, widget.maxValue);
            widget.value = std::clamp(widget.value, lo, hi);
            DragInputFloat("value", "Value", &widget.value, 0.01f, lo, hi, "%.2f");
        } else if (widget.kind == hyko::UiWidget::Bar) {
            DragInputFloat("value", "Value", &widget.value, 0.01f, 0.0f, 1.0f, "%.2f");
        }
    }
    if (widget.kind == hyko::UiWidget::TextInput) {
        ImGui::TextUnformatted("Placeholder");
        EditText("##ui-placeholder", widget.placeholder, 128);
        ImGui::TextUnformatted("Placeholder Loc Id");
        EditText("##ui-placeholder-loc", widget.placeholderLocId, 128);
        ImGui::DragInt("Max Characters", &widget.maxChars, 0.2f, 0, 4096);
        widget.maxChars = std::max(widget.maxChars, 0);
    }
    if (widget.kind == hyko::UiWidget::Label || widget.kind == hyko::UiWidget::Button || widget.kind == hyko::UiWidget::Bar ||
        widget.kind == hyko::UiWidget::Toggle || widget.kind == hyko::UiWidget::TextInput || widget.kind == hyko::UiWidget::Slider) {
        ImGui::TextUnformatted("Text");
        EditText("##ui-text", widget.text, 128);
        ImGui::TextUnformatted("Loc Id");
        EditText("##ui-loc", widget.locId, 128);
        DragInputFloat("text-size", "Text size", &widget.textSize, 0.01f, 0.05f, 8.0f, "%.2f");
        if (widget.kind != hyko::UiWidget::Label) {
            float tc[4] = {widget.textColor.r, widget.textColor.g, widget.textColor.b, widget.textColor.a};
            if (ImGui::ColorEdit4("Text Color", tc, ImGuiColorEditFlags_AlphaBar)) {
                widget.textColor = glm::vec4(tc[0], tc[1], tc[2], tc[3]);
            }
        }
        const char* aligns[] = {"Left", "Center", "Right"};
        int alignIdx = static_cast<int>(widget.textAlign);
        if (ImGui::Combo("Text Align", &alignIdx, aligns, 3)) {
            widget.textAlign = static_cast<hyko::TextAlign>(alignIdx);
        }
        ImGui::TextDisabled("Font: %s", widget.fontPath.empty() ? "(default)" : widget.fontPath.c_str());
        if (browseFont && ImGui::SmallButton("Font...")) {
            browseFont();
        }
        if (!widget.fontPath.empty()) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Default Font")) {
                widget.fontPath.clear();
                widget.font = {};
            }
        }
        EditTextDecoration(widget.outline, widget.outlineColor, widget.shadowOffset, widget.shadowColor);
    }
}

inline bool NameHasColor(const std::string& name) {
    const std::string lower = LowerCopy(name);
    return lower.find("color") != std::string::npos || lower.find("colour") != std::string::npos;
}

inline void MergeReflectedUniforms(const hyko::Shader& shader, std::vector<hyko::ShaderUniform>& saved) {
    std::vector<hyko::ShaderUniform> merged;
    for (const hyko::ShaderUniformDesc& desc : shader.Reflect()) {
        if (hyko::IsEngineUniform(desc.name)) {
            continue;
        }
        hyko::ShaderUniform uniform;
        uniform.name = desc.name;
        uniform.type = desc.type;
        const auto found = std::find_if(saved.begin(), saved.end(), [&](const hyko::ShaderUniform& item) {
            return item.name == desc.name && item.type == desc.type;
        });
        if (found != saved.end()) {
            uniform.value = found->value;
            uniform.texturePath = found->texturePath;
            uniform.texture = found->texture;
        } else if (
            desc.type == hyko::ShaderUniformType::Vec2 || desc.type == hyko::ShaderUniformType::Vec3 ||
            desc.type == hyko::ShaderUniformType::Vec4) {
            uniform.value = glm::vec4(1.0f);
        }
        merged.push_back(std::move(uniform));
    }
    saved = std::move(merged);
}

}  // namespace hyko::editor_detail

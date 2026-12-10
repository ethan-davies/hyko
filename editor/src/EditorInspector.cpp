#include "Editor.h"

#include "EditorUtil.h"

#include "NativeFileDialog.h"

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

namespace {

constexpr float kPi = 3.14159265f;

void SectionNote(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

void ClampField(float* value, float minValue, float maxValue) {
    if (maxValue > minValue) {
        *value = std::clamp(*value, minValue, maxValue);
    }
}

void ClampField(int* value, int minValue, int maxValue) {
    if (maxValue > minValue) {
        *value = std::clamp(*value, minValue, maxValue);
    }
}

void DragHandle(const char* label, ImU32 color) {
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

bool ScrubFloat(float* value, float speed, float minValue, float maxValue) {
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

bool ScrubInt(int* value, float speed, int minValue, int maxValue) {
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

bool DragLabeled(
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

bool DragInputFloat(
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

bool DragInputInt(const char* id, const char* label, int* value, float speed, int minValue, int maxValue) {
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

AxisEdit DragAxes(const char* id, float* xy, float speed, float minValue, float maxValue) {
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

AxisEdit3 DragAxes3(const char* id, float* xyz, float speed, float minValue, float maxValue) {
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

SectionMenu DrawSectionHeader(const char* label, bool canRemove) {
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

void EditLayerBits(const char* label, std::uint32_t& bits) {
    ImGui::InputScalar(label, ImGuiDataType_U32, &bits);
}

void EditColliderSurface(float& friction, float& restitution, float* density, bool& sensor, std::uint32_t& category, std::uint32_t& mask) {
    DragInputFloat("friction", "Friction", &friction, 0.01f, 0.0f, 5.0f, "%.2f");
    DragInputFloat("restitution", "Bounce", &restitution, 0.01f, 0.0f, 1.0f, "%.2f");
    if (density != nullptr) {
        DragInputFloat("density", "Density", density, 0.01f, 0.0f, 50.0f, "%.2f");
    }
    ImGui::Checkbox("Sensor", &sensor);
    EditLayerBits("Category bits", category);
    EditLayerBits("Mask bits", mask);
}

bool EditText(const char* id, std::string& text, std::size_t capacity = 64) {
    std::string buffer(capacity, '\0');
    std::snprintf(buffer.data(), capacity, "%s", text.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputText(id, buffer.data(), capacity)) {
        text = buffer.c_str();
        return true;
    }
    return false;
}

void DrawClipField(const char* id, std::string& clip, const hyko::SpriteAsset* asset, const hyko::Skeleton* skeleton) {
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

void DrawAnimatorEditor(hyko::AnimatorComponent& animator, const hyko::SpriteAsset* asset, const hyko::Skeleton* skeleton) {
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
            ImGui::TextUnformatted("Name");
            EditText("##state-name", state.name);
            ImGui::TextUnformatted("Clip");
            DrawClipField("##clip", state.clip, asset, skeleton);
            ImGui::Checkbox("Loop", &state.loop);
            DragInputFloat("speed", "Speed", &state.speed, 0.01f, 0.0f, 8.0f, "%.2f");
            for (int edge = 0; edge < static_cast<int>(state.transitions.size()); ++edge) {
                hyko::AnimatorTransition& transition = state.transitions[static_cast<std::size_t>(edge)];
                ImGui::PushID(edge);
                ImGui::TextUnformatted("To");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##to", transition.to.empty() ? "State" : transition.to.c_str())) {
                    for (const hyko::AnimatorState& other : animator.states) {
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
}

void EditTextDecoration(float& outline, glm::vec4& outlineColor, glm::vec2& shadowOffset, glm::vec4& shadowColor) {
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

void DrawUiEditor(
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
    const char* kinds[] = {"Panel", "Label", "Button", "Bar", "Image"};
    int kind = static_cast<int>(widget.kind);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##kind", &kind, kinds, 5)) {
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
    if (widget.kind == hyko::UiWidget::Button) {
        float hover[4] = {widget.hoverColor.r, widget.hoverColor.g, widget.hoverColor.b, widget.hoverColor.a};
        if (ImGui::ColorEdit4("Hover Color", hover, ImGuiColorEditFlags_AlphaBar)) {
            widget.hoverColor = glm::vec4(hover[0], hover[1], hover[2], hover[3]);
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
        }
    }
    if (widget.kind == hyko::UiWidget::Bar) {
        float fill[4] = {widget.fill.r, widget.fill.g, widget.fill.b, widget.fill.a};
        if (ImGui::ColorEdit4("Fill", fill, ImGuiColorEditFlags_AlphaBar)) {
            widget.fill = glm::vec4(fill[0], fill[1], fill[2], fill[3]);
        }
        DragInputFloat("value", "Value", &widget.value, 0.01f, 0.0f, 1.0f, "%.2f");
    }
    if (widget.kind == hyko::UiWidget::Label || widget.kind == hyko::UiWidget::Button || widget.kind == hyko::UiWidget::Bar) {
        ImGui::TextUnformatted("Text");
        EditText("##ui-text", widget.text, 128);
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

bool NameHasColor(const std::string& name) {
    const std::string lower = LowerCopy(name);
    return lower.find("color") != std::string::npos || lower.find("colour") != std::string::npos;
}

void MergeReflectedUniforms(const hyko::Shader& shader, std::vector<hyko::ShaderUniform>& saved) {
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

}  // namespace

void Editor::EditBlendMode(hyko::BlendMode& blend) {
    const char* modes[] = {"Alpha", "Additive", "Multiply"};
    int index = static_cast<int>(blend);
    ImGui::TextUnformatted("Blend");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##blend-mode", &index, modes, 3)) {
        blend = static_cast<hyko::BlendMode>(index);
    }
}

void Editor::EditShaderSurface(
    std::string& vertexPath,
    std::string& fragmentPath,
    hyko::ShaderHandle& shader,
    std::vector<hyko::ShaderUniform>& uniforms) {
    const auto reload = [&]() {
        if (vertexPath.empty() || fragmentPath.empty()) {
            shader = {};
            if (vertexPath.empty() && fragmentPath.empty()) {
                uniforms.clear();
            }
            return;
        }
        shader = m_Resources.LoadShader(ResolveAsset(vertexPath), ResolveAsset(fragmentPath));
        const hyko::Shader* program = m_Resources.Get(shader);
        if (program != nullptr && program->IsValid()) {
            MergeReflectedUniforms(*program, uniforms);
        }
    };
    const auto acceptShader = [&](const std::filesystem::path& file) {
        const std::string extension = LowerExtension(file);
        if (extension == ".vert") {
            vertexPath = MakeAssetId(file);
            reload();
        } else if (extension == ".frag") {
            fragmentPath = MakeAssetId(file);
            reload();
        }
    };
    const auto dropTarget = [&]() {
        if (!ImGui::BeginDragDropTarget()) {
            return;
        }
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
            const char* text = static_cast<const char*>(payload->Data);
            if (text != nullptr) {
                acceptShader(std::filesystem::path(text));
            }
        }
        ImGui::EndDragDropTarget();
    };

    ImGui::TextUnformatted("Vertex shader");
    if (EditText("##shader-vert", vertexPath, 512)) {
        reload();
    }
    dropTarget();
    ImGui::TextUnformatted("Fragment shader");
    if (EditText("##shader-frag", fragmentPath, 512)) {
        reload();
    }
    dropTarget();
    if ((!vertexPath.empty() || !fragmentPath.empty()) && ImGui::SmallButton("Clear shader")) {
        vertexPath.clear();
        fragmentPath.clear();
        shader = {};
        uniforms.clear();
    }
    if (!vertexPath.empty() && !fragmentPath.empty()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Reload shader")) {
            hyko::Shader* program = m_Resources.Get(shader);
            if (program == nullptr) {
                reload();
            } else if (program->Reload()) {
                MergeReflectedUniforms(*program, uniforms);
            }
        }
    }
    SectionNote("Leave both paths empty to use the built-in shader. Drop a .vert or .frag file to assign it.");

    for (hyko::ShaderUniform& uniform : uniforms) {
        ImGui::PushID(uniform.name.c_str());
        ImGui::TextUnformatted(uniform.name.c_str());
        ImGui::SetNextItemWidth(-FLT_MIN);
        switch (uniform.type) {
        case hyko::ShaderUniformType::Float:
            ImGui::DragFloat("##value", &uniform.value.x, 0.01f);
            break;
        case hyko::ShaderUniformType::Vec2:
            ImGui::DragFloat2("##value", &uniform.value.x, 0.01f);
            break;
        case hyko::ShaderUniformType::Vec3:
            if (NameHasColor(uniform.name)) {
                ImGui::ColorEdit3("##value", &uniform.value.x);
            } else {
                ImGui::DragFloat3("##value", &uniform.value.x, 0.01f);
            }
            break;
        case hyko::ShaderUniformType::Vec4:
            if (NameHasColor(uniform.name)) {
                ImGui::ColorEdit4("##value", &uniform.value.x, ImGuiColorEditFlags_AlphaBar);
            } else {
                ImGui::DragFloat4("##value", &uniform.value.x, 0.01f);
            }
            break;
        case hyko::ShaderUniformType::Int: {
            int number = static_cast<int>(std::lround(uniform.value.x));
            if (ImGui::DragInt("##value", &number, 0.1f)) {
                uniform.value.x = static_cast<float>(number);
            }
            break;
        }
        case hyko::ShaderUniformType::Bool: {
            bool enabled = uniform.value.x != 0.0f;
            if (ImGui::Checkbox("##value", &enabled)) {
                uniform.value.x = enabled ? 1.0f : 0.0f;
            }
            break;
        }
        case hyko::ShaderUniformType::Texture:
            if (EditText("##texture", uniform.texturePath, 512)) {
                uniform.texture = uniform.texturePath.empty() ? hyko::TextureHandle{}
                                                              : m_Resources.LoadTexture(ResolveAsset(uniform.texturePath));
            }
            if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                    const char* text = static_cast<const char*>(payload->Data);
                    if (text != nullptr) {
                        const std::filesystem::path file(text);
                        if (IsImagePath(file)) {
                            uniform.texturePath = MakeAssetId(file);
                            uniform.texture = m_Resources.LoadTexture(file);
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }
            if (!uniform.texturePath.empty() && ImGui::SmallButton("Clear texture")) {
                uniform.texturePath.clear();
                uniform.texture = {};
            }
            break;
        }
        ImGui::PopID();
    }
}

void Editor::DrawProperties() {
    ImGui::Begin("Properties");
    if (m_Playing) {
        ImGui::BeginDisabled();
    }

    hyko::Entity* entity = m_Scene.Find(m_Selected);
    if (entity == nullptr) {
        ImGui::SeparatorText("Entity");
        ImGui::TextUnformatted("No entity selected");
    } else {
        ImGui::SeparatorText("Entity");
        bool active = entity->active;
        if (ImGui::Checkbox("Active##entity_active", &active)) {
            m_Scene.SetActive(entity->id, active);
        }
        const ImGuiID nameId = ImGui::GetID("##name");
        const bool editingName = ImGui::GetActiveID() == nameId;
        if (m_NameEditId != entity->id ||
            (!editingName && std::strcmp(m_NameBuffer, entity->name.c_str()) != 0)) {
            m_NameEditId = entity->id;
            std::snprintf(m_NameBuffer, sizeof(m_NameBuffer), "%s", entity->name.c_str());
        }
        ImGui::TextUnformatted("Name");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##name", m_NameBuffer, sizeof(m_NameBuffer))) {
            if (m_NameBuffer[0] != '\0') {
                m_Scene.Rename(entity->id, m_NameBuffer);
            }
        }
        char tagBuffer[128]{};
        std::snprintf(tagBuffer, sizeof(tagBuffer), "%s", entity->tag.c_str());
        ImGui::TextUnformatted("Tag");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputText("##tag", tagBuffer, sizeof(tagBuffer))) {
            m_Scene.SetTag(entity->id, tagBuffer);
        }

        if (!m_Playing && !entity->transform) {
            m_Scene.AddComponent(entity->id, hyko::ComponentType::Transform);
        }
        if (entity->transform) {
            ImGui::PushID("Transform");
            const SectionMenu menu = DrawSectionHeader("Transform", false);
            if (menu.open) {
                hyko::TransformComponent& transform = *entity->transform;
                struct EulerDrag {
                    hyko::EntityId entity = hyko::kNullEntity;
                    float degrees[3] = {};
                    bool active = false;
                };
                static EulerDrag euler;
                if (menu.reset) {
                    transform.position = glm::vec3(0.0f);
                    transform.rotation = glm::quat{1.0f, 0.0f, 0.0f, 0.0f};
                    transform.scale = glm::vec3(1.0f);
                    euler.active = false;
                }
                if (euler.entity != entity->id || !euler.active) {
                    const glm::vec3 radians = glm::eulerAngles(transform.rotation);
                    euler.degrees[0] = radians.x * (180.0f / kPi);
                    euler.degrees[1] = radians.y * (180.0f / kPi);
                    euler.degrees[2] = radians.z * (180.0f / kPi);
                    euler.entity = entity->id;
                }
                ImGui::TextUnformatted("Position");
                DragAxes3("position", &transform.position.x, 0.05f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Rotation");
                const AxisEdit3 rotationEdit = DragAxes3("rotation", euler.degrees, 0.4f, 0.0f, 0.0f);
                if (rotationEdit.x || rotationEdit.y || rotationEdit.z) {
                    const float toRadians = kPi / 180.0f;
                    transform.rotation = glm::quat(glm::vec3(
                        euler.degrees[0] * toRadians,
                        euler.degrees[1] * toRadians,
                        euler.degrees[2] * toRadians));
                }
                euler.active = rotationEdit.active;
                ImGui::TextUnformatted("Scale");
                const AxisEdit3 scaleEdit = DragAxes3("scale", &transform.scale.x, 0.02f, 0.0f, 0.0f);
                if (ImGui::GetIO().KeyShift && (scaleEdit.x || scaleEdit.y || scaleEdit.z)) {
                    const float value =
                        scaleEdit.z ? transform.scale.z : (scaleEdit.y ? transform.scale.y : transform.scale.x);
                    transform.scale = glm::vec3(value);
                }
            }
            ImGui::PopID();
        }

        if (entity->shape) {
            ImGui::PushID("Shape");
            const SectionMenu menu = DrawSectionHeader("Shape", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Shape);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->shape = hyko::ShapeComponent{};
                }
                hyko::ShapeComponent& shape = *entity->shape;
                static constexpr const char* kShapeKinds[] = {
                    "Square",
                    "Circle",
                    "Triangle",
                    "Diamond",
                    "Hexagon",
                    "Star",
                };
                int kindIndex = static_cast<int>(shape.kind);
                ImGui::TextUnformatted("Kind");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##kind", &kindIndex, kShapeKinds, IM_ARRAYSIZE(kShapeKinds))) {
                    shape.kind = static_cast<hyko::ShapeKind>(kindIndex);
                }
                ImGui::TextUnformatted("Color");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit4("##color", &shape.color.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
                EditBlendMode(shape.blend);
                EditShaderSurface(shape.shader.vertexPath, shape.shader.fragmentPath, shape.shader.shader, shape.shader.uniforms);
                DrawSorting(shape.sortingLayer, shape.orderInLayer);
            }
            ImGui::PopID();
        }

        if (entity->sprite) {
            ImGui::PushID("Sprite");
            const SectionMenu menu = DrawSectionHeader("Sprite", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Sprite);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->sprite = hyko::SpriteComponent{};
                }
                hyko::SpriteComponent& sprite = *entity->sprite;

                const hyko::SpriteAsset* spriteAsset = m_Resources.Get(sprite.asset);
                std::string spriteLabel = "No sprite";
                if (spriteAsset != nullptr) {
                    spriteLabel = spriteAsset->DisplayName();
                } else if (!sprite.spritePath.empty()) {
                    spriteLabel = sprite.spritePath;
                }
                ImGui::TextUnformatted("Sprite");
                if (spriteAsset != nullptr && spriteAsset->GetTexture() != nullptr) {
                    const hyko::TextureRegion frame = spriteAsset->Frame(0);
                    ImGui::Image(
                        static_cast<ImTextureID>(spriteAsset->GetTexture()->Id()),
                        ImVec2(36.0f, 36.0f),
                        ImVec2(frame.uvMin.x, frame.uvMax.y),
                        ImVec2(frame.uvMax.x, frame.uvMin.y));
                    ImGui::SameLine();
                }
                ImGui::BeginGroup();
                ImGui::TextUnformatted(spriteLabel.c_str());
                if (spriteAsset != nullptr && !spriteAsset->Path().empty()) {
                    ImGui::TextDisabled("%s", spriteAsset->Path().filename().string().c_str());
                }
                ImGui::EndGroup();
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSpritePath(path)) {
                                AssignSprite(sprite, m_Resources.LoadSprite(path));
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::Button("Select Sprite...")) {
                    OpenSpritePickerForSprite(entity->id);
                }
                if (!sprite.spritePath.empty()) {
                    ImGui::SameLine();
                }
                if (!sprite.spritePath.empty() && ImGui::Button("Clear Sprite")) {
                    sprite.spritePath.clear();
                    sprite.asset = {};
                    sprite.animation.clear();
                    sprite.frame = 0;
                    sprite.accumulator = 0.0f;
                    sprite.framesPerSecond = 0.0f;
                }

                if (spriteAsset != nullptr) {
                    ImGui::TextUnformatted("Animation");
                    const std::string preview = sprite.animation.empty() ? std::string("None") : sprite.animation;
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::BeginCombo("##animation", preview.c_str())) {
                        if (ImGui::Selectable("None", sprite.animation.empty())) {
                            sprite.animation.clear();
                            sprite.frame = 0;
                            sprite.accumulator = 0.0f;
                        }
                        for (const hyko::SpriteClip& clip : spriteAsset->Clips()) {
                            if (ImGui::Selectable(clip.name.c_str(), sprite.animation == clip.name)) {
                                sprite.animation = clip.name;
                                sprite.frame = 0;
                                sprite.accumulator = 0.0f;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    if (sprite.animation.empty()) {
                        int frame = sprite.frame;
                        const int last = std::max(0, spriteAsset->FrameCount() - 1);
                        if (DragInputInt("frame", "Frame", &frame, 0.15f, 0, last)) {
                            sprite.frame = frame;
                        }
                    } else {
                        float fps = sprite.framesPerSecond;
                        if (DragInputFloat("fps", "Frames/sec", &fps, 0.05f, 0.0f, 120.0f, "%.2f")) {
                            sprite.framesPerSecond = fps;
                        }
                        ImGui::TextDisabled("0 uses the animation's own speed");
                    }
                }

                ImGui::Checkbox("Flip X", &sprite.flipX);
                ImGui::SameLine();
                ImGui::Checkbox("Flip Y", &sprite.flipY);
                EditBlendMode(sprite.blend);
                EditShaderSurface(sprite.shader.vertexPath, sprite.shader.fragmentPath, sprite.shader.shader, sprite.shader.uniforms);

                ImGui::TextUnformatted("Layer");
                DrawSorting(sprite.sortingLayer, sprite.orderInLayer);
                if (ImGui::Button("Edit Sprite", ImVec2(-FLT_MIN, 0.0f))) {
                    m_SpriteEditor.Show();
                    if (!sprite.spritePath.empty()) {
                        const std::filesystem::path full = ResolveAsset(sprite.spritePath);
                        m_SpriteEditor.OpenFile(full);
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->camera2D) {
            ImGui::PushID("Camera2DController");
            const SectionMenu menu = DrawSectionHeader("Camera 2D Controller", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Camera2DController);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->camera2D = hyko::Camera2DControllerComponent{};
                }
                hyko::Camera2DControllerComponent& ctrl = *entity->camera2D;
                ImGui::SeparatorText("Target Follow");
                const char* preview = "(None)";
                if (const hyko::Entity* target = m_Scene.Find(ctrl.followTarget)) {
                    preview = target->name.c_str();
                }
                if (ImGui::BeginCombo("Target", preview)) {
                    if (ImGui::Selectable("(None)", ctrl.followTarget == hyko::kNullEntity)) {
                        ctrl.followTarget = hyko::kNullEntity;
                    }
                    for (const hyko::Entity& candidate : m_Scene.Entities()) {
                        if (candidate.id == entity->id) {
                            continue;
                        }
                        const bool selected = candidate.id == ctrl.followTarget;
                        ImGui::PushID(static_cast<int>(candidate.id));
                        if (ImGui::Selectable(candidate.name.c_str(), selected)) {
                            ctrl.followTarget = candidate.id;
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::DragFloat2("Follow Offset", &ctrl.followOffset.x, 0.05f);
                ImGui::DragFloat("Smooth Time", &ctrl.smoothTime, 0.01f, 0.0f, 5.0f, "%.2f s");
                ImGui::DragFloat2("Deadzone", &ctrl.deadzone.x, 0.05f, 0.0f, 100.0f);

                ImGui::SeparatorText("World Bounds");
                ImGui::Checkbox("Clamp to Bounds", &ctrl.clampToBounds);
                if (ctrl.clampToBounds) {
                    ImGui::DragFloat2("Bounds Min", &ctrl.boundsMin.x, 0.1f);
                    ImGui::DragFloat2("Bounds Max", &ctrl.boundsMax.x, 0.1f);
                }

                ImGui::SeparatorText("Screen Shake");
                ImGui::DragFloat("Trauma Decay", &ctrl.traumaDecay, 0.05f, 0.0f, 20.0f);
                ImGui::DragFloat("Max Offset", &ctrl.maxShakeOffset, 0.02f, 0.0f, 10.0f);
                ImGui::DragFloat("Max Angle", &ctrl.maxShakeAngleDegrees, 0.1f, 0.0f, 45.0f, "%.1f deg");
                ImGui::DragFloat("Frequency", &ctrl.shakeFrequency, 0.5f, 1.0f, 100.0f);

                ImGui::SeparatorText("Pixel Perfect");
                ImGui::Checkbox("Snap to Pixel Grid", &ctrl.pixelPerfect);
                if (ctrl.pixelPerfect) {
                    ImGui::DragFloat("Pixels Per Unit", &ctrl.pixelsPerUnit, 1.0f, 1.0f, 512.0f, "%.1f");
                }
            }
            ImGui::PopID();
        }

        if (entity->camera3D) {
            ImGui::PushID("Camera3DController");
            const SectionMenu menu = DrawSectionHeader("Camera 3D Controller", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Camera3DController);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->camera3D = hyko::Camera3DControllerComponent{};
                }
                hyko::Camera3DControllerComponent& ctrl = *entity->camera3D;
                const char* modes[] = {"Third Person", "First Person"};
                int mode = ctrl.mode == hyko::Camera3DMode::FirstPerson ? 1 : 0;
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##camera3d-mode", &mode, modes, 2)) {
                    ctrl.mode = mode == 1 ? hyko::Camera3DMode::FirstPerson : hyko::Camera3DMode::ThirdPerson;
                }
                const char* preview = "(None)";
                if (const hyko::Entity* target = m_Scene.Find(ctrl.target)) {
                    preview = target->name.c_str();
                }
                if (ImGui::BeginCombo("Target", preview)) {
                    if (ImGui::Selectable("(None)", ctrl.target == hyko::kNullEntity)) {
                        ctrl.target = hyko::kNullEntity;
                    }
                    for (const hyko::Entity& candidate : m_Scene.Entities()) {
                        if (candidate.id == entity->id) {
                            continue;
                        }
                        const bool selected = candidate.id == ctrl.target;
                        ImGui::PushID(static_cast<int>(candidate.id));
                        if (ImGui::Selectable(candidate.name.c_str(), selected)) {
                            ctrl.target = candidate.id;
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::DragFloat("Yaw", &ctrl.yawDegrees, 0.5f, 0.0f, 0.0f, "%.1f deg");
                ImGui::DragFloat("Pitch", &ctrl.pitchDegrees, 0.5f, ctrl.minPitchDegrees, ctrl.maxPitchDegrees, "%.1f deg");
                ImGui::DragFloat("Min Pitch", &ctrl.minPitchDegrees, 0.5f, -89.0f, 89.0f, "%.1f");
                ImGui::DragFloat("Max Pitch", &ctrl.maxPitchDegrees, 0.5f, -89.0f, 89.0f, "%.1f");
                if (ctrl.mode == hyko::Camera3DMode::ThirdPerson) {
                    ImGui::DragFloat3("Pivot Offset", &ctrl.pivotOffset.x, 0.05f);
                    ImGui::DragFloat("Distance", &ctrl.distance, 0.05f, ctrl.minDistance, ctrl.maxDistance, "%.2f");
                    ImGui::DragFloat("Min Distance", &ctrl.minDistance, 0.05f, 0.05f, 100.0f, "%.2f");
                    ImGui::DragFloat("Max Distance", &ctrl.maxDistance, 0.05f, 0.05f, 200.0f, "%.2f");
                    ImGui::DragFloat("Zoom Step", &ctrl.zoomStep, 0.05f, 0.0f, 10.0f, "%.2f");
                    ImGui::Checkbox("Collision Pullback", &ctrl.collisionPullback);
                    if (ctrl.collisionPullback) {
                        ImGui::DragFloat("Collision Radius", &ctrl.collisionRadius, 0.01f, 0.0f, 2.0f, "%.2f");
                    }
                    ImGui::Checkbox("Look With Right Mouse", &ctrl.requireRightMouse);
                } else {
                    ImGui::DragFloat3("Eye Offset", &ctrl.eyeOffset.x, 0.05f);
                }
                ImGui::Checkbox("Mouse Look", &ctrl.mouseLook);
                ImGui::DragFloat("Sensitivity", &ctrl.mouseSensitivity, 0.01f, 0.0f, 2.0f, "%.2f deg/px");
                ImGui::DragFloat("Position Smooth", &ctrl.positionSmoothTime, 0.01f, 0.0f, 2.0f, "%.2f s");
                ImGui::DragFloat("Rotation Smooth", &ctrl.rotationSmoothTime, 0.01f, 0.0f, 2.0f, "%.2f s");
                ImGui::SeparatorText("Screen Shake");
                ImGui::DragFloat("Trauma Decay", &ctrl.traumaDecay, 0.05f, 0.0f, 20.0f);
                ImGui::DragFloat("Max Offset", &ctrl.maxShakeOffset, 0.02f, 0.0f, 5.0f);
                ImGui::DragFloat("Max Angle", &ctrl.maxShakeAngleDegrees, 0.1f, 0.0f, 45.0f, "%.1f deg");
                ImGui::DragFloat("Frequency", &ctrl.shakeFrequency, 0.5f, 1.0f, 100.0f);
            }
            ImGui::PopID();
        }

        if (entity->light2D) {
            ImGui::PushID("Light2D");
            const SectionMenu menu = DrawSectionHeader("Light 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Light2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->light2D = hyko::Light2DComponent{};
                }
                hyko::Light2DComponent& light = *entity->light2D;
                const char* types[] = {"Point", "Spot"};
                int typeIdx = static_cast<int>(light.type);
                if (ImGui::Combo("Type", &typeIdx, types, 2)) {
                    light.type = static_cast<hyko::Light2DType>(typeIdx);
                }
                ImGui::ColorEdit3("Color", &light.color.x);
                ImGui::DragFloat("Intensity", &light.intensity, 0.05f, 0.0f, 20.0f);
                ImGui::DragFloat("Radius", &light.radius, 0.1f, 0.05f, 200.0f);
                ImGui::DragFloat("Falloff", &light.falloff, 0.05f, 0.05f, 10.0f);
                if (light.type == hyko::Light2DType::Spot) {
                    ImGui::DragFloat("Inner Angle", &light.innerAngleDegrees, 0.5f, 0.0f, 180.0f, "%.1f deg");
                    ImGui::DragFloat("Outer Angle", &light.outerAngleDegrees, 0.5f, 0.0f, 180.0f, "%.1f deg");
                }
                ImGui::Checkbox("Cast Shadows", &light.castShadows);
                ImGui::DragFloat("Z Height", &light.zHeight, 0.05f, 0.05f, 20.0f);
            }
            ImGui::PopID();
        }

        if (entity->light3D) {
            ImGui::PushID("Light3D");
            const SectionMenu menu = DrawSectionHeader("Light 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Light3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->light3D = hyko::Light3DComponent{};
                }
                hyko::Light3DComponent& light = *entity->light3D;
                const char* types[] = {"Directional", "Point", "Spot"};
                int typeIdx = static_cast<int>(light.type);
                if (ImGui::Combo("Type", &typeIdx, types, 3)) {
                    light.type = static_cast<hyko::Light3DType>(typeIdx);
                }
                ImGui::ColorEdit3("Color", &light.color.x);
                ImGui::DragFloat("Intensity", &light.intensity, 0.05f, 0.0f, 50.0f);
                if (light.type != hyko::Light3DType::Directional) {
                    ImGui::DragFloat("Range", &light.range, 0.1f, 0.05f, 500.0f);
                }
                if (light.type == hyko::Light3DType::Spot) {
                    ImGui::DragFloat("Inner Angle", &light.innerAngleDegrees, 0.5f, 0.0f, 89.0f, "%.1f deg");
                    ImGui::DragFloat("Outer Angle", &light.outerAngleDegrees, 0.5f, 0.0f, 89.0f, "%.1f deg");
                    if (light.outerAngleDegrees < light.innerAngleDegrees) {
                        light.outerAngleDegrees = light.innerAngleDegrees;
                    }
                }
                ImGui::Checkbox("Cast Shadows", &light.castShadows);
                SectionNote("The light points along the entity's local down axis. Rotate the entity to aim it.");
            }
            ImGui::PopID();
        }

        if (entity->skybox) {
            ImGui::PushID("Skybox");
            const SectionMenu menu = DrawSectionHeader("Skybox", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Skybox);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->skybox = hyko::SkyboxComponent{};
                }
                hyko::SkyboxComponent& sky = *entity->skybox;
                const char* modes[] = {"Procedural", "HDRI"};
                int mode = static_cast<int>(sky.mode);
                if (ImGui::Combo("Mode", &mode, modes, 2)) {
                    sky.mode = static_cast<hyko::SkyboxMode>(mode);
                }
                if (sky.mode == hyko::SkyboxMode::Procedural) {
                    ImGui::ColorEdit3("Zenith", &sky.zenith.x);
                    ImGui::ColorEdit3("Horizon", &sky.horizon.x);
                    ImGui::ColorEdit3("Ground", &sky.ground.x);
                    ImGui::DragFloat("Sun Size", &sky.sunSize, 0.001f, 0.001f, 0.5f, "%.3f rad");
                    SectionNote("The sun disc follows the first directional light.");
                } else {
                    ImGui::TextUnformatted("Equirectangular image");
                    if (EditText("##hdri-path", sky.hdriPath, 512)) {
                        sky.resolvedHdri = sky.hdriPath.empty() ? std::filesystem::path{} : ResolveAsset(sky.hdriPath);
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                            const char* text = static_cast<const char*>(payload->Data);
                            if (text != nullptr) {
                                const std::filesystem::path file(text);
                                if (IsImagePath(file)) {
                                    sky.hdriPath = MakeAssetId(file);
                                    sky.resolvedHdri = file;
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (!sky.hdriPath.empty() && ImGui::SmallButton("Clear HDRI")) {
                        sky.hdriPath.clear();
                        sky.resolvedHdri.clear();
                    }
                    SectionNote("Drop an .hdr or image equirectangular map.");
                }
                ImGui::DragFloat("Exposure", &sky.exposure, 0.01f, 0.0f, 20.0f, "%.2f");
                ImGui::Checkbox("Image-based lighting", &sky.ibl);
            }
            ImGui::PopID();
        }

        if (entity->shadowCaster2D) {
            ImGui::PushID("ShadowCaster2D");
            const SectionMenu menu = DrawSectionHeader("Shadow Caster 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::ShadowCaster2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->shadowCaster2D = hyko::ShadowCaster2DComponent{};
                }
                hyko::ShadowCaster2DComponent& caster = *entity->shadowCaster2D;
                ImGui::DragFloat2("Offset", &caster.offset.x, 0.05f);
                ImGui::DragFloat2("Half Extents", &caster.halfExtents.x, 0.05f, 0.01f, 100.0f);
            }
            ImGui::PopID();
        }

        if (entity->particles) {
            ImGui::PushID("Particles");
            if (m_Playing) {
                // Keep the emitter controls editable when "Live edit" is enabled.
                ImGui::EndDisabled();
                ImGui::Checkbox("Live edit", &m_LiveParticles);
                if (!m_LiveParticles) {
                    ImGui::BeginDisabled();
                }
            }

            ImGui::PushID("Particles emitter");
            const SectionMenu menu = DrawSectionHeader("Particles", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::ParticleEmitter);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->particles = hyko::ParticleEmitterComponent{};
                }
                hyko::ParticleEmitterComponent& emitter = *entity->particles;

                const bool lockFields = m_Playing && !m_LiveParticles;
                if (lockFields) {
                    ImGui::EndDisabled();
                }
                ImGui::TextUnformatted(m_Scene.ParticlesPlaying(entity->id) ? "Emitting" : "Stopped");
                if (ImGui::Button("Play")) {
                    m_Scene.PlayParticles(entity->id);
                }
                ImGui::SameLine();
                if (ImGui::Button("Stop")) {
                    m_Scene.StopParticles(entity->id);
                }
                static int burstCount = 16;
                DragInputInt("burst-count", "Burst count", &burstCount, 1.0f, 1, 4096);
                if (ImGui::Button("Burst")) {
                    m_Scene.BurstParticles(entity->id, burstCount);
                }
                if (lockFields) {
                    ImGui::BeginDisabled();
                }

                ImGui::SeparatorText("Spawn");
                DragInputFloat("spawn-rate", "Rate", &emitter.spawnRate, 0.2f, 0.0f, 1000.0f, "%.2f");
                DragInputFloat("lifetime", "Lifetime", &emitter.lifetime, 0.05f, 0.0f, 60.0f, "%.2f");
                ImGui::Checkbox("Looping", &emitter.looping);
                if (!emitter.looping) {
                    DragInputFloat("duration", "Duration", &emitter.duration, 0.05f, 0.0f, 60.0f, "%.2f");
                }
                ImGui::Checkbox("Play on start", &emitter.playOnStart);

                ImGui::SeparatorText("Velocity");
                {
                    AxisEdit3 edit = DragAxes3("velocity", &emitter.velocity.x, 0.02f, -50.0f, 50.0f);
                    (void)edit;
                }
                {
                    AxisEdit3 edit = DragAxes3("velocity-variance", &emitter.velocityVariance.x, 0.02f, 0.0f, 50.0f);
                    (void)edit;
                }
                DragInputFloat("gravity", "Gravity", &emitter.gravityScale, 0.02f, -50.0f, 50.0f, "%.2f");
                DragInputFloat("drag", "Drag", &emitter.drag, 0.02f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Local space", &emitter.localSpace);

                ImGui::SeparatorText("Shape");
                const char* shapes[] = {"Point", "Circle", "Box", "Cone", "Sphere", "Hemisphere"};
                int shapeIndex = static_cast<int>(emitter.shape);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##particle-shape", &shapeIndex, shapes, IM_ARRAYSIZE(shapes))) {
                    emitter.shape = static_cast<hyko::ParticleShape>(shapeIndex);
                }
                const bool radial = emitter.shape == hyko::ParticleShape::Circle ||
                    emitter.shape == hyko::ParticleShape::Cone || emitter.shape == hyko::ParticleShape::Sphere ||
                    emitter.shape == hyko::ParticleShape::Hemisphere;
                if (radial) {
                    DragInputFloat("shape-radius", "Radius", &emitter.shapeRadius, 0.02f, 0.0f, 100.0f, "%.2f");
                }
                if (emitter.shape == hyko::ParticleShape::Circle || emitter.shape == hyko::ParticleShape::Sphere ||
                    emitter.shape == hyko::ParticleShape::Hemisphere) {
                    ImGui::Checkbox("Surface / edge", &emitter.shapeEdge);
                }
                if (emitter.shape == hyko::ParticleShape::Cone) {
                    DragInputFloat("shape-angle", "Angle", &emitter.shapeAngleDegrees, 0.5f, 0.0f, 180.0f, "%.1f");
                }
                if (emitter.shape == hyko::ParticleShape::Box) {
                    AxisEdit3 edit = DragAxes3("shape-size", &emitter.shapeSize.x, 0.02f, 0.0f, 100.0f);
                    (void)edit;
                }

                ImGui::SeparatorText("Rotation");
                DragInputFloat("rotation", "Rotation", &emitter.rotationDegrees, 0.5f, -360.0f, 360.0f, "%.1f");
                DragInputFloat("rotation-var", "Rotation var", &emitter.rotationVarianceDegrees, 0.5f, 0.0f, 360.0f, "%.1f");
                DragInputFloat("angular", "Angular vel", &emitter.angularVelocityDegrees, 1.0f, -720.0f, 720.0f, "%.1f");
                DragInputFloat(
                    "angular-var",
                    "Angular var",
                    &emitter.angularVelocityVarianceDegrees,
                    1.0f,
                    0.0f,
                    720.0f,
                    "%.1f");

                ImGui::SeparatorText("Appearance");
                float c0[4] = {emitter.colorStart.r, emitter.colorStart.g, emitter.colorStart.b, emitter.colorStart.a};
                if (ImGui::ColorEdit4("Color start", c0, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel)) {
                    emitter.colorStart = glm::vec4(c0[0], c0[1], c0[2], c0[3]);
                }
                float c1[4] = {emitter.colorEnd.r, emitter.colorEnd.g, emitter.colorEnd.b, emitter.colorEnd.a};
                if (ImGui::ColorEdit4("Color end", c1, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel)) {
                    emitter.colorEnd = glm::vec4(c1[0], c1[1], c1[2], c1[3]);
                }
                DragInputFloat("size-start", "Size start", &emitter.sizeStart, 0.02f, 0.0f, 100.0f, "%.2f");
                DragInputFloat("size-end", "Size end", &emitter.sizeEnd, 0.02f, 0.0f, 100.0f, "%.2f");

                ImGui::SeparatorText("Pool");
                DragInputInt("max-particles", "Max particles", &emitter.maxParticles, 1.0f, 1, 4096);

                ImGui::SeparatorText("Sprite (optional)");
                const hyko::SpriteAsset* asset = !emitter.spritePath.empty() ? m_Resources.Get(emitter.asset) : nullptr;
                std::string label = emitter.spritePath.empty() ? "None" : (asset != nullptr ? asset->DisplayName() : emitter.spritePath);
                if (asset != nullptr && asset->GetTexture() != nullptr) {
                    const hyko::TextureRegion frame = asset->Frame(0);
                    ImGui::Image(
                        static_cast<ImTextureID>(asset->GetTexture()->Id()),
                        ImVec2(32.0f, 32.0f),
                        ImVec2(frame.uvMin.x, frame.uvMax.y),
                        ImVec2(frame.uvMax.x, frame.uvMin.y));
                    ImGui::SameLine();
                }
                ImGui::TextUnformatted(label.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSpritePath(path)) {
                                const hyko::SpriteHandle handle = m_Resources.LoadSprite(path);
                                const hyko::SpriteAsset* loaded = m_Resources.Get(handle);
                                if (loaded != nullptr) {
                                    emitter.spritePath = MakeAssetId(loaded->Path());
                                    emitter.asset = handle;
                                    emitter.frame = 0;
                                }
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (ImGui::Button("Select Sprite...##particle")) {
                    OpenSpritePickerForParticles(entity->id);
                }
                if (!emitter.spritePath.empty()) {
                    ImGui::SameLine();
                }
                if (!emitter.spritePath.empty() && ImGui::Button("Clear Sprite")) {
                    emitter.spritePath.clear();
                    emitter.asset = {};
                    emitter.frame = 0;
                }

                if (asset != nullptr) {
                    int frame = emitter.frame;
                    const int last = std::max(0, asset->FrameCount() - 1);
                    if (DragInputInt("particle-frame", "Frame", &frame, 0.15f, 0, last)) {
                        emitter.frame = frame;
                    }
                    DragInputFloat("sheet-fps", "Sheet FPS", &emitter.sheetFps, 0.1f, 0.0f, 60.0f, "%.1f");
                }

                ImGui::SeparatorText("Render");
                const char* renderModes[] = {"Billboard", "Mesh"};
                int renderIndex = static_cast<int>(emitter.renderMode);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##particle-render", &renderIndex, renderModes, IM_ARRAYSIZE(renderModes))) {
                    emitter.renderMode = static_cast<hyko::ParticleRenderMode>(renderIndex);
                }
                if (emitter.renderMode == hyko::ParticleRenderMode::Mesh) {
                    const char* kinds[] = {"Cube", "Sphere", "Plane", "Capsule", "Cylinder"};
                    int kindIndex = static_cast<int>(emitter.meshPrimitive);
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::Combo("##particle-mesh", &kindIndex, kinds, IM_ARRAYSIZE(kinds))) {
                        emitter.meshPrimitive = static_cast<hyko::MeshPrimitive>(kindIndex);
                    }
                    const std::string modelLabel = emitter.meshPath.empty() ? std::string("None") : emitter.meshPath;
                    ImGui::TextUnformatted(modelLabel.c_str());
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                            const char* text = static_cast<const char*>(payload->Data);
                            if (text != nullptr) {
                                const std::filesystem::path path(text);
                                if (IsModelPath(path)) {
                                    emitter.meshPath = MakeAssetId(path);
                                    emitter.mesh = m_Resources.LoadMesh(path);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    if (!emitter.meshPath.empty() && ImGui::Button("Clear Model")) {
                        emitter.meshPath.clear();
                        emitter.mesh = {};
                    }
                }

                ImGui::SeparatorText("Sorting");
                EditBlendMode(emitter.blend);
                DrawSorting(emitter.sortingLayer, emitter.orderInLayer);
            }

            if (m_Playing) {
                if (!m_LiveParticles) {
                    ImGui::EndDisabled();
                }
                ImGui::BeginDisabled();
            }
            ImGui::PopID();
            ImGui::PopID();
        }

        if (entity->tilemap) {
            ImGui::PushID("Tilemap");
            const SectionMenu menu = DrawSectionHeader("Tilemap", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Tilemap);
            } else if (menu.open) {
                if (menu.reset) {
                    hyko::TilemapComponent map;
                    map.cells.assign(static_cast<std::size_t>(map.columns * map.rows), -1);
                    *entity->tilemap = std::move(map);
                }
                hyko::TilemapComponent& map = *entity->tilemap;
                const hyko::SpriteAsset* mapAsset = m_Resources.Get(map.asset);
                std::string spriteLabel = "No sprite";
                if (mapAsset != nullptr && !mapAsset->Path().empty()) {
                    spriteLabel = mapAsset->Path().filename().string();
                } else if (!map.spritePath.empty()) {
                    spriteLabel = map.spritePath;
                }
                ImGui::TextUnformatted(spriteLabel.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSpritePath(path)) {
                                AssignTileSprite(map, m_Resources.LoadSprite(path));
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                int columns = map.columns;
                if (DragInputInt("columns", "Columns", &columns, 0.15f, 1, 256)) {
                    map.Resize(columns, map.rows);
                }
                int rows = map.rows;
                if (DragInputInt("rows", "Rows", &rows, 0.15f, 1, 256)) {
                    map.Resize(map.columns, rows);
                }
                DragInputFloat("tile-size", "Tile size", &map.tileSize, 0.01f, 0.05f, 64.0f, "%.3f");
                ImGui::Checkbox("Generate colliders", &map.generateColliders);
                if (map.generateColliders) {
                    DragInputFloat("tm-friction", "Friction", &map.colliderFriction, 0.01f, 0.0f, 5.0f, "%.2f");
                    DragInputFloat("tm-restitution", "Bounce", &map.colliderRestitution, 0.01f, 0.0f, 1.0f, "%.2f");
                }
                ImGui::TextUnformatted("Layer");
                EditBlendMode(map.blend);
                DrawSorting(map.sortingLayer, map.orderInLayer);
                if (ImGui::Checkbox("Auto-tile", &map.autoTile) && map.autoTile) {
                    hyko::EnsureDefaultAutoTileRule(map);
                }
                if (map.autoTile) {
                    if (map.rules.empty()) {
                        hyko::EnsureDefaultAutoTileRule(map);
                    }
                    m_ActiveRule = std::clamp(m_ActiveRule, 0, static_cast<int>(map.rules.size()) - 1);
                    ImGui::SetNextItemWidth(120.0f);
                    if (ImGui::BeginCombo("Rule", ("Rule " + std::to_string(m_ActiveRule + 1)).c_str())) {
                        for (int index = 0; index < static_cast<int>(map.rules.size()); ++index) {
                            if (ImGui::Selectable(("Rule " + std::to_string(index + 1)).c_str(), index == m_ActiveRule)) {
                                m_ActiveRule = index;
                            }
                        }
                        ImGui::EndCombo();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Add")) {
                        map.rules.push_back(hyko::MakeDefaultAutoTileRule());
                        m_ActiveRule = static_cast<int>(map.rules.size()) - 1;
                        hyko::EnsureTerrain(map);
                    }
                    ImGui::SameLine();
                    ImGui::BeginDisabled(map.rules.size() <= 1);
                    if (ImGui::Button("Remove")) {
                        hyko::RemoveAutoTileRule(map, m_ActiveRule);
                        m_ActiveRule = std::clamp(m_ActiveRule, 0, std::max(0, static_cast<int>(map.rules.size()) - 1));
                    }
                    ImGui::EndDisabled();
                    if (ImGui::Button("Use frames 0-15")) {
                        map.rules[static_cast<std::size_t>(m_ActiveRule)] = hyko::MakeDefaultAutoTileRule();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Rebuild")) {
                        hyko::ResolveAutoTileAll(map);
                    }
                    SectionNote("North=1, East=2, South=4, West=8. The same rule connects. Click a mask, then a tile, to assign it.");
                    hyko::AutoTileRule& rule = map.rules[static_cast<std::size_t>(m_ActiveRule)];
                    const char* maskNames[] = {
                        "Isolated", "N", "E", "NE", "S", "NS", "ES", "NES", "W", "NW", "EW", "NEW", "SW", "NSW", "ESW", "Center"};
                    if (mapAsset != nullptr && mapAsset->GetTexture() != nullptr) {
                        const ImTextureID texture = static_cast<ImTextureID>(mapAsset->GetTexture()->Id());
                        for (int mask = 0; mask < 16; ++mask) {
                            if (mask % 8 != 0) {
                                ImGui::SameLine();
                            }
                            const int frame = std::clamp(rule.frames[static_cast<std::size_t>(mask)], 0, std::max(0, mapAsset->FrameCount() - 1));
                            const hyko::TextureRegion region = mapAsset->Frame(frame);
                            ImGui::PushID(mask);
                            const ImVec2 size(28.0f, 28.0f);
                            ImGui::Image(texture, size, ImVec2(region.uvMin.x, region.uvMax.y), ImVec2(region.uvMax.x, region.uvMin.y));
                            if (mask == m_RuleMask) {
                                ImGui::GetWindowDrawList()->AddRect(
                                    ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), IM_COL32(80, 220, 255, 255), 0.0f, 0, 2.0f);
                            }
                            if (ImGui::IsItemClicked()) {
                                m_RuleMask = mask;
                            }
                            if (ImGui::IsItemHovered()) {
                                ImGui::SetTooltip("%s", maskNames[mask]);
                            }
                            ImGui::PopID();
                        }
                    }
                }
                if (mapAsset != nullptr) {
                    ImGui::TextUnformatted(map.autoTile ? "Assign tile" : "Brush");
                    DrawFramePalette(map.asset, m_BrushFrame);
                } else {
                    ImGui::TextDisabled("Drop a sprite to paint tiles");
                }
            }
            ImGui::PopID();
        }

        if (entity->mesh) {
            ImGui::PushID("Mesh");
            const SectionMenu menu = DrawSectionHeader("Mesh", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Mesh);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->mesh = hyko::MeshComponent{};
                }
                hyko::MeshComponent& mesh = *entity->mesh;
                const char* kinds[] = {"Cube", "Sphere", "Plane", "Capsule", "Cylinder"};
                int kindIndex = static_cast<int>(mesh.primitive);
                ImGui::TextUnformatted("Primitive");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##mesh-primitive", &kindIndex, kinds, IM_ARRAYSIZE(kinds))) {
                    mesh.primitive = static_cast<hyko::MeshPrimitive>(kindIndex);
                }
                ImGui::TextUnformatted("Model");
                const std::string modelLabel = mesh.meshPath.empty() ? std::string("None") : mesh.meshPath;
                ImGui::TextUnformatted(modelLabel.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsModelPath(path)) {
                                mesh.meshPath = MakeAssetId(path);
                                mesh.mesh = m_Resources.LoadMesh(path);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (!mesh.meshPath.empty() && ImGui::Button("Clear Model")) {
                    mesh.meshPath.clear();
                    mesh.mesh = {};
                }
                if (!mesh.meshPath.empty()) {
                    SectionNote("The model file is drawn instead of the primitive.");
                } else {
                    SectionNote("Drop a .gltf or .glb file to replace the primitive.");
                }
            }
            ImGui::PopID();
        }

        if (entity->audioSource) {
            ImGui::PushID("AudioSource");
            const SectionMenu menu = DrawSectionHeader("Audio Source", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::AudioSource);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->audioSource = hyko::AudioSourceComponent{};
                }
                hyko::AudioSourceComponent& source = *entity->audioSource;
                ImGui::TextUnformatted("Clip");
                const std::string clipLabel = source.soundPath.empty() ? std::string("None") : source.soundPath;
                ImGui::TextUnformatted(clipLabel.c_str());
                if (ImGui::BeginDragDropTarget()) {
                    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                        const char* text = static_cast<const char*>(payload->Data);
                        if (text != nullptr) {
                            const std::filesystem::path path(text);
                            if (IsSoundPath(path)) {
                                source.soundPath = MakeAssetId(path);
                                source.sound = m_Resources.LoadSound(path);
                            }
                        }
                    }
                    ImGui::EndDragDropTarget();
                }
                if (!source.soundPath.empty() && ImGui::Button("Clear Clip")) {
                    source.soundPath.clear();
                    source.sound = {};
                }

                const char* buses[] = {"Master", "Music", "SFX"};
                int busIndex = static_cast<int>(source.bus);
                ImGui::TextUnformatted("Bus");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##audio-bus", &busIndex, buses, IM_ARRAYSIZE(buses))) {
                    source.bus = static_cast<hyko::AudioBus>(busIndex);
                }

                ImGui::SliderFloat("Volume", &source.volume, 0.0f, 1.0f, "%.2f");
                ImGui::SliderFloat("Pitch", &source.pitch, 0.1f, 3.0f, "%.2f");
                ImGui::Checkbox("Loop", &source.loop);
                ImGui::Checkbox("Play On Start", &source.playOnStart);
                ImGui::Checkbox("Spatial", &source.spatial);

                if (source.spatial) {
                    const char* rolloffs[] = {"Inverse", "Linear", "Exponential"};
                    int rolloffIndex = static_cast<int>(source.rolloffModel);
                    ImGui::TextUnformatted("Rolloff Model");
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::Combo("##audio-rolloff-model", &rolloffIndex, rolloffs, IM_ARRAYSIZE(rolloffs))) {
                        source.rolloffModel = static_cast<hyko::AudioRolloff>(rolloffIndex);
                    }
                    if (ImGui::DragFloat("Min Distance", &source.minDistance, 0.1f, 0.01f, 1000.0f, "%.2f")) {
                        if (source.minDistance < 0.01f) {
                            source.minDistance = 0.01f;
                        }
                        if (source.maxDistance < source.minDistance) {
                            source.maxDistance = source.minDistance;
                        }
                    }
                    if (ImGui::DragFloat("Max Distance", &source.maxDistance, 0.5f, source.minDistance, 10000.0f, "%.2f")) {
                        if (source.maxDistance < source.minDistance) {
                            source.maxDistance = source.minDistance;
                        }
                    }
                    if (ImGui::DragFloat("Rolloff", &source.rolloff, 0.05f, 0.0f, 10.0f, "%.2f")) {
                        if (source.rolloff < 0.0f) {
                            source.rolloff = 0.0f;
                        }
                    }
                }
                SectionNote("Drop a .wav, .ogg, .mp3, or .flac file from the Content Browser.");
            }
            ImGui::PopID();
        }

        if (entity->material) {
            ImGui::PushID("Material");
            const SectionMenu menu = DrawSectionHeader("Material", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Material);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->material = hyko::MaterialComponent{};
                }
                hyko::MaterialComponent& material = *entity->material;
                EditBlendMode(material.blend);
                const auto textureSlot = [&](const char* label, const char* id, std::string& path, hyko::TextureHandle& handle) {
                    ImGui::TextUnformatted(label);
                    if (EditText(id, path, 512)) {
                        handle = path.empty() ? hyko::TextureHandle{} : m_Resources.LoadTexture(ResolveAsset(path));
                    }
                    if (ImGui::BeginDragDropTarget()) {
                        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
                            const char* text = static_cast<const char*>(payload->Data);
                            if (text != nullptr) {
                                const std::filesystem::path file(text);
                                if (IsImagePath(file)) {
                                    path = MakeAssetId(file);
                                    handle = m_Resources.LoadTexture(file);
                                }
                            }
                        }
                        ImGui::EndDragDropTarget();
                    }
                    ImGui::PushID(id);
                    if (!path.empty() && ImGui::SmallButton("Clear")) {
                        path.clear();
                        handle = {};
                    }
                    ImGui::PopID();
                };
                ImGui::TextUnformatted("Albedo");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit4("##albedo", &material.albedo.x, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
                textureSlot("Albedo texture", "##albedo-path", material.albedoPath, material.albedoTexture);
                textureSlot("Normal map", "##normal-path", material.normalPath, material.normalTexture);
                DragInputFloat("metallic", "Metallic", &material.metallic, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("roughness", "Roughness", &material.roughness, 0.01f, 0.0f, 1.0f, "%.2f");
                textureSlot(
                    "Metallic / roughness",
                    "##mr-path",
                    material.metallicRoughnessPath,
                    material.metallicRoughnessTexture);
                textureSlot("Ambient occlusion", "##ao-path", material.aoPath, material.aoTexture);
                ImGui::TextUnformatted("Emissive");
                ImGui::SetNextItemWidth(-FLT_MIN);
                ImGui::ColorEdit3("##emissive", &material.emissive.x, ImGuiColorEditFlags_NoLabel);
                textureSlot("Emissive map", "##emissive-path", material.emissivePath, material.emissiveTexture);
                SectionNote("Metallic/roughness uses the green and blue channels. Occlusion uses red. Albedo alpha below 1, or a blend other than Alpha, draws back to front.");
                EditShaderSurface(material.shaderVertex, material.shaderFragment, material.shader, material.uniforms);
            }
            ImGui::PopID();
        }

        if (entity->camera) {
            ImGui::PushID("Camera");
            const SectionMenu menu = DrawSectionHeader("Camera", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Camera);
            } else if (menu.open) {
                if (menu.reset) {
                    const bool primary = entity->camera->primary;
                    *entity->camera = hyko::CameraComponent{};
                    entity->camera->primary = primary;
                }
                hyko::CameraComponent& camera = *entity->camera;
                const char* projections[] = {"Orthographic", "Perspective"};
                int projection = static_cast<int>(camera.projection);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##projection", &projection, projections, 2)) {
                    const hyko::ProjectionMode next = static_cast<hyko::ProjectionMode>(projection);
                    if (next != camera.projection) {
                        if (next == hyko::ProjectionMode::Perspective && camera.nearClip <= 0.0f) {
                            camera.nearClip = hyko::CameraComponent::kPerspectiveNear;
                            camera.farClip = hyko::CameraComponent::kPerspectiveFar;
                        }
                        camera.projection = next;
                    }
                }
                if (camera.projection == hyko::ProjectionMode::Orthographic) {
                    float size = camera.orthographicSize;
                    if (DragInputFloat("ortho-size", "Size", &size, 0.05f, 0.05f, 200.0f, "%.2f")) {
                        camera.orthographicSize = size;
                    }
                } else {
                    DragInputFloat("fov", "Field of view", &camera.fovYDegrees, 0.1f, 1.0f, 179.0f, "%.1f");
                }
                const float nearMin = camera.projection == hyko::ProjectionMode::Perspective ? 0.01f : -100000.0f;
                DragInputFloat("near", "Near", &camera.nearClip, 0.1f, nearMin, 100000.0f, "%.2f");
                DragInputFloat("far", "Far", &camera.farClip, 0.1f, nearMin, 100000.0f, "%.2f");
                if (camera.projection == hyko::ProjectionMode::Perspective && camera.nearClip <= 0.0f) {
                    camera.nearClip = hyko::CameraComponent::kPerspectiveNear;
                }
                if (camera.nearClip >= camera.farClip) {
                    camera.farClip = camera.nearClip + 0.01f;
                }
                ImGui::TextUnformatted("Viewport");
                DragInputFloat("rect-min-x", "Rect min X", &camera.rectMin.x, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("rect-min-y", "Rect min Y", &camera.rectMin.y, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("rect-max-x", "Rect max X", &camera.rectMax.x, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("rect-max-y", "Rect max Y", &camera.rectMax.y, 0.01f, 0.0f, 1.0f, "%.2f");
                camera.ClampViewportRect();
                bool primary = camera.primary;
                if (ImGui::Checkbox("Primary", &primary)) {
                    if (primary) {
                        for (const hyko::Entity& other : m_Scene.Entities()) {
                            if (other.id == entity->id || !other.camera) {
                                continue;
                            }
                            hyko::Entity* mutableOther = m_Scene.Find(other.id);
                            if (mutableOther != nullptr && mutableOther->camera) {
                                mutableOther->camera->primary = false;
                            }
                        }
                    }
                    camera.primary = primary;
                }
            }
            ImGui::PopID();
        }

        if (entity->collider) {
            ImGui::PushID("BoxCollider");
            const SectionMenu menu = DrawSectionHeader("Box Collider", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::BoxCollider);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->collider = hyko::BoxColliderComponent{};
                }
                hyko::BoxColliderComponent& collider = *entity->collider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Half size");
                DragAxes("extents", &collider.halfExtents.x, 0.02f, 0.0f, 100.0f);
                collider.halfExtents.x = std::max(collider.halfExtents.x, 0.0f);
                collider.halfExtents.y = std::max(collider.halfExtents.y, 0.0f);
                DragInputFloat("friction", "Friction", &collider.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &collider.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &collider.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &collider.sensor);
                ImGui::Checkbox("One way", &collider.oneWay);
                int cat = static_cast<int>(collider.categoryBits & 0xFFFFu);
                if (ImGui::InputInt("Category bits", &cat)) {
                    collider.categoryBits = static_cast<std::uint64_t>(std::max(cat, 0));
                }
                int mask = static_cast<int>(collider.maskBits & 0xFFFFu);
                if (ImGui::InputInt("Mask bits", &mask)) {
                    collider.maskBits = mask < 0 ? hyko::PhysicsLayer2D::All : static_cast<std::uint64_t>(mask);
                }
            }
            ImGui::PopID();
        }

        if (entity->circleCollider) {
            ImGui::PushID("CircleCollider2D");
            const SectionMenu menu = DrawSectionHeader("Circle Collider 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CircleCollider2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->circleCollider = hyko::CircleCollider2DComponent{};
                }
                hyko::CircleCollider2DComponent& c = *entity->circleCollider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &c.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &c.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                DragInputFloat("friction", "Friction", &c.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &c.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &c.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &c.sensor);
            }
            ImGui::PopID();
        }

        if (entity->capsuleCollider) {
            ImGui::PushID("CapsuleCollider2D");
            const SectionMenu menu = DrawSectionHeader("Capsule Collider 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CapsuleCollider2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->capsuleCollider = hyko::CapsuleCollider2DComponent{};
                }
                hyko::CapsuleCollider2DComponent& c = *entity->capsuleCollider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &c.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &c.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                DragInputFloat("height", "Height", &c.height, 0.01f, 0.02f, 100.0f, "%.2f");
                DragInputFloat("friction", "Friction", &c.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &c.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &c.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &c.sensor);
            }
            ImGui::PopID();
        }

        if (entity->polygonCollider) {
            ImGui::PushID("PolygonCollider2D");
            const SectionMenu menu = DrawSectionHeader("Polygon Collider 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::PolygonCollider2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->polygonCollider = hyko::PolygonCollider2DComponent{};
                }
                hyko::PolygonCollider2DComponent& p = *entity->polygonCollider;
                ImGui::TextUnformatted("Offset");
                DragAxes("offset", &p.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("friction", "Friction", &p.friction, 0.01f, 0.0f, 5.0f, "%.2f");
                DragInputFloat("restitution", "Bounce", &p.restitution, 0.01f, 0.0f, 1.0f, "%.2f");
                DragInputFloat("density", "Density", &p.density, 0.01f, 0.0f, 50.0f, "%.2f");
                ImGui::Checkbox("Sensor", &p.sensor);
                ImGui::Text("Vertices: %zu", p.points.size());
                for (std::size_t i = 0; i < p.points.size(); ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    DragAxes("pt", &p.points[i].x, 0.02f, 0.0f, 0.0f);
                    ImGui::PopID();
                }
                if (p.points.size() < 8 && ImGui::SmallButton("Add Vertex")) {
                    p.points.push_back(glm::vec2(0.0f, 0.0f));
                }
                if (p.points.size() > 3) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Remove Last")) {
                        p.points.pop_back();
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->joint2D) {
            ImGui::PushID("Joint2D");
            const SectionMenu menu = DrawSectionHeader("Joint 2D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Joint2D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->joint2D = hyko::Joint2DComponent{};
                }
                hyko::Joint2DComponent& j = *entity->joint2D;
                const char* jointTypes[] = {"Distance", "Revolute", "Weld", "Prismatic"};
                int jt = static_cast<int>(j.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##joint-type", &jt, jointTypes, 4)) {
                    j.type = static_cast<hyko::Joint2DType>(jt);
                }
                int connected = static_cast<int>(j.connectedEntity);
                if (ImGui::InputInt("Connected ID", &connected)) {
                    j.connectedEntity = connected > 0 ? static_cast<hyko::EntityId>(connected) : hyko::kNullEntity;
                }
                ImGui::TextUnformatted("Local Anchor A");
                DragAxes("anchorA", &j.localAnchorA.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Local Anchor B");
                DragAxes("anchorB", &j.localAnchorB.x, 0.02f, 0.0f, 0.0f);
                ImGui::Checkbox("Collide connected", &j.collideConnected);
                if (j.type == hyko::Joint2DType::Distance) {
                    DragInputFloat("length", "Length", &j.length, 0.02f, 0.01f, 100.0f, "%.2f");
                    ImGui::Checkbox("Enable spring", &j.enableSpring);
                    if (j.enableSpring) {
                        DragInputFloat("hertz", "Hertz", &j.hertz, 0.05f, 0.0f, 30.0f, "%.2f");
                        DragInputFloat("damping", "Damping", &j.dampingRatio, 0.02f, 0.0f, 2.0f, "%.2f");
                    }
                } else if (j.type == hyko::Joint2DType::Revolute) {
                    ImGui::Checkbox("Enable limit", &j.enableLimit);
                    if (j.enableLimit) {
                        DragInputFloat("lowerAngle", "Lower angle", &j.lowerAngle, 0.02f, -3.14f, 3.14f, "%.2f");
                        DragInputFloat("upperAngle", "Upper angle", &j.upperAngle, 0.02f, -3.14f, 3.14f, "%.2f");
                    }
                    ImGui::Checkbox("Enable motor", &j.enableMotor);
                    if (j.enableMotor) {
                        DragInputFloat("motorSpeed", "Motor speed", &j.motorSpeed, 0.05f, -50.0f, 50.0f, "%.2f");
                        DragInputFloat("maxTorque", "Max torque", &j.maxMotorTorque, 0.1f, 0.0f, 1000.0f, "%.2f");
                    }
                } else if (j.type == hyko::Joint2DType::Weld) {
                    DragInputFloat("linearHertz", "Linear hertz", &j.linearHertz, 0.05f, 0.0f, 30.0f, "%.2f");
                    DragInputFloat("angularHertz", "Angular hertz", &j.angularHertz, 0.05f, 0.0f, 30.0f, "%.2f");
                } else if (j.type == hyko::Joint2DType::Prismatic) {
                    ImGui::TextUnformatted("Local Axis A");
                    DragAxes("axisA", &j.localAxisA.x, 0.02f, 0.0f, 0.0f);
                    ImGui::Checkbox("Enable limit", &j.enableLimit);
                    if (j.enableLimit) {
                        DragInputFloat("lowerTrans", "Lower limit", &j.lowerTranslation, 0.02f, -100.0f, 100.0f, "%.2f");
                        DragInputFloat("upperTrans", "Upper limit", &j.upperTranslation, 0.02f, -100.0f, 100.0f, "%.2f");
                    }
                    ImGui::Checkbox("Enable motor", &j.enableMotor);
                    if (j.enableMotor) {
                        DragInputFloat("motorSpeed", "Motor speed", &j.motorSpeed, 0.05f, -50.0f, 50.0f, "%.2f");
                        DragInputFloat("maxForce", "Max force", &j.maxMotorForce, 0.1f, 0.0f, 1000.0f, "%.2f");
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->rigidbody) {
            ImGui::PushID("Rigidbody");
            const SectionMenu menu = DrawSectionHeader("Rigidbody", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Rigidbody);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->rigidbody = hyko::RigidbodyComponent{};
                }
                hyko::RigidbodyComponent& body = *entity->rigidbody;
                const char* types[] = {"Static", "Kinematic", "Dynamic"};
                int type = static_cast<int>(body.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##body-type", &type, types, 3)) {
                    body.type = static_cast<hyko::BodyType>(type);
                }
                DragInputFloat("gravity", "Gravity", &body.gravityScale, 0.01f, -10.0f, 10.0f, "%.2f");
                DragInputFloat("damping", "Damping", &body.linearDamping, 0.01f, 0.0f, 20.0f, "%.2f");
                ImGui::Checkbox("Fixed rotation", &body.fixedRotation);
            }
            ImGui::PopID();
        }

        if (entity->boxCollider3D) {
            ImGui::PushID("BoxCollider3D");
            const SectionMenu menu = DrawSectionHeader("Box Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::BoxCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->boxCollider3D = hyko::BoxCollider3DComponent{};
                }
                hyko::BoxCollider3DComponent& collider = *entity->boxCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Half size");
                DragAxes3("extents", &collider.halfExtents.x, 0.02f, 0.0f, 100.0f);
                collider.halfExtents = glm::max(collider.halfExtents, glm::vec3(0.0f));
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->sphereCollider3D) {
            ImGui::PushID("SphereCollider3D");
            const SectionMenu menu = DrawSectionHeader("Sphere Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::SphereCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->sphereCollider3D = hyko::SphereCollider3DComponent{};
                }
                hyko::SphereCollider3DComponent& collider = *entity->sphereCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &collider.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->capsuleCollider3D) {
            ImGui::PushID("CapsuleCollider3D");
            const SectionMenu menu = DrawSectionHeader("Capsule Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CapsuleCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->capsuleCollider3D = hyko::CapsuleCollider3DComponent{};
                }
                hyko::CapsuleCollider3DComponent& collider = *entity->capsuleCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                DragInputFloat("radius", "Radius", &collider.radius, 0.01f, 0.01f, 100.0f, "%.2f");
                DragInputFloat("height", "Height", &collider.height, 0.01f, 0.02f, 100.0f, "%.2f");
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->convexHullCollider3D) {
            ImGui::PushID("ConvexHullCollider3D");
            const SectionMenu menu = DrawSectionHeader("Convex Hull Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::ConvexHullCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->convexHullCollider3D = hyko::ConvexHullCollider3DComponent{};
                }
                hyko::ConvexHullCollider3DComponent& collider = *entity->convexHullCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                ImGui::Checkbox("From mesh", &collider.fromMesh);
                if (!collider.fromMesh) {
                    ImGui::Text("Points: %zu", collider.points.size());
                    for (std::size_t i = 0; i < collider.points.size(); ++i) {
                        ImGui::PushID(static_cast<int>(i));
                        DragAxes3("pt", &collider.points[i].x, 0.02f, 0.0f, 0.0f);
                        ImGui::PopID();
                    }
                    if (ImGui::SmallButton("Add Point")) {
                        collider.points.push_back(glm::vec3(0.0f));
                    }
                    if (collider.points.size() > 4) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Remove Last")) {
                            collider.points.pop_back();
                        }
                    }
                }
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    &collider.density,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->meshCollider3D) {
            ImGui::PushID("MeshCollider3D");
            const SectionMenu menu = DrawSectionHeader("Mesh Collider 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::MeshCollider3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->meshCollider3D = hyko::MeshCollider3DComponent{};
                }
                hyko::MeshCollider3DComponent& collider = *entity->meshCollider3D;
                ImGui::TextUnformatted("Offset");
                DragAxes3("offset", &collider.offset.x, 0.02f, 0.0f, 0.0f);
                const char* kinds[] = {"Cube", "Sphere", "Plane", "Capsule", "Cylinder"};
                int kindIndex = static_cast<int>(collider.primitive);
                ImGui::TextUnformatted("Primitive");
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##mesh-collider-primitive", &kindIndex, kinds, IM_ARRAYSIZE(kinds))) {
                    collider.primitive = static_cast<hyko::MeshPrimitive>(kindIndex);
                }
                ImGui::TextUnformatted("Model");
                EditText("##mesh-collider-path", collider.meshPath, 256);
                EditColliderSurface(
                    collider.friction,
                    collider.restitution,
                    nullptr,
                    collider.sensor,
                    collider.categoryBits,
                    collider.maskBits);
                SectionNote("Mesh colliders are static. A dynamic rigidbody on this entity is simulated as static.");
            }
            ImGui::PopID();
        }

        if (entity->rigidbody3D) {
            ImGui::PushID("Rigidbody3D");
            const SectionMenu menu = DrawSectionHeader("Rigidbody 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Rigidbody3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->rigidbody3D = hyko::Rigidbody3DComponent{};
                }
                hyko::Rigidbody3DComponent& body = *entity->rigidbody3D;
                const char* types[] = {"Static", "Kinematic", "Dynamic"};
                int type = static_cast<int>(body.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##body3d-type", &type, types, 3)) {
                    body.type = static_cast<hyko::BodyType>(type);
                }
                DragInputFloat("gravity", "Gravity", &body.gravityScale, 0.01f, -10.0f, 10.0f, "%.2f");
                DragInputFloat("damping", "Damping", &body.linearDamping, 0.01f, 0.0f, 20.0f, "%.2f");
                DragInputFloat("angular", "Angular damping", &body.angularDamping, 0.01f, 0.0f, 20.0f, "%.2f");
                ImGui::Checkbox("Lock X", &body.lockTranslationX);
                ImGui::SameLine();
                ImGui::Checkbox("Lock Y", &body.lockTranslationY);
                ImGui::SameLine();
                ImGui::Checkbox("Lock Z", &body.lockTranslationZ);
                ImGui::Checkbox("Lock rot X", &body.lockRotationX);
                ImGui::SameLine();
                ImGui::Checkbox("Lock rot Y", &body.lockRotationY);
                ImGui::SameLine();
                ImGui::Checkbox("Lock rot Z", &body.lockRotationZ);
            }
            ImGui::PopID();
        }

        if (entity->joint3D) {
            ImGui::PushID("Joint3D");
            const SectionMenu menu = DrawSectionHeader("Joint 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Joint3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->joint3D = hyko::Joint3DComponent{};
                }
                hyko::Joint3DComponent& joint = *entity->joint3D;
                const char* jointTypes[] = {"Hinge", "Fixed", "Point", "Slider"};
                int kind = static_cast<int>(joint.type);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::Combo("##joint3d-type", &kind, jointTypes, 4)) {
                    joint.type = static_cast<hyko::Joint3DType>(kind);
                }
                int connected = static_cast<int>(joint.connectedEntity);
                if (ImGui::InputInt("Connected ID", &connected)) {
                    joint.connectedEntity = connected > 0 ? static_cast<hyko::EntityId>(connected) : hyko::kNullEntity;
                }
                ImGui::TextUnformatted("Local anchor A");
                DragAxes3("anchorA", &joint.localAnchorA.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Local anchor B");
                DragAxes3("anchorB", &joint.localAnchorB.x, 0.02f, 0.0f, 0.0f);
                ImGui::TextUnformatted("Local axis");
                DragAxes3("axis", &joint.localAxis.x, 0.02f, 0.0f, 0.0f);
                ImGui::Checkbox("Collide connected", &joint.collideConnected);
                if (joint.type == hyko::Joint3DType::Hinge || joint.type == hyko::Joint3DType::Slider) {
                    ImGui::Checkbox("Enable limit", &joint.enableLimit);
                    if (joint.enableLimit) {
                        DragInputFloat("lower", "Lower limit", &joint.lowerLimit, 0.02f, -10.0f, 10.0f, "%.2f");
                        DragInputFloat("upper", "Upper limit", &joint.upperLimit, 0.02f, -10.0f, 10.0f, "%.2f");
                    }
                    ImGui::Checkbox("Enable motor", &joint.enableMotor);
                    if (joint.enableMotor) {
                        DragInputFloat("motorSpeed", "Motor speed", &joint.motorSpeed, 0.05f, -50.0f, 50.0f, "%.2f");
                        DragInputFloat("maxTorque", "Max torque", &joint.maxMotorTorque, 0.1f, 0.0f, 1000.0f, "%.2f");
                    }
                }
            }
            ImGui::PopID();
        }

        if (entity->character3D) {
            ImGui::PushID("CharacterController3D");
            const SectionMenu menu = DrawSectionHeader("Character Controller 3D", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::CharacterController3D);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->character3D = hyko::CharacterController3DComponent{};
                }
                hyko::CharacterController3DComponent& character = *entity->character3D;
                DragInputFloat("radius", "Radius", &character.radius, 0.01f, 0.05f, 5.0f, "%.2f");
                DragInputFloat("height", "Height", &character.height, 0.01f, 0.1f, 10.0f, "%.2f");
                DragInputFloat("slope", "Max slope", &character.maxSlopeDegrees, 0.2f, 0.0f, 89.0f, "%.1f");
                DragInputFloat("step", "Step height", &character.stepHeight, 0.01f, 0.0f, 2.0f, "%.2f");
                DragInputFloat("mass", "Mass", &character.mass, 0.5f, 0.1f, 500.0f, "%.1f");
                EditLayerBits("Category bits", character.categoryBits);
                EditLayerBits("Mask bits", character.maskBits);
            }
            ImGui::PopID();
        }

        if (entity->animator) {
            ImGui::PushID("Animator");
            const SectionMenu menu = DrawSectionHeader("Animator", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Animator);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->animator = hyko::DefaultAnimator();
                }
                const hyko::SpriteAsset* clips = entity->sprite ? m_Resources.Get(entity->sprite->asset) : nullptr;
                const hyko::Skeleton* skeleton = nullptr;
                if (entity->mesh) {
                    if (const hyko::Mesh* mesh = m_Resources.Get(entity->mesh->mesh)) {
                        if (!mesh->GetSkeleton().empty()) {
                            skeleton = &mesh->GetSkeleton();
                        }
                    }
                }
                DrawAnimatorEditor(*entity->animator, clips, skeleton);
            }
            ImGui::PopID();
        }

        if (entity->ui) {
            ImGui::PushID("Ui");
            const SectionMenu menu = DrawSectionHeader("UI", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Ui);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->ui = hyko::UiComponent{};
                }
                const int fbW = m_Framebuffer.Width() > 0 ? m_Framebuffer.Width() : 1280;
                const int fbH = m_Framebuffer.Height() > 0 ? m_Framebuffer.Height() : 720;
                const hyko::Camera gameView = GameCamera(fbW, fbH);
                hyko::Aabb parentBounds = gameView.ViewBoundsXY();
                if (entity->parent != hyko::kNullEntity) {
                    hyko::EntityId cursor = entity->parent;
                    int guard = 0;
                    while (cursor != hyko::kNullEntity && guard < 64) {
                        const hyko::Entity* ancestor = m_Scene.Find(cursor);
                        if (ancestor == nullptr) {
                            break;
                        }
                        if (ancestor->ui) {
                            parentBounds = m_Scene.UiEntityRect(ancestor->id, gameView);
                            break;
                        }
                        cursor = ancestor->parent;
                        ++guard;
                    }
                }
                DrawUiEditor(
                    *entity->ui,
                    parentBounds,
                    m_Resources,
                    [this]() { m_UiEditor.Show(); },
                    [this, id = entity->id]() { OpenSpritePickerForUi(id); },
                    [this, id = entity->id]() {
                        hyko::Entity* target = m_Scene.Find(id);
                        if (target == nullptr || !target->ui) {
                            return;
                        }
                        std::filesystem::path start = ProjectAssets();
                        if (!target->ui->fontPath.empty()) {
                            start = ResolveAsset(target->ui->fontPath).parent_path();
                        }
                        const std::optional<std::filesystem::path> picked = hyko::OpenNativeFile(
                            {{"Font files (*.ttf;*.otf)", "*.ttf;*.otf"}},
                            start);
                        if (!picked) {
                            return;
                        }
                        target->ui->fontPath = MakeAssetId(*picked);
                        target->ui->font = m_Resources.LoadFont(ResolveAsset(target->ui->fontPath));
                    });
                EditBlendMode(entity->ui->blend);
                EditShaderSurface(
                    entity->ui->shader.vertexPath,
                    entity->ui->shader.fragmentPath,
                    entity->ui->shader.shader,
                    entity->ui->shader.uniforms);
            }
            ImGui::PopID();
        }

        if (entity->text) {
            ImGui::PushID("Text");
            const SectionMenu menu = DrawSectionHeader("Text", true);
            if (menu.remove) {
                m_Scene.RemoveComponent(entity->id, hyko::ComponentType::Text);
            } else if (menu.open) {
                if (menu.reset) {
                    *entity->text = hyko::TextComponent{};
                }
                hyko::TextComponent& label = *entity->text;
                ImGui::TextUnformatted("Text");
                EditText("##world-text", label.text, 256);
                DragInputFloat("text-size", "Size", &label.size, 0.01f, 0.05f, 8.0f, "%.2f");
                float color[4] = {label.color.r, label.color.g, label.color.b, label.color.a};
                if (ImGui::ColorEdit4("Color", color, ImGuiColorEditFlags_AlphaBar)) {
                    label.color = glm::vec4(color[0], color[1], color[2], color[3]);
                }
                const char* aligns[] = {"Left", "Center", "Right"};
                int alignIdx = static_cast<int>(label.align);
                if (ImGui::Combo("Align", &alignIdx, aligns, 3)) {
                    label.align = static_cast<hyko::TextAlign>(alignIdx);
                }
                DrawSorting(label.sortingLayer, label.orderInLayer);
                ImGui::Checkbox("Billboard", &label.billboard);
                ImGui::TextDisabled("Font: %s", label.fontPath.empty() ? "(default)" : label.fontPath.c_str());
                if (ImGui::SmallButton("Font...")) {
                    std::filesystem::path start = ProjectAssets();
                    if (!label.fontPath.empty()) {
                        start = ResolveAsset(label.fontPath).parent_path();
                    }
                    const std::optional<std::filesystem::path> picked = hyko::OpenNativeFile(
                        {{"Font files (*.ttf;*.otf)", "*.ttf;*.otf"}},
                        start);
                    if (picked) {
                        label.fontPath = MakeAssetId(*picked);
                        label.font = m_Resources.LoadFont(ResolveAsset(label.fontPath));
                    }
                }
                if (!label.fontPath.empty()) {
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Default Font")) {
                        label.fontPath.clear();
                        label.font = {};
                    }
                }
                EditTextDecoration(label.outline, label.outlineColor, label.shadowOffset, label.shadowColor);
                EditBlendMode(label.blend);
            }
            ImGui::PopID();
        }
    }

    if (m_Playing) {
        ImGui::EndDisabled();
    }
    if (entity != nullptr) {
        DrawScripts(*entity);
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        if (m_Playing) {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("Add Component", ImVec2(-FLT_MIN, 0.0f))) {
            m_ComponentQuery[0] = '\0';
            m_FocusComponentSearch = true;
            ImGui::OpenPopup("AddComponent");
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("Search for a component, or drop a script file here.");
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(240.0f, 0.0f), ImVec2(360.0f, 320.0f));
        if (ImGui::BeginPopup("AddComponent")) {
            if (m_FocusComponentSearch) {
                ImGui::SetKeyboardFocusHere();
                m_FocusComponentSearch = false;
            }
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##component-search", "Search components", m_ComponentQuery, sizeof(m_ComponentQuery));
            const std::string query = LowerCopy(m_ComponentQuery);
            const auto matches = [&](const std::string& name) {
                return query.empty() || LowerCopy(name).find(query) != std::string::npos;
            };
            bool builtinListed = false;
            if (!entity->mesh && matches("Mesh")) {
                builtinListed = true;
                if (ImGui::MenuItem("Mesh")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Mesh);
                }
            }
            if (!entity->material && matches("Material")) {
                builtinListed = true;
                if (ImGui::MenuItem("Material")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Material);
                }
            }
            if (!entity->audioSource && matches("Audio Source")) {
                builtinListed = true;
                if (ImGui::MenuItem("Audio Source")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::AudioSource);
                }
            }
            if (!entity->shape && matches("Shape")) {
                builtinListed = true;
                if (ImGui::MenuItem("Shape")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Shape);
                }
            }
            if (!entity->sprite && matches("Sprite")) {
                builtinListed = true;
                if (ImGui::MenuItem("Sprite")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Sprite);
                }
            }
            if (!entity->camera2D && matches("Camera 2D Controller")) {
                builtinListed = true;
                if (ImGui::MenuItem("Camera 2D Controller")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Camera2DController);
                }
            }
            if (!entity->camera3D && matches("Camera 3D Controller")) {
                builtinListed = true;
                if (ImGui::MenuItem("Camera 3D Controller")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Camera3DController);
                }
            }
            if (!entity->light2D && matches("Light 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Light 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Light2D);
                }
            }
            if (!entity->light3D && matches("Light 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Light 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Light3D);
                }
            }
            if (!entity->skybox && matches("Skybox")) {
                builtinListed = true;
                if (ImGui::MenuItem("Skybox")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Skybox);
                }
            }
            if (!entity->shadowCaster2D && matches("Shadow Caster 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Shadow Caster 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::ShadowCaster2D);
                }
            }
            if (!entity->collider && matches("Box Collider")) {
                builtinListed = true;
                if (ImGui::MenuItem("Box Collider")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::BoxCollider);
                }
            }
            if (!entity->circleCollider && matches("Circle Collider 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Circle Collider 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CircleCollider2D);
                }
            }
            if (!entity->capsuleCollider && matches("Capsule Collider 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Capsule Collider 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CapsuleCollider2D);
                }
            }
            if (!entity->polygonCollider && matches("Polygon Collider 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Polygon Collider 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::PolygonCollider2D);
                }
            }
            if (!entity->joint2D && matches("Joint 2D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Joint 2D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Joint2D);
                }
            }
            if (!entity->rigidbody && matches("Rigidbody")) {
                builtinListed = true;
                if (ImGui::MenuItem("Rigidbody")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Rigidbody);
                }
            }
            if (!entity->boxCollider3D && matches("Box Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Box Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::BoxCollider3D);
                }
            }
            if (!entity->sphereCollider3D && matches("Sphere Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Sphere Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::SphereCollider3D);
                }
            }
            if (!entity->capsuleCollider3D && matches("Capsule Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Capsule Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CapsuleCollider3D);
                }
            }
            if (!entity->convexHullCollider3D && matches("Convex Hull Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Convex Hull Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::ConvexHullCollider3D);
                }
            }
            if (!entity->meshCollider3D && matches("Mesh Collider 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Mesh Collider 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::MeshCollider3D);
                }
            }
            if (!entity->rigidbody3D && matches("Rigidbody 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Rigidbody 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Rigidbody3D);
                }
            }
            if (!entity->joint3D && matches("Joint 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Joint 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Joint3D);
                }
            }
            if (!entity->character3D && matches("Character Controller 3D")) {
                builtinListed = true;
                if (ImGui::MenuItem("Character Controller 3D")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::CharacterController3D);
                }
            }
            if (!entity->animator && matches("Animator")) {
                builtinListed = true;
                if (ImGui::MenuItem("Animator")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Animator);
                }
            }
            if (!entity->ui && matches("UI")) {
                builtinListed = true;
                if (ImGui::MenuItem("UI")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Ui);
                }
            }
            if (!entity->text && matches("Text")) {
                builtinListed = true;
                if (ImGui::MenuItem("Text")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::Text);
                }
            }
            if (!entity->particles && matches("Particles")) {
                builtinListed = true;
                if (ImGui::MenuItem("Particles")) {
                    m_Scene.AddComponent(entity->id, hyko::ComponentType::ParticleEmitter);
                }
            }
            const std::vector<std::string>& behaviors = m_Scripts.BehaviorNames();
            int available = 0;
            for (const std::string& name : behaviors) {
                bool present = false;
                for (const hyko::ScriptComponent& script : entity->scripts) {
                    if (script.behavior == name) {
                        present = true;
                        break;
                    }
                }
                if (!present) {
                    ++available;
                }
            }
            const bool browseAll = query.empty() && available <= 8;
            int shown = 0;
            int hidden = 0;
            if (!behaviors.empty() && (browseAll || !query.empty())) {
                ImGui::Separator();
            }
            for (const std::string& name : behaviors) {
                bool present = false;
                for (const hyko::ScriptComponent& script : entity->scripts) {
                    if (script.behavior == name) {
                        present = true;
                        break;
                    }
                }
                if (present || !matches(name + " (Script)")) {
                    continue;
                }
                if (!browseAll && query.empty()) {
                    continue;
                }
                if (shown >= 12) {
                    ++hidden;
                    continue;
                }
                ++shown;
                const std::string label = name + " (Script)";
                if (ImGui::MenuItem(label.c_str())) {
                    AddBehavior(entity->id, name);
                }
            }
            if (behaviors.empty()) {
                ImGui::Separator();
                ImGui::TextDisabled(m_ScriptBuild.Running() ? "Compiling scripts..." : "No behaviors compiled");
            } else if (query.empty() && available > 8) {
                ImGui::Separator();
                ImGui::TextDisabled("Type to search %d scripts", available);
            } else if (hidden > 0) {
                ImGui::TextDisabled("%d more. Keep typing.", hidden);
            } else if (!query.empty() && shown == 0 && !builtinListed) {
                ImGui::TextDisabled("No matches");
            }
            ImGui::EndPopup();
        }
        if (m_Playing) {
            ImGui::EndDisabled();
        }
        if (!m_Playing) {
            const ImRect dropRect = ImGui::GetCurrentWindow()->InnerRect;
            if (ImGui::BeginDragDropTargetCustom(dropRect, ImGui::GetID("property-script-drop"))) {
                if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kScriptPayload)) {
                    const char* text = static_cast<const char*>(payload->Data);
                    if (text != nullptr) {
                        const std::string behavior = BehaviorForSource(std::filesystem::path(text));
                        if (behavior.empty()) {
                            hyko::Warn("{} is not a loaded behavior", std::filesystem::path(text).filename().string());
                        } else {
                            AddBehavior(entity->id, behavior);
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }
        }
    }
    ImGui::End();
}

void Editor::DrawScripts(hyko::Entity& entity) {
    for (std::size_t index = 0; index < entity.scripts.size();) {
        hyko::ScriptComponent& script = entity.scripts[index];
        ImGui::PushID(static_cast<int>(index));
        m_Scripts.MergeFields(script);
        const std::string header = script.behavior + " (Script)###" + script.behavior;
        const SectionMenu menu = DrawSectionHeader(header.c_str(), true);
        if (menu.remove) {
            if (m_Playing) {
                m_Scripts.RemoveInstance(entity.id, script.behavior);
            }
            const std::string behavior = script.behavior;
            ImGui::PopID();
            m_Scene.RemoveScript(entity.id, behavior);
            continue;
        }
        if (menu.reset) {
            m_Scripts.FillDefaults(script);
            if (m_Playing) {
                m_Scripts.PushFields(entity.id);
            }
        }
        if (menu.open) {
            if (!m_Scripts.HasBehavior(script.behavior)) {
                ImGui::TextColored(
                    ImVec4(0.95f, 0.75f, 0.25f, 1.0f),
                    "Behavior '%s' is not loaded. Build scripts.",
                    script.behavior.c_str());
            }
            bool changed = false;
            for (hyko::ScriptField& field : script.fields) {
                ImGui::PushID(field.name.c_str());
                switch (field.type) {
                case hyko::ScriptFieldType::Bool:
                    changed = ImGui::Checkbox(field.name.c_str(), &field.boolean) || changed;
                    break;
                case hyko::ScriptFieldType::Int:
                    changed = DragInputInt(field.name.c_str(), field.name.c_str(), &field.integer, 0.15f, 0, 0) || changed;
                    break;
                case hyko::ScriptFieldType::Float:
                    changed =
                        DragInputFloat(field.name.c_str(), field.name.c_str(), &field.number, 0.05f, 0.0f, 0.0f, "%.3f") ||
                        changed;
                    break;
                case hyko::ScriptFieldType::Vec2: {
                    ImGui::TextUnformatted(field.name.c_str());
                    const AxisEdit edit = DragAxes(field.name.c_str(), &field.vec.x, 0.05f, 0.0f, 0.0f);
                    changed = edit.x || edit.y || changed;
                    break;
                }
                case hyko::ScriptFieldType::String: {
                    char buffer[512];
                    std::snprintf(buffer, sizeof(buffer), "%s", field.text.c_str());
                    ImGui::TextUnformatted(field.name.c_str());
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::InputText("##text", buffer, sizeof(buffer))) {
                        field.text = buffer;
                        changed = true;
                    }
                    break;
                }
                case hyko::ScriptFieldType::Entity: {
                    std::uint64_t value = field.entity;
                    ImGui::TextUnformatted(field.name.c_str());
                    ImGui::SetNextItemWidth(-FLT_MIN);
                    if (ImGui::InputScalar("##entity", ImGuiDataType_U64, &value)) {
                        field.entity = value;
                        changed = true;
                    }
                    break;
                }
                }
                ImGui::PopID();
            }
            if (changed && m_Playing) {
                m_Scripts.PushFields(entity.id);
            }
        }
        ImGui::PopID();
        ++index;
    }
}

std::string Editor::BehaviorForSource(const std::filesystem::path& path) const {
    if (LowerExtension(path) != ".cpp") {
        return {};
    }
    const std::string stem = LowerCopy(path.stem().string());
    if (stem.empty()) {
        return {};
    }
    for (const std::string& name : m_Scripts.BehaviorNames()) {
        if (LowerCopy(name) == stem) {
            return name;
        }
    }
    return {};
}

bool Editor::AddBehavior(hyko::EntityId id, const std::string& name) {
    if (m_Playing || name.empty() || !m_Scripts.HasBehavior(name)) {
        return false;
    }
    hyko::ScriptComponent component;
    component.behavior = name;
    m_Scripts.FillDefaults(component);
    return m_Scene.AddScript(id, std::move(component));
}

void Editor::DrawViewportSettings() {
    if (!m_ShowViewportSettings) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 180.0f, viewport->Pos.y + 120.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 640.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Viewport & Debug###HykoViewportSettings", &m_ShowViewportSettings, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }

    ImGui::SeparatorText("Debug");
    if (ImGui::Checkbox("VSync", &m_VSync)) {
        m_Window.SetVSync(m_VSync);
    }
    ImGui::Checkbox("Wireframe", &m_Wireframe);
    ImGui::Checkbox("Colliders", &m_ShowColliders);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Draw a green box around each collider. Overlapping boxes turn red.");
    }
    ImGui::Checkbox("Animator states", &m_ShowAnimatorStates);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("While playing, draw each animator state above its entity.");
    }
    ImGui::Checkbox("UI overlay", &m_ShowUiInViewport);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Preview scene UI in the editor viewport (anchored to the game camera).");
    }

    ImGui::SeparatorText("Viewport");
    SectionNote("Background of the viewport. Reloading the shader recompiles the quad shader; a failed compile keeps the previous one.");
    ImGui::TextUnformatted("Background");
    if (m_Playing) {
        ImGui::BeginDisabled();
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::ColorEdit4("##clear", m_ClearColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
    if (m_Playing) {
        ImGui::EndDisabled();
    }
    ImGui::TextUnformatted("Grid color");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::ColorEdit4("##grid-color", m_GridColor, ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_NoLabel);
    ImGui::Spacing();
    ImGui::Text("UI Font: %s", m_FontPath.empty() ? "(none)" : m_FontPath.filename().string().c_str());
    if (ImGui::Button("Browse Font...")) {
        BrowseUiFont();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset Font")) {
        LoadUiFont(hyko::AssetPath("fonts/Roboto-Regular.ttf"));
    }
    if (ImGui::Button("Reload Shader", ImVec2(-FLT_MIN, 0.0f))) {
        if (m_Renderer.ReloadShader()) {
            hyko::Info("Shader reloaded");
        }
    }

    ImGui::SeparatorText("2D Lighting");
    hyko::Lighting2DSettings lighting = m_Scene.Lighting2D();
    bool lightingChanged = false;
    lightingChanged |= ImGui::Checkbox("Enable 2D Lighting", &lighting.enabled);
    lightingChanged |= ImGui::ColorEdit3("Ambient Color", &lighting.ambientColor.x);
    lightingChanged |= ImGui::DragFloat("Ambient Intensity", &lighting.ambientIntensity, 0.02f, 0.0f, 5.0f);
    lightingChanged |= ImGui::Checkbox("Enable 2D Shadows", &lighting.enableShadows);
    if (lightingChanged) {
        m_Scene.SetLighting2D(lighting);
    }

    ImGui::SeparatorText("Post Processing");
    hyko::PostProcessSettings post = m_Scene.PostProcess();
    bool postChanged = false;
    postChanged |= ImGui::Checkbox("Bloom", &post.bloom);
    postChanged |= ImGui::DragFloat("Bloom Threshold", &post.bloomThreshold, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::DragFloat("Bloom Knee", &post.bloomKnee, 0.01f, 0.0f, 1.0f);
    postChanged |= ImGui::DragFloat("Bloom Intensity", &post.bloomIntensity, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::DragFloat("Bloom Radius", &post.bloomRadius, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::Checkbox("ACES Tone Mapping", &post.aces);
    postChanged |= ImGui::DragFloat("Exposure", &post.exposure, 0.01f, 0.0f, 8.0f);
    postChanged |= ImGui::DragFloat("Contrast", &post.contrast, 0.01f, 0.0f, 4.0f);
    postChanged |= ImGui::DragFloat("Saturation", &post.saturation, 0.01f, 0.0f, 4.0f);
    postChanged |= ImGui::DragFloat("Vignette", &post.vignetteIntensity, 0.01f, 0.0f, 1.0f);
    postChanged |= ImGui::DragFloat("Vignette Smoothness", &post.vignetteSmoothness, 0.01f, 0.0f, 1.0f);
    postChanged |= ImGui::Checkbox("FXAA", &post.fxaa);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Skipped while pixel-art upscale is above 1.");
    }
    postChanged |= ImGui::SliderInt("Pixel Scale", &post.pixelScale, 1, 8);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("1 is full resolution. Higher values render smaller and nearest-upscale with black bars.");
    }
    ImGui::TextUnformatted("Color LUT");
    if (EditText("##post-lut", post.lutPath, 512)) {
        post.lut = post.lutPath.empty() ? hyko::TextureHandle{} : m_Resources.LoadTexture(ResolveAsset(post.lutPath));
        postChanged = true;
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
            const char* text = static_cast<const char*>(payload->Data);
            if (text != nullptr) {
                post.lutPath = MakeAssetId(std::filesystem::path(text));
                post.lut = post.lutPath.empty() ? hyko::TextureHandle{} : m_Resources.LoadTexture(ResolveAsset(post.lutPath));
                postChanged = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Horizontal strip LUT. Height is N and width is N*N, usually 16.");
    }
    postChanged |= ImGui::ColorEdit3("Transition Color", &post.transitionColor.x);
    postChanged |= ImGui::DragFloat2("Wipe Direction", &post.wipeDirection.x, 0.01f, -1.0f, 1.0f);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("(1, 0) covers left to right. (0, 1) covers from the bottom.");
    }
    postChanged |= ImGui::DragFloat("Wipe Softness", &post.wipeSoftness, 0.01f, 0.0f, 1.0f);
    if (postChanged) {
        m_Scene.SetPostProcess(post);
    }

    if (m_Playing) {
        ImGui::BeginDisabled();
    }
    const char* transitionNames[] = {"None", "Fade", "Wipe"};
    int transitionKind = static_cast<int>(m_Scene.ScreenTransition().kind);
    if (transitionKind < 0 || transitionKind > 2) {
        transitionKind = 0;
    }
    bool previewChanged = ImGui::Combo("Transition", &transitionKind, transitionNames, IM_ARRAYSIZE(transitionNames));
    float cover = m_Scene.ScreenTransition().progress;
    previewChanged |= ImGui::SliderFloat("Cover", &cover, 0.0f, 1.0f);
    if (m_Playing) {
        ImGui::EndDisabled();
    } else if (previewChanged || postChanged) {
        m_Scene.SetScreenTransitionPreview(static_cast<hyko::ScreenTransitionKind>(transitionKind), cover);
    }
    ImGui::End();
}

void Editor::DrawLayers() {
    if (!m_ShowLayers) {
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + 160.0f, viewport->Pos.y + 120.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 340.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Layers###HykoLayers", &m_ShowLayers, ImGuiWindowFlags_NoDocking)) {
        ImGui::End();
        return;
    }
    if (m_Playing) {
        ImGui::BeginDisabled();
    }
    const std::vector<hyko::SortingLayer> layers = m_Scene.Layers();
    for (int index = 0; index < static_cast<int>(layers.size()); ++index) {
        ImGui::PushID(index);
        const hyko::SortingLayer& layer = layers[static_cast<std::size_t>(index)];
        bool visible = std::find(m_HiddenLayers.begin(), m_HiddenLayers.end(), layer.name) == m_HiddenLayers.end();
        if (ImGui::Checkbox("##visible", &visible)) {
            if (visible) {
                m_HiddenLayers.erase(
                    std::remove(m_HiddenLayers.begin(), m_HiddenLayers.end(), layer.name),
                    m_HiddenLayers.end());
            } else {
                m_HiddenLayers.push_back(layer.name);
            }
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Show this layer in the viewport");
        }
        ImGui::SameLine();
        bool ySort = layer.ySort;
        if (ImGui::Checkbox("Y", &ySort)) {
            m_Scene.SetLayerYSort(layer.name, ySort);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Sort by Y. Sprites that share an order draw lower-on-screen in front.");
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("up", ImGuiDir_Up) && index > 0) {
            m_Scene.MoveLayer(index, index - 1);
            ImGui::PopID();
            break;
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("down", ImGuiDir_Down) && index + 1 < static_cast<int>(layers.size())) {
            m_Scene.MoveLayer(index, index + 1);
            ImGui::PopID();
            break;
        }
        ImGui::SameLine();

        char buffer[64];
        if (m_LayerEdit == index) {
            std::snprintf(buffer, sizeof(buffer), "%s", m_LayerEditText);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%s", layer.name.c_str());
        }
        ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - 58.0f));
        if (ImGui::InputText("##layer", buffer, sizeof(buffer))) {
            m_LayerEdit = index;
            std::snprintf(m_LayerEditText, sizeof(m_LayerEditText), "%s", buffer);
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            const std::string previous = layer.name;
            if (m_Scene.RenameLayer(previous, buffer)) {
                for (std::string& hidden : m_HiddenLayers) {
                    if (hidden == previous) {
                        hidden = buffer;
                    }
                }
            }
            m_LayerEdit = -1;
        }
        std::size_t usageCount = 0;
        for (const hyko::Entity& ent : m_Scene.Entities()) {
            if (ent.sprite && ent.sprite->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.shape && ent.shape->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.particles && ent.particles->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.tilemap && ent.tilemap->sortingLayer == layer.name) {
                ++usageCount;
            }
            if (ent.text && ent.text->sortingLayer == layer.name) {
                ++usageCount;
            }
        }
        ImGui::SameLine();
        ImGui::TextDisabled("%zu", usageCount);
        ImGui::SameLine();
        const bool canDelete = layer.name != "Default" && layers.size() > 1 && !m_Scene.LayerInUse(layer.name);
        if (!canDelete) {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("X")) {
            m_Scene.RemoveLayer(layer.name);
            m_HiddenLayers.erase(
                std::remove(m_HiddenLayers.begin(), m_HiddenLayers.end(), layer.name),
                m_HiddenLayers.end());
            if (!canDelete) {
                ImGui::EndDisabled();
            }
            ImGui::PopID();
            break;
        }
        if (!canDelete) {
            ImGui::EndDisabled();
        }
        ImGui::PopID();
    }

    ImGui::Separator();
    ImGui::SetNextItemWidth(std::max(40.0f, ImGui::GetContentRegionAvail().x - 48.0f));
    ImGui::InputTextWithHint("##new-layer", "New layer", m_NewLayer, sizeof(m_NewLayer));
    ImGui::SameLine();
    if (ImGui::Button("Add") && m_NewLayer[0] != '\0') {
        if (m_Scene.AddLayer(m_NewLayer)) {
            m_NewLayer[0] = '\0';
        }
    }
    if (m_Playing) {
        ImGui::EndDisabled();
    }
    ImGui::End();
}

void Editor::DrawSorting(std::string& layer, int& order) {
    const std::vector<hyko::SortingLayer> layers = m_Scene.Layers();
    std::string preview = layer.empty() ? std::string("Default") : layer;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::BeginCombo("##sorting-layer", preview.c_str())) {
        for (const hyko::SortingLayer& entry : layers) {
            if (ImGui::Selectable(entry.name.c_str(), entry.name == layer)) {
                layer = entry.name;
            }
        }
        ImGui::EndCombo();
    }
    DragInputInt("order", "Order", &order, 0.2f, -1000, 1000);
}

void Editor::DrawFramePalette(hyko::SpriteHandle handle, int& selected) {
    const hyko::SpriteAsset* asset = m_Resources.Get(handle);
    if (asset == nullptr || asset->GetTexture() == nullptr || asset->FrameCount() <= 0) {
        return;
    }
    selected = std::clamp(selected, 0, asset->FrameCount() - 1);
    if (m_StampFrame < 0 || m_StampFrame >= asset->FrameCount() || m_StampColumns < 1 || m_StampRows < 1) {
        m_StampFrame = selected;
        m_StampColumns = 1;
        m_StampRows = 1;
    }
    const int sheetColumns = std::max(1, asset->Columns());
    const int sheetRows = std::max(1, asset->Rows());
    const ImTextureID texture = static_cast<ImTextureID>(asset->GetTexture()->Id());
    const float thumb = 36.0f;
    const float gap = 4.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size(sheetColumns * (thumb + gap), sheetRows * (thumb + gap));
    ImGui::InvisibleButton("tile-palette", size);
    const bool active = ImGui::IsItemActive();
    const bool started = ImGui::IsItemActivated();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const auto frameAt = [&](const ImVec2& point, int& column, int& row) {
        column = static_cast<int>((point.x - origin.x) / (thumb + gap));
        row = static_cast<int>((point.y - origin.y) / (thumb + gap));
        column = std::clamp(column, 0, sheetColumns - 1);
        row = std::clamp(row, 0, sheetRows - 1);
        const int frame = row * sheetColumns + column;
        if (frame >= asset->FrameCount()) {
            column = (asset->FrameCount() - 1) % sheetColumns;
            row = (asset->FrameCount() - 1) / sheetColumns;
        }
    };
    if (started) {
        int column = 0;
        int row = 0;
        frameAt(mouse, column, row);
        m_PaletteDragging = true;
        m_PaletteAnchorFrame = row * sheetColumns + column;
    }
    int anchorColumn = m_PaletteAnchorFrame % sheetColumns;
    int anchorRow = m_PaletteAnchorFrame / sheetColumns;
    int hoverColumn = anchorColumn;
    int hoverRow = anchorRow;
    if (m_PaletteDragging && active) {
        frameAt(mouse, hoverColumn, hoverRow);
    }
    if (m_PaletteDragging && !active) {
        m_PaletteDragging = false;
    }
    if (started || (m_PaletteDragging && active)) {
        const int minColumn = std::min(anchorColumn, hoverColumn);
        const int maxColumn = std::max(anchorColumn, hoverColumn);
        const int minRow = std::min(anchorRow, hoverRow);
        const int maxRow = std::max(anchorRow, hoverRow);
        m_StampColumns = maxColumn - minColumn + 1;
        m_StampRows = maxRow - minRow + 1;
        m_StampFrame = minRow * sheetColumns + minColumn;
        selected = m_StampFrame;
        hyko::Entity* entity = m_Scene.Find(m_Selected);
        if (entity != nullptr && entity->tilemap && entity->tilemap->autoTile && !entity->tilemap->rules.empty() &&
            m_StampColumns == 1 && m_StampRows == 1) {
            hyko::AutoTileRule& rule = entity->tilemap->rules[static_cast<std::size_t>(
                std::clamp(m_ActiveRule, 0, static_cast<int>(entity->tilemap->rules.size()) - 1))];
            const int mask = std::clamp(m_RuleMask, 0, 15);
            rule.frames[static_cast<std::size_t>(mask)] = selected;
        }
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    for (int index = 0; index < asset->FrameCount(); ++index) {
        const int column = index % sheetColumns;
        const int row = index / sheetColumns;
        const ImVec2 min(origin.x + column * (thumb + gap), origin.y + row * (thumb + gap));
        const ImVec2 max(min.x + thumb, min.y + thumb);
        const hyko::TextureRegion frame = asset->Frame(index);
        draw->AddImage(texture, min, max, ImVec2(frame.uvMin.x, frame.uvMax.y), ImVec2(frame.uvMax.x, frame.uvMin.y));
    }
    const int minColumn = m_StampFrame % sheetColumns;
    const int minRow = m_StampFrame / sheetColumns;
    const ImVec2 boxMin(origin.x + minColumn * (thumb + gap), origin.y + minRow * (thumb + gap));
    const ImVec2 boxMax(
        origin.x + (minColumn + m_StampColumns) * (thumb + gap) - gap,
        origin.y + (minRow + m_StampRows) * (thumb + gap) - gap);
    draw->AddRect(boxMin, boxMax, IM_COL32(80, 220, 255, 255), 0.0f, 0, 2.0f);
}

void Editor::AssignSprite(hyko::SpriteComponent& sprite, hyko::SpriteHandle asset) {
    const hyko::SpriteAsset* loaded = m_Resources.Get(asset);
    if (loaded == nullptr) {
        return;
    }
    sprite.spritePath = MakeAssetId(loaded->Path());
    sprite.asset = asset;
    if (!loaded->Metadata().defaultClip.empty() && loaded->FindClip(loaded->Metadata().defaultClip) != nullptr) {
        sprite.animation = loaded->Metadata().defaultClip;
    } else {
        sprite.animation.clear();
    }
    sprite.frame = 0;
    sprite.accumulator = 0.0f;
    sprite.framesPerSecond = 0.0f;
    sprite.subTexture = {};
}

void Editor::AssignTileSprite(hyko::TilemapComponent& tilemap, hyko::SpriteHandle asset) {
    const hyko::SpriteAsset* loaded = m_Resources.Get(asset);
    if (loaded == nullptr) {
        return;
    }
    tilemap.spritePath = MakeAssetId(loaded->Path());
    tilemap.asset = asset;
    m_BrushFrame = 0;
}

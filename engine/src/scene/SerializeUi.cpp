#include "hyko/SceneSerializer.h"

#include "scene/SceneJson.h"
#include "scene/SerializeDetail.h"

#include "hyko/Log.h"
#include "hyko/Mesh.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <unordered_set>
#include <utility>

namespace hyko {
const char* WidgetName(UiWidget kind) {
    switch (kind) {
    case UiWidget::Label:
        return "label";
    case UiWidget::Button:
        return "button";
    case UiWidget::Bar:
        return "bar";
    case UiWidget::Image:
        return "image";
    case UiWidget::Slider:
        return "slider";
    case UiWidget::Toggle:
        return "toggle";
    case UiWidget::TextInput:
        return "textInput";
    case UiWidget::ScrollView:
        return "scrollView";
    case UiWidget::HorizontalLayout:
        return "horizontal";
    case UiWidget::VerticalLayout:
        return "vertical";
    case UiWidget::GridLayout:
        return "grid";
    case UiWidget::Panel:
        break;
    }
    return "panel";
}

UiWidget ReadWidget(const json& value) {
    if (!value.is_string()) {
        return UiWidget::Panel;
    }
    const std::string name = value.get<std::string>();
    if (name == "label") {
        return UiWidget::Label;
    }
    if (name == "button") {
        return UiWidget::Button;
    }
    if (name == "bar") {
        return UiWidget::Bar;
    }
    if (name == "image") {
        return UiWidget::Image;
    }
    if (name == "slider") {
        return UiWidget::Slider;
    }
    if (name == "toggle") {
        return UiWidget::Toggle;
    }
    if (name == "textInput") {
        return UiWidget::TextInput;
    }
    if (name == "scrollView") {
        return UiWidget::ScrollView;
    }
    if (name == "horizontal") {
        return UiWidget::HorizontalLayout;
    }
    if (name == "vertical") {
        return UiWidget::VerticalLayout;
    }
    if (name == "grid") {
        return UiWidget::GridLayout;
    }
    return UiWidget::Panel;
}

const char* TextAlignName(TextAlign align) {
    switch (align) {
    case TextAlign::Left:
        return "left";
    case TextAlign::Right:
        return "right";
    case TextAlign::Center:
        break;
    }
    return "center";
}

TextAlign ReadTextAlign(const json& value) {
    if (!value.is_string()) {
        return TextAlign::Center;
    }
    const std::string name = value.get<std::string>();
    if (name == "left") {
        return TextAlign::Left;
    }
    if (name == "right") {
        return TextAlign::Right;
    }
    return TextAlign::Center;
}

json WriteUi(const UiComponent& widget) {
    json node;
    node["kind"] = WidgetName(widget.kind);
    node["visible"] = widget.visible;
    node["zOrder"] = widget.zOrder;
    node["anchorMin"] = WriteVec2(widget.anchorMin);
    node["anchorMax"] = WriteVec2(widget.anchorMax);
    node["pivot"] = WriteVec2(widget.pivot);
    node["offset"] = WriteVec2(widget.offset);
    node["size"] = WriteVec2(widget.size);
    node["color"] = WriteVec4(widget.color);
    node["fill"] = WriteVec4(widget.fill);
    node["hoverColor"] = WriteVec4(widget.hoverColor);
    node["focusedColor"] = WriteVec4(widget.focusedColor);
    node["pressedColor"] = WriteVec4(widget.pressedColor);
    node["disabledColor"] = WriteVec4(widget.disabledColor);
    if (widget.disabled) {
        node["disabled"] = true;
    }
    if (widget.navUp != kNullEntity) {
        node["navUp"] = static_cast<int>(widget.navUp);
    }
    if (widget.navDown != kNullEntity) {
        node["navDown"] = static_cast<int>(widget.navDown);
    }
    if (widget.navLeft != kNullEntity) {
        node["navLeft"] = static_cast<int>(widget.navLeft);
    }
    if (widget.navRight != kNullEntity) {
        node["navRight"] = static_cast<int>(widget.navRight);
    }
    node["borderWidth"] = widget.borderWidth;
    node["borderColor"] = WriteVec4(widget.borderColor);
    node["text"] = widget.text;
    if (!widget.locId.empty()) {
        node["locId"] = widget.locId;
    }
    node["textSize"] = widget.textSize;
    node["textColor"] = WriteVec4(widget.textColor);
    node["textAlign"] = TextAlignName(widget.textAlign);
    if (!widget.fontPath.empty()) {
        node["font"] = widget.fontPath;
    }
    if (widget.outline > 0.0f) {
        node["outline"] = widget.outline;
        node["outlineColor"] = WriteVec4(widget.outlineColor);
    }
    if (widget.shadowColor.a > 0.0f && (widget.shadowOffset.x != 0.0f || widget.shadowOffset.y != 0.0f)) {
        node["shadowOffset"] = WriteVec2(widget.shadowOffset);
        node["shadowColor"] = WriteVec4(widget.shadowColor);
    }
    node["value"] = widget.value;
    if (widget.minValue != 0.0f) {
        node["minValue"] = widget.minValue;
    }
    if (widget.maxValue != 1.0f) {
        node["maxValue"] = widget.maxValue;
    }
    if (widget.checked) {
        node["checked"] = true;
    }
    if (!widget.placeholder.empty()) {
        node["placeholder"] = widget.placeholder;
    }
    if (!widget.placeholderLocId.empty()) {
        node["placeholderLocId"] = widget.placeholderLocId;
    }
    if (widget.maxChars != 128) {
        node["maxChars"] = widget.maxChars;
    }
    if (widget.contentSize != glm::vec2(0.0f)) {
        node["contentSize"] = WriteVec2(widget.contentSize);
    }
    if (widget.scroll != glm::vec2(0.0f)) {
        node["scroll"] = WriteVec2(widget.scroll);
    }
    if (widget.spacing != 0.0f) {
        node["spacing"] = widget.spacing;
    }
    if (widget.padding != glm::vec2(0.0f)) {
        node["padding"] = WriteVec2(widget.padding);
    }
    if (widget.columns != 3) {
        node["columns"] = widget.columns;
    }
    if (widget.nineSlice) {
        node["nineSlice"] = true;
        node["slice"] = WriteVec4(widget.slice);
    }
    if (!widget.spritePath.empty()) {
        node["sprite"] = widget.spritePath;
        node["frame"] = widget.frame;
    }
    WriteBlend(node, widget.blend);
    WriteShaderPaths(node, widget.shader.vertexPath, widget.shader.fragmentPath);
    WriteUniforms(node, widget.shader.uniforms);
    return node;
}

UiComponent ReadUi(const json& node, const SceneAssetLookup& assets, const std::string& entityName) {
    UiComponent widget;
    widget.kind = node.contains("kind") ? ReadWidget(node.at("kind")) : UiWidget::Panel;
    if (node.contains("visible") && node.at("visible").is_boolean()) {
        widget.visible = node.at("visible").get<bool>();
    }
    if (node.contains("zOrder") && node.at("zOrder").is_number_integer()) {
        widget.zOrder = node.at("zOrder").get<int>();
    }
    if (node.contains("anchorMin")) {
        ReadVec2(node.at("anchorMin"), widget.anchorMin);
    }
    if (node.contains("anchorMax")) {
        ReadVec2(node.at("anchorMax"), widget.anchorMax);
    }
    if (node.contains("pivot")) {
        ReadVec2(node.at("pivot"), widget.pivot);
    }
    if (node.contains("offset")) {
        ReadVec2(node.at("offset"), widget.offset);
    }
    if (node.contains("size")) {
        ReadVec2(node.at("size"), widget.size);
    }
    if (node.contains("color")) {
        ReadVec4(node.at("color"), widget.color);
    }
    if (node.contains("fill")) {
        ReadVec4(node.at("fill"), widget.fill);
    }
    if (node.contains("hoverColor")) {
        ReadVec4(node.at("hoverColor"), widget.hoverColor);
    }
    if (node.contains("focusedColor")) {
        ReadVec4(node.at("focusedColor"), widget.focusedColor);
    }
    if (node.contains("pressedColor")) {
        ReadVec4(node.at("pressedColor"), widget.pressedColor);
    }
    if (node.contains("disabledColor")) {
        ReadVec4(node.at("disabledColor"), widget.disabledColor);
    }
    if (node.contains("disabled") && node.at("disabled").is_boolean()) {
        widget.disabled = node.at("disabled").get<bool>();
    }
    if (node.contains("navUp") && node.at("navUp").is_number_integer()) {
        widget.navUp = static_cast<EntityId>(node.at("navUp").get<int>());
    }
    if (node.contains("navDown") && node.at("navDown").is_number_integer()) {
        widget.navDown = static_cast<EntityId>(node.at("navDown").get<int>());
    }
    if (node.contains("navLeft") && node.at("navLeft").is_number_integer()) {
        widget.navLeft = static_cast<EntityId>(node.at("navLeft").get<int>());
    }
    if (node.contains("navRight") && node.at("navRight").is_number_integer()) {
        widget.navRight = static_cast<EntityId>(node.at("navRight").get<int>());
    }
    if (node.contains("borderWidth") && node.at("borderWidth").is_number()) {
        widget.borderWidth = std::max(node.at("borderWidth").get<float>(), 0.0f);
    }
    if (node.contains("borderColor")) {
        ReadVec4(node.at("borderColor"), widget.borderColor);
    }
    widget.text = ReadString(node, "text");
    widget.locId = ReadString(node, "locId");
    if (node.contains("textSize") && node.at("textSize").is_number()) {
        widget.textSize = node.at("textSize").get<float>();
    }
    if (node.contains("textColor")) {
        ReadVec4(node.at("textColor"), widget.textColor);
    }
    if (node.contains("textAlign")) {
        widget.textAlign = ReadTextAlign(node.at("textAlign"));
    }
    widget.fontPath = ReadString(node, "font");
    if (!widget.fontPath.empty() && assets.fontFromId) {
        widget.font = assets.fontFromId(widget.fontPath);
    }
    if (node.contains("outline") && node.at("outline").is_number()) {
        widget.outline = std::max(node.at("outline").get<float>(), 0.0f);
    }
    if (node.contains("outlineColor")) {
        ReadVec4(node.at("outlineColor"), widget.outlineColor);
    }
    if (node.contains("shadowOffset")) {
        ReadVec2(node.at("shadowOffset"), widget.shadowOffset);
    }
    if (node.contains("shadowColor")) {
        ReadVec4(node.at("shadowColor"), widget.shadowColor);
    }
    if (node.contains("value") && node.at("value").is_number()) {
        widget.value = node.at("value").get<float>();
    }
    if (node.contains("minValue") && node.at("minValue").is_number()) {
        widget.minValue = node.at("minValue").get<float>();
    }
    if (node.contains("maxValue") && node.at("maxValue").is_number()) {
        widget.maxValue = node.at("maxValue").get<float>();
    }
    if (node.contains("checked") && node.at("checked").is_boolean()) {
        widget.checked = node.at("checked").get<bool>();
    }
    widget.placeholder = ReadString(node, "placeholder");
    widget.placeholderLocId = ReadString(node, "placeholderLocId");
    if (node.contains("maxChars") && node.at("maxChars").is_number_integer()) {
        widget.maxChars = std::max(node.at("maxChars").get<int>(), 0);
    }
    if (node.contains("contentSize")) {
        ReadVec2(node.at("contentSize"), widget.contentSize);
    }
    if (node.contains("scroll")) {
        ReadVec2(node.at("scroll"), widget.scroll);
    }
    if (node.contains("spacing") && node.at("spacing").is_number()) {
        widget.spacing = node.at("spacing").get<float>();
    }
    if (node.contains("padding")) {
        ReadVec2(node.at("padding"), widget.padding);
    }
    if (node.contains("columns") && node.at("columns").is_number_integer()) {
        widget.columns = std::max(node.at("columns").get<int>(), 1);
    }
    if (node.contains("nineSlice") && node.at("nineSlice").is_boolean()) {
        widget.nineSlice = node.at("nineSlice").get<bool>();
    }
    if (node.contains("slice")) {
        ReadVec4(node.at("slice"), widget.slice);
    }
    widget.spritePath = ReadString(node, "sprite");
    if (!widget.spritePath.empty()) {
        widget.asset = ResolveSprite(assets, widget.spritePath, entityName);
    }
    if (node.contains("frame") && node.at("frame").is_number_integer()) {
        widget.frame = node.at("frame").get<int>();
    }
    ReadBlend(node, widget.blend);
    ReadShaderBinding(node, assets, entityName, widget.shader);
    return widget;
}

void WriteUiEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)node;
    (void)entity;
    (void)assets;
    if (entity.ui) {
        node["ui"] = WriteUi(*entity.ui);
    }

    if (entity.text) {
        json text;
        const TextComponent& label = *entity.text;
        text["text"] = label.text;
        if (!label.locId.empty()) {
            text["locId"] = label.locId;
        }
        if (!label.fontPath.empty()) {
            text["font"] = label.fontPath;
        }
        text["size"] = label.size;
        text["color"] = WriteVec4(label.color);
        text["align"] = TextAlignName(label.align);
        text["sortingLayer"] = label.sortingLayer;
        text["orderInLayer"] = label.orderInLayer;
        text["billboard"] = label.billboard;
        if (label.outline > 0.0f) {
            text["outline"] = label.outline;
            text["outlineColor"] = WriteVec4(label.outlineColor);
        }
        if (label.shadowColor.a > 0.0f && (label.shadowOffset.x != 0.0f || label.shadowOffset.y != 0.0f)) {
            text["shadowOffset"] = WriteVec2(label.shadowOffset);
            text["shadowColor"] = WriteVec4(label.shadowColor);
        }
        WriteBlend(text, label.blend);
        node["text"] = std::move(text);
    }
}


void ReadUiEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)node;
    (void)assets;
    (void)version;
    (void)entity;
    if (node.contains("ui") && node.at("ui").is_object()) {
        entity.ui = ReadUi(node.at("ui"), assets, entity.name);
    }

    if (node.contains("text") && node.at("text").is_object()) {
        TextComponent label;
        const json& value = node.at("text");
        label.text = ReadString(value, "text");
        label.locId = ReadString(value, "locId");
        label.fontPath = ReadString(value, "font");
        if (!label.fontPath.empty() && assets.fontFromId) {
            label.font = assets.fontFromId(label.fontPath);
        }
        if (value.contains("size") && value.at("size").is_number()) {
            label.size = value.at("size").get<float>();
        }
        if (value.contains("color")) {
            ReadVec4(value.at("color"), label.color);
        }
        if (value.contains("align")) {
            label.align = ReadTextAlign(value.at("align"));
        }
        const std::string layer = ReadString(value, "sortingLayer");
        if (!layer.empty()) {
            label.sortingLayer = layer;
        }
        if (value.contains("orderInLayer") && value.at("orderInLayer").is_number_integer()) {
            label.orderInLayer = value.at("orderInLayer").get<int>();
        }
        if (value.contains("billboard") && value.at("billboard").is_boolean()) {
            label.billboard = value.at("billboard").get<bool>();
        }
        if (value.contains("outline") && value.at("outline").is_number()) {
            label.outline = std::max(value.at("outline").get<float>(), 0.0f);
        }
        if (value.contains("outlineColor")) {
            ReadVec4(value.at("outlineColor"), label.outlineColor);
        }
        if (value.contains("shadowOffset")) {
            ReadVec2(value.at("shadowOffset"), label.shadowOffset);
        }
        if (value.contains("shadowColor")) {
            ReadVec4(value.at("shadowColor"), label.shadowColor);
        }
        ReadBlend(value, label.blend);
        entity.text = std::move(label);
    }

}
}  // namespace hyko

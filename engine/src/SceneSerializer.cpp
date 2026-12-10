#include "hyko/SceneSerializer.h"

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
namespace {

constexpr int kVersion = 3;
constexpr int kMinMapSize = 1;
constexpr int kMaxMapSize = 256;

using json = nlohmann::json;

json WriteVec2(const glm::vec2& value) {
    return json::array({value.x, value.y});
}

json WriteVec3(const glm::vec3& value) {
    return json::array({value.x, value.y, value.z});
}

json WriteQuat(const glm::quat& value) {
    return json::array({value.x, value.y, value.z, value.w});
}

json WriteVec4(const glm::vec4& value) {
    return json::array({value.x, value.y, value.z, value.w});
}

bool ReadFloat(const json& value, float& out) {
    if (!value.is_number()) {
        return false;
    }
    out = value.get<float>();
    return true;
}

bool ReadVec2(const json& value, glm::vec2& out) {
    if (!value.is_array() || value.size() < 2) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y)) {
        return false;
    }
    out = glm::vec2(x, y);
    return true;
}

bool ReadVec3(const json& value, glm::vec3& out, float missingZ) {
    if (!value.is_array() || value.size() < 2) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = missingZ;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y)) {
        return false;
    }
    if (value.size() >= 3 && !ReadFloat(value.at(2), z)) {
        return false;
    }
    out = glm::vec3(x, y, z);
    return true;
}

bool ReadQuat(const json& value, glm::quat& out) {
    if (value.is_number()) {
        float radians = 0.0f;
        if (!ReadFloat(value, radians)) {
            return false;
        }
        out = glm::angleAxis(radians, glm::vec3(0.0f, 0.0f, 1.0f));
        return true;
    }
    if (!value.is_array() || value.size() < 4) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y) || !ReadFloat(value.at(2), z) ||
        !ReadFloat(value.at(3), w)) {
        return false;
    }
    out = glm::quat(w, x, y, z);
    return true;
}

bool ReadVec4(const json& value, glm::vec4& out) {
    if (!value.is_array() || value.size() < 4) {
        return false;
    }
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
    if (!ReadFloat(value.at(0), x) || !ReadFloat(value.at(1), y) || !ReadFloat(value.at(2), z) ||
        !ReadFloat(value.at(3), w)) {
        return false;
    }
    out = glm::vec4(x, y, z, w);
    return true;
}

bool ReadInt(const json& value, int& out) {
    if (!value.is_number_integer()) {
        return false;
    }
    out = value.get<int>();
    return true;
}

bool ReadId(const json& value, EntityId& out) {
    if (!value.is_number_integer() && !value.is_number_unsigned()) {
        return false;
    }
    if (value.is_number_integer() && value.get<std::int64_t>() < 0) {
        return false;
    }
    out = value.get<EntityId>();
    return true;
}

std::string ReadString(const json& object, const char* key);

const char* BodyTypeName(BodyType type) {
    switch (type) {
    case BodyType::Kinematic:
        return "kinematic";
    case BodyType::Dynamic:
        return "dynamic";
    case BodyType::Static:
        break;
    }
    return "static";
}

BodyType ReadBodyType(const json& value) {
    if (!value.is_string()) {
        return BodyType::Dynamic;
    }
    const std::string name = value.get<std::string>();
    if (name == "static") {
        return BodyType::Static;
    }
    if (name == "kinematic") {
        return BodyType::Kinematic;
    }
    return BodyType::Dynamic;
}

const char* ParamTypeName(AnimatorParamType type) {
    switch (type) {
    case AnimatorParamType::Float:
        return "float";
    case AnimatorParamType::Trigger:
        return "trigger";
    case AnimatorParamType::Bool:
        break;
    }
    return "bool";
}

AnimatorParamType ReadParamType(const json& value) {
    if (!value.is_string()) {
        return AnimatorParamType::Bool;
    }
    const std::string name = value.get<std::string>();
    if (name == "float") {
        return AnimatorParamType::Float;
    }
    if (name == "trigger") {
        return AnimatorParamType::Trigger;
    }
    return AnimatorParamType::Bool;
}

const char* CompareName(AnimatorCompare op) {
    switch (op) {
    case AnimatorCompare::Less:
        return "less";
    case AnimatorCompare::True:
        return "true";
    case AnimatorCompare::False:
        return "false";
    case AnimatorCompare::Greater:
        break;
    }
    return "greater";
}

AnimatorCompare ReadCompare(const json& value) {
    if (!value.is_string()) {
        return AnimatorCompare::True;
    }
    const std::string name = value.get<std::string>();
    if (name == "greater") {
        return AnimatorCompare::Greater;
    }
    if (name == "less") {
        return AnimatorCompare::Less;
    }
    if (name == "false") {
        return AnimatorCompare::False;
    }
    return AnimatorCompare::True;
}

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

json WriteAnimator(const AnimatorComponent& animator) {
    json node;
    node["entry"] = animator.entry;
    json parameters = json::array();
    for (const AnimatorParameter& parameter : animator.parameters) {
        json item;
        item["name"] = parameter.name;
        item["type"] = ParamTypeName(parameter.type);
        item["bool"] = parameter.boolean;
        item["float"] = parameter.number;
        parameters.push_back(std::move(item));
    }
    node["parameters"] = std::move(parameters);
    json states = json::array();
    for (const AnimatorState& state : animator.states) {
        json item;
        item["name"] = state.name;
        item["clip"] = state.clip;
        item["loop"] = state.loop;
        item["speed"] = state.speed;
        json transitions = json::array();
        for (const AnimatorTransition& transition : state.transitions) {
            json edge;
            edge["to"] = transition.to;
            edge["blendDuration"] = transition.blendDuration;
            json conditions = json::array();
            for (const AnimatorCondition& condition : transition.conditions) {
                json test;
                test["parameter"] = condition.parameter;
                test["op"] = CompareName(condition.op);
                test["threshold"] = condition.threshold;
                conditions.push_back(std::move(test));
            }
            edge["conditions"] = std::move(conditions);
            transitions.push_back(std::move(edge));
        }
        item["transitions"] = std::move(transitions);
        states.push_back(std::move(item));
    }
    node["states"] = std::move(states);
    return node;
}

AnimatorComponent ReadAnimator(const json& node) {
    AnimatorComponent animator;
    animator.entry = ReadString(node, "entry");
    if (node.contains("parameters") && node.at("parameters").is_array()) {
        for (const json& item : node.at("parameters")) {
            if (!item.is_object()) {
                continue;
            }
            AnimatorParameter parameter;
            parameter.name = ReadString(item, "name");
            if (parameter.name.empty()) {
                continue;
            }
            parameter.type = item.contains("type") ? ReadParamType(item.at("type")) : AnimatorParamType::Bool;
            if (item.contains("bool") && item.at("bool").is_boolean()) {
                parameter.boolean = item.at("bool").get<bool>();
            }
            if (item.contains("float") && item.at("float").is_number()) {
                parameter.number = item.at("float").get<float>();
            }
            animator.parameters.push_back(std::move(parameter));
        }
    }
    if (node.contains("states") && node.at("states").is_array()) {
        for (const json& item : node.at("states")) {
            if (!item.is_object()) {
                continue;
            }
            AnimatorState state;
            state.name = ReadString(item, "name");
            state.clip = ReadString(item, "clip");
            if (item.contains("loop") && item.at("loop").is_boolean()) {
                state.loop = item.at("loop").get<bool>();
            }
            if (item.contains("speed") && item.at("speed").is_number()) {
                state.speed = item.at("speed").get<float>();
            }
            if (state.name.empty()) {
                continue;
            }
            if (item.contains("transitions") && item.at("transitions").is_array()) {
                for (const json& edge : item.at("transitions")) {
                    if (!edge.is_object()) {
                        continue;
                    }
                    AnimatorTransition transition;
                    transition.to = ReadString(edge, "to");
                    if (edge.contains("blendDuration") && edge.at("blendDuration").is_number()) {
                        transition.blendDuration = edge.at("blendDuration").get<float>();
                    }
                    if (edge.contains("conditions") && edge.at("conditions").is_array()) {
                        for (const json& test : edge.at("conditions")) {
                            if (!test.is_object()) {
                                continue;
                            }
                            AnimatorCondition condition;
                            condition.parameter = ReadString(test, "parameter");
                            condition.op = test.contains("op") ? ReadCompare(test.at("op")) : AnimatorCompare::True;
                            if (test.contains("threshold") && test.at("threshold").is_number()) {
                                condition.threshold = test.at("threshold").get<float>();
                            }
                            transition.conditions.push_back(std::move(condition));
                        }
                    }
                    state.transitions.push_back(std::move(transition));
                }
            }
            animator.states.push_back(std::move(state));
        }
    }
    return animator;
}

RigidbodyComponent ReadRigidbody(const json& node) {
    RigidbodyComponent body;
    body.type = node.contains("type") ? ReadBodyType(node.at("type")) : BodyType::Dynamic;
    if (node.contains("gravityScale") && node.at("gravityScale").is_number()) {
        body.gravityScale = node.at("gravityScale").get<float>();
    }
    if (node.contains("fixedRotation") && node.at("fixedRotation").is_boolean()) {
        body.fixedRotation = node.at("fixedRotation").get<bool>();
    }
    if (node.contains("linearDamping") && node.at("linearDamping").is_number()) {
        body.linearDamping = node.at("linearDamping").get<float>();
    }
    return body;
}

void WriteBlend(json& node, BlendMode blend);
void WriteUniforms(json& node, const std::vector<ShaderUniform>& uniforms);
void WriteShaderPaths(json& node, const std::string& vertex, const std::string& fragment);
void ReadBlend(const json& node, BlendMode& blend);
void ReadShaderBinding(
    const json& node,
    const SceneAssetLookup& assets,
    const std::string& entityName,
    ShaderBinding& binding);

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
    node["borderWidth"] = widget.borderWidth;
    node["borderColor"] = WriteVec4(widget.borderColor);
    node["text"] = widget.text;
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
    if (!widget.spritePath.empty()) {
        node["sprite"] = widget.spritePath;
        node["frame"] = widget.frame;
    }
    WriteBlend(node, widget.blend);
    WriteShaderPaths(node, widget.shader.vertexPath, widget.shader.fragmentPath);
    WriteUniforms(node, widget.shader.uniforms);
    return node;
}

std::string ReadString(const json& object, const char* key);
SpriteHandle ResolveSprite(const SceneAssetLookup& assets, const std::string& id, const std::string& entityName);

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
    if (node.contains("borderWidth") && node.at("borderWidth").is_number()) {
        widget.borderWidth = std::max(node.at("borderWidth").get<float>(), 0.0f);
    }
    if (node.contains("borderColor")) {
        ReadVec4(node.at("borderColor"), widget.borderColor);
    }
    widget.text = ReadString(node, "text");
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

std::string ReadString(const json& object, const char* key) {
    if (!object.contains(key) || object.at(key).is_null() || !object.at(key).is_string()) {
        return {};
    }
    return object.at(key).get<std::string>();
}

SpriteHandle ResolveSprite(const SceneAssetLookup& assets, const std::string& id, const std::string& entityName) {
    if (id.empty()) {
        return {};
    }
    const SpriteHandle sprite = assets.spriteFromId ? assets.spriteFromId(id) : SpriteHandle{};
    if (sprite.IsNull()) {
        Warn("Entity '{}' is missing sprite '{}'", entityName, id);
    }
    return sprite;
}

void WriteBlend(json& node, BlendMode blend) {
    if (blend != BlendMode::Alpha) {
        node["blend"] = BlendModeName(blend);
    }
}

json WriteUniform(const ShaderUniform& uniform) {
    json node;
    node["name"] = uniform.name;
    node["type"] = ShaderUniformTypeName(uniform.type);
    switch (uniform.type) {
    case ShaderUniformType::Float:
        node["value"] = uniform.value.x;
        break;
    case ShaderUniformType::Int:
        node["value"] = static_cast<int>(std::lround(uniform.value.x));
        break;
    case ShaderUniformType::Bool:
        node["value"] = uniform.value.x != 0.0f;
        break;
    case ShaderUniformType::Vec2:
        node["value"] = WriteVec2(glm::vec2(uniform.value));
        break;
    case ShaderUniformType::Vec3:
        node["value"] = WriteVec3(glm::vec3(uniform.value));
        break;
    case ShaderUniformType::Vec4:
        node["value"] = WriteVec4(uniform.value);
        break;
    case ShaderUniformType::Texture:
        if (!uniform.texturePath.empty()) {
            node["texture"] = uniform.texturePath;
        }
        break;
    }
    return node;
}

void WriteUniforms(json& node, const std::vector<ShaderUniform>& uniforms) {
    if (uniforms.empty()) {
        return;
    }
    json list = json::array();
    for (const ShaderUniform& uniform : uniforms) {
        if (!uniform.name.empty()) {
            list.push_back(WriteUniform(uniform));
        }
    }
    if (!list.empty()) {
        node["uniforms"] = std::move(list);
    }
}

void WriteShaderPaths(json& node, const std::string& vertex, const std::string& fragment) {
    if (!vertex.empty()) {
        node["shaderVertex"] = vertex;
    }
    if (!fragment.empty()) {
        node["shaderFragment"] = fragment;
    }
}

void ReadBlend(const json& node, BlendMode& blend) {
    const std::string name = ReadString(node, "blend");
    if (!name.empty()) {
        blend = BlendModeFromName(name);
    }
}

void ReadUniforms(
    const json& node,
    const SceneAssetLookup& assets,
    const std::string& entityName,
    std::vector<ShaderUniform>& uniforms) {
    uniforms.clear();
    if (!node.contains("uniforms") || !node.at("uniforms").is_array()) {
        return;
    }
    for (const json& item : node.at("uniforms")) {
        if (!item.is_object()) {
            continue;
        }
        ShaderUniform uniform;
        uniform.name = ReadString(item, "name");
        if (uniform.name.empty()) {
            continue;
        }
        uniform.type = ShaderUniformTypeFromName(ReadString(item, "type"));
        if (uniform.type == ShaderUniformType::Texture) {
            uniform.texturePath = ReadString(item, "texture");
            if (!uniform.texturePath.empty() && assets.textureFromId) {
                uniform.texture = assets.textureFromId(uniform.texturePath);
                if (uniform.texture.IsNull()) {
                    Warn("Entity '{}' is missing texture '{}'", entityName, uniform.texturePath);
                }
            }
        } else if (item.contains("value")) {
            const json& value = item.at("value");
            if (value.is_boolean()) {
                uniform.value.x = value.get<bool>() ? 1.0f : 0.0f;
            } else if (value.is_number()) {
                uniform.value.x = value.get<float>();
            } else if (uniform.type == ShaderUniformType::Vec2) {
                glm::vec2 vector(0.0f);
                if (ReadVec2(value, vector)) {
                    uniform.value = glm::vec4(vector, 0.0f, 0.0f);
                }
            } else if (uniform.type == ShaderUniformType::Vec3) {
                glm::vec3 vector(0.0f);
                if (ReadVec3(value, vector, 0.0f)) {
                    uniform.value = glm::vec4(vector, 0.0f);
                }
            } else if (uniform.type == ShaderUniformType::Vec4) {
                ReadVec4(value, uniform.value);
            }
        }
        uniforms.push_back(std::move(uniform));
    }
}

void ReadShaderBinding(
    const json& node,
    const SceneAssetLookup& assets,
    const std::string& entityName,
    ShaderBinding& binding) {
    binding.vertexPath = ReadString(node, "shaderVertex");
    binding.fragmentPath = ReadString(node, "shaderFragment");
    ReadUniforms(node, assets, entityName, binding.uniforms);
    if (!binding.vertexPath.empty() && !binding.fragmentPath.empty() && assets.shaderFromPaths) {
        binding.shader = assets.shaderFromPaths(binding.vertexPath, binding.fragmentPath);
        if (binding.shader.IsNull()) {
            Warn(
                "Entity '{}' is missing shader '{}' / '{}'",
                entityName,
                binding.vertexPath,
                binding.fragmentPath);
        }
    }
}

const char* ScriptTypeName(ScriptFieldType type) {
    switch (type) {
    case ScriptFieldType::Bool:
        return "bool";
    case ScriptFieldType::Int:
        return "int";
    case ScriptFieldType::Float:
        return "float";
    case ScriptFieldType::Vec2:
        return "vec2";
    case ScriptFieldType::String:
        return "string";
    case ScriptFieldType::Entity:
        return "entity";
    }
    return "float";
}

bool ScriptTypeFromName(const std::string& name, ScriptFieldType& out) {
    if (name == "bool") {
        out = ScriptFieldType::Bool;
        return true;
    }
    if (name == "int") {
        out = ScriptFieldType::Int;
        return true;
    }
    if (name == "float") {
        out = ScriptFieldType::Float;
        return true;
    }
    if (name == "vec2") {
        out = ScriptFieldType::Vec2;
        return true;
    }
    if (name == "string") {
        out = ScriptFieldType::String;
        return true;
    }
    if (name == "entity") {
        out = ScriptFieldType::Entity;
        return true;
    }
    return false;
}

json WriteScripts(const Entity& entity) {
    json scripts = json::array();
    for (const ScriptComponent& script : entity.scripts) {
        json node;
        node["behavior"] = script.behavior;
        json fields = json::array();
        for (const ScriptField& field : script.fields) {
            json item;
            item["name"] = field.name;
            item["type"] = ScriptTypeName(field.type);
            switch (field.type) {
            case ScriptFieldType::Bool:
                item["value"] = field.boolean;
                break;
            case ScriptFieldType::Int:
                item["value"] = field.integer;
                break;
            case ScriptFieldType::Float:
                item["value"] = field.number;
                break;
            case ScriptFieldType::Vec2:
                item["value"] = WriteVec2(field.vec);
                break;
            case ScriptFieldType::String:
                item["value"] = field.text;
                break;
            case ScriptFieldType::Entity:
                item["value"] = field.entity;
                break;
            }
            fields.push_back(std::move(item));
        }
        node["fields"] = std::move(fields);
        scripts.push_back(std::move(node));
    }
    return scripts;
}

void ReadScripts(const json& node, Entity& entity) {
    if (!node.contains("scripts") || !node.at("scripts").is_array()) {
        return;
    }
    for (const json& item : node.at("scripts")) {
        if (!item.is_object()) {
            continue;
        }
        ScriptComponent script;
        script.behavior = ReadString(item, "behavior");
        if (script.behavior.empty()) {
            continue;
        }
        if (item.contains("fields") && item.at("fields").is_array()) {
            for (const json& fieldNode : item.at("fields")) {
                if (!fieldNode.is_object()) {
                    continue;
                }
                ScriptField field;
                field.name = ReadString(fieldNode, "name");
                if (field.name.empty()) {
                    continue;
                }
                const std::string typeName = ReadString(fieldNode, "type");
                if (!ScriptTypeFromName(typeName, field.type)) {
                    Warn("Script '{}' on '{}' has unknown field type '{}'", script.behavior, entity.name, typeName);
                    continue;
                }
                const json value = fieldNode.contains("value") ? fieldNode.at("value") : json();
                switch (field.type) {
                case ScriptFieldType::Bool:
                    if (value.is_boolean()) {
                        field.boolean = value.get<bool>();
                    }
                    break;
                case ScriptFieldType::Int:
                    ReadInt(value, field.integer);
                    break;
                case ScriptFieldType::Float:
                    if (value.is_number()) {
                        field.number = value.get<float>();
                    }
                    break;
                case ScriptFieldType::Vec2:
                    ReadVec2(value, field.vec);
                    break;
                case ScriptFieldType::String:
                    if (value.is_string()) {
                        field.text = value.get<std::string>();
                    }
                    break;
                case ScriptFieldType::Entity:
                    ReadId(value, field.entity);
                    break;
                }
                script.fields.push_back(std::move(field));
            }
        }
        entity.scripts.push_back(std::move(script));
    }
}

}  // namespace

json WriteEntity(const Entity& entity, const SceneAssetLookup& assets) {
    (void)assets;
    json node;
    node["id"] = entity.id;
    node["parent"] = entity.parent;
    node["name"] = entity.name;
    if (!entity.tag.empty()) {
        node["tag"] = entity.tag;
    }
    if (!entity.active) {
        node["active"] = false;
    }
    if (entity.persistent) {
        node["persistent"] = true;
    }

    if (entity.transform) {
        json transform;
        transform["position"] = WriteVec3(entity.transform->position);
        transform["rotation"] = WriteQuat(entity.transform->rotation);
        transform["scale"] = WriteVec3(entity.transform->scale);
        node["transform"] = std::move(transform);
    }

    if (entity.sprite) {
        json sprite;
        sprite["tint"] = WriteVec4(entity.sprite->tint);
        if (!entity.sprite->spritePath.empty()) {
            sprite["sprite"] = entity.sprite->spritePath;
        }
        if (!entity.sprite->animation.empty()) {
            sprite["animation"] = entity.sprite->animation;
        }
        sprite["frame"] = entity.sprite->frame;
        sprite["framesPerSecond"] = entity.sprite->framesPerSecond;
        sprite["accumulator"] = entity.sprite->accumulator;
        sprite["sortingLayer"] = entity.sprite->sortingLayer;
        sprite["order"] = entity.sprite->orderInLayer;
        sprite["flipX"] = entity.sprite->flipX;
        sprite["flipY"] = entity.sprite->flipY;
        WriteBlend(sprite, entity.sprite->blend);
        WriteShaderPaths(sprite, entity.sprite->shader.vertexPath, entity.sprite->shader.fragmentPath);
        WriteUniforms(sprite, entity.sprite->shader.uniforms);
        if (!entity.sprite->normalMapPath.empty()) {
            sprite["normalMap"] = entity.sprite->normalMapPath;
        }
        node["sprite"] = std::move(sprite);
    }

    if (entity.shape) {
        json shape;
        const char* kind = "square";
        switch (entity.shape->kind) {
        case ShapeKind::Square: kind = "square"; break;
        case ShapeKind::Circle: kind = "circle"; break;
        case ShapeKind::Triangle: kind = "triangle"; break;
        case ShapeKind::Diamond: kind = "diamond"; break;
        case ShapeKind::Hexagon: kind = "hexagon"; break;
        case ShapeKind::Star: kind = "star"; break;
        }
        shape["kind"] = kind;
        shape["color"] = WriteVec4(entity.shape->color);
        shape["sortingLayer"] = entity.shape->sortingLayer;
        shape["order"] = entity.shape->orderInLayer;
        WriteBlend(shape, entity.shape->blend);
        WriteShaderPaths(shape, entity.shape->shader.vertexPath, entity.shape->shader.fragmentPath);
        WriteUniforms(shape, entity.shape->shader.uniforms);
        node["shape"] = std::move(shape);
    }

    if (entity.tilemap) {
        json tilemap;
        tilemap["columns"] = entity.tilemap->columns;
        tilemap["rows"] = entity.tilemap->rows;
        tilemap["tileSize"] = entity.tilemap->tileSize;
        if (!entity.tilemap->spritePath.empty()) {
            tilemap["sprite"] = entity.tilemap->spritePath;
        }
        tilemap["sortingLayer"] = entity.tilemap->sortingLayer;
        tilemap["order"] = entity.tilemap->orderInLayer;
        WriteBlend(tilemap, entity.tilemap->blend);
        if (entity.tilemap->generateColliders) {
            tilemap["generateColliders"] = true;
            tilemap["colliderFriction"] = entity.tilemap->colliderFriction;
            tilemap["colliderRestitution"] = entity.tilemap->colliderRestitution;
            tilemap["categoryBits"] = entity.tilemap->categoryBits;
            tilemap["maskBits"] = entity.tilemap->maskBits;
        }
        json cells = json::array();
        for (int cell : entity.tilemap->cells) {
            cells.push_back(cell);
        }
        tilemap["cells"] = std::move(cells);
        if (entity.tilemap->autoTile) {
            tilemap["autoTile"] = true;
        }
        if (!entity.tilemap->rules.empty()) {
            json rules = json::array();
            for (const AutoTileRule& rule : entity.tilemap->rules) {
                json frames = json::array();
                for (int frame : rule.frames) {
                    frames.push_back(frame);
                }
                rules.push_back(std::move(frames));
            }
            tilemap["rules"] = std::move(rules);
        }
        const bool hasTerrain = std::any_of(entity.tilemap->terrain.begin(), entity.tilemap->terrain.end(), [](int id) {
            return id >= 0;
        });
        if (hasTerrain) {
            json terrain = json::array();
            for (int id : entity.tilemap->terrain) {
                terrain.push_back(id);
            }
            tilemap["terrain"] = std::move(terrain);
        }
        node["tilemap"] = std::move(tilemap);
    }

    if (entity.collider) {
        json collider;
        collider["offset"] = WriteVec2(entity.collider->offset);
        collider["halfExtents"] = WriteVec2(entity.collider->halfExtents);
        collider["friction"] = entity.collider->friction;
        collider["restitution"] = entity.collider->restitution;
        collider["density"] = entity.collider->density;
        collider["sensor"] = entity.collider->sensor;
        collider["oneWay"] = entity.collider->oneWay;
        collider["categoryBits"] = entity.collider->categoryBits;
        collider["maskBits"] = entity.collider->maskBits;
        node["collider"] = std::move(collider);
    }

    if (entity.circleCollider) {
        json c;
        c["offset"] = WriteVec2(entity.circleCollider->offset);
        c["radius"] = entity.circleCollider->radius;
        c["friction"] = entity.circleCollider->friction;
        c["restitution"] = entity.circleCollider->restitution;
        c["density"] = entity.circleCollider->density;
        c["sensor"] = entity.circleCollider->sensor;
        c["categoryBits"] = entity.circleCollider->categoryBits;
        c["maskBits"] = entity.circleCollider->maskBits;
        node["circleCollider"] = std::move(c);
    }

    if (entity.capsuleCollider) {
        json c;
        c["offset"] = WriteVec2(entity.capsuleCollider->offset);
        c["radius"] = entity.capsuleCollider->radius;
        c["height"] = entity.capsuleCollider->height;
        c["friction"] = entity.capsuleCollider->friction;
        c["restitution"] = entity.capsuleCollider->restitution;
        c["density"] = entity.capsuleCollider->density;
        c["sensor"] = entity.capsuleCollider->sensor;
        c["categoryBits"] = entity.capsuleCollider->categoryBits;
        c["maskBits"] = entity.capsuleCollider->maskBits;
        node["capsuleCollider"] = std::move(c);
    }

    if (entity.polygonCollider) {
        json p;
        p["offset"] = WriteVec2(entity.polygonCollider->offset);
        json pts = json::array();
        for (const glm::vec2& pt : entity.polygonCollider->points) {
            pts.push_back(WriteVec2(pt));
        }
        p["points"] = std::move(pts);
        p["friction"] = entity.polygonCollider->friction;
        p["restitution"] = entity.polygonCollider->restitution;
        p["density"] = entity.polygonCollider->density;
        p["sensor"] = entity.polygonCollider->sensor;
        p["categoryBits"] = entity.polygonCollider->categoryBits;
        p["maskBits"] = entity.polygonCollider->maskBits;
        node["polygonCollider"] = std::move(p);
    }

    if (entity.joint2D) {
        json j;
        const Joint2DComponent& joint = *entity.joint2D;
        switch (joint.type) {
        case Joint2DType::Distance:
            j["type"] = "Distance";
            break;
        case Joint2DType::Revolute:
            j["type"] = "Revolute";
            break;
        case Joint2DType::Weld:
            j["type"] = "Weld";
            break;
        case Joint2DType::Prismatic:
            j["type"] = "Prismatic";
            break;
        }
        j["connectedEntity"] = joint.connectedEntity;
        j["localAnchorA"] = WriteVec2(joint.localAnchorA);
        j["localAnchorB"] = WriteVec2(joint.localAnchorB);
        j["collideConnected"] = joint.collideConnected;
        j["length"] = joint.length;
        j["enableSpring"] = joint.enableSpring;
        j["hertz"] = joint.hertz;
        j["dampingRatio"] = joint.dampingRatio;
        j["minLength"] = joint.minLength;
        j["maxLength"] = joint.maxLength;
        j["enableLimit"] = joint.enableLimit;
        j["lowerAngle"] = joint.lowerAngle;
        j["upperAngle"] = joint.upperAngle;
        j["lowerTranslation"] = joint.lowerTranslation;
        j["upperTranslation"] = joint.upperTranslation;
        j["localAxisA"] = WriteVec2(joint.localAxisA);
        j["enableMotor"] = joint.enableMotor;
        j["motorSpeed"] = joint.motorSpeed;
        j["maxMotorTorque"] = joint.maxMotorTorque;
        j["maxMotorForce"] = joint.maxMotorForce;
        j["linearHertz"] = joint.linearHertz;
        j["angularHertz"] = joint.angularHertz;
        node["joint2D"] = std::move(j);
    }

    if (entity.rigidbody) {
        json body;
        body["type"] = BodyTypeName(entity.rigidbody->type);
        body["gravityScale"] = entity.rigidbody->gravityScale;
        body["fixedRotation"] = entity.rigidbody->fixedRotation;
        body["linearDamping"] = entity.rigidbody->linearDamping;
        node["rigidbody"] = std::move(body);
    }

    auto writeSurface = [](json& node, const glm::vec3& offset, float friction, float restitution, bool sensor,
                            std::uint32_t category, std::uint32_t mask) {
        node["offset"] = WriteVec3(offset);
        node["friction"] = friction;
        node["restitution"] = restitution;
        node["sensor"] = sensor;
        node["categoryBits"] = category;
        node["maskBits"] = mask;
    };
    if (entity.boxCollider3D) {
        json box;
        const BoxCollider3DComponent& c = *entity.boxCollider3D;
        writeSurface(box, c.offset, c.friction, c.restitution, c.sensor, c.categoryBits, c.maskBits);
        box["halfExtents"] = WriteVec3(c.halfExtents);
        box["density"] = c.density;
        node["boxCollider3D"] = std::move(box);
    }
    if (entity.sphereCollider3D) {
        json sphere;
        const SphereCollider3DComponent& c = *entity.sphereCollider3D;
        writeSurface(sphere, c.offset, c.friction, c.restitution, c.sensor, c.categoryBits, c.maskBits);
        sphere["radius"] = c.radius;
        sphere["density"] = c.density;
        node["sphereCollider3D"] = std::move(sphere);
    }
    if (entity.capsuleCollider3D) {
        json capsule;
        const CapsuleCollider3DComponent& c = *entity.capsuleCollider3D;
        writeSurface(capsule, c.offset, c.friction, c.restitution, c.sensor, c.categoryBits, c.maskBits);
        capsule["radius"] = c.radius;
        capsule["height"] = c.height;
        capsule["density"] = c.density;
        node["capsuleCollider3D"] = std::move(capsule);
    }
    if (entity.convexHullCollider3D) {
        json hull;
        const ConvexHullCollider3DComponent& c = *entity.convexHullCollider3D;
        writeSurface(hull, c.offset, c.friction, c.restitution, c.sensor, c.categoryBits, c.maskBits);
        hull["density"] = c.density;
        hull["fromMesh"] = c.fromMesh;
        json points = json::array();
        for (const glm::vec3& point : c.points) {
            points.push_back(WriteVec3(point));
        }
        hull["points"] = std::move(points);
        node["convexHullCollider3D"] = std::move(hull);
    }
    if (entity.meshCollider3D) {
        json mesh;
        const MeshCollider3DComponent& c = *entity.meshCollider3D;
        writeSurface(mesh, c.offset, c.friction, c.restitution, c.sensor, c.categoryBits, c.maskBits);
        mesh["primitive"] = MeshPrimitiveName(c.primitive);
        if (!c.meshPath.empty()) {
            mesh["mesh"] = c.meshPath;
        }
        node["meshCollider3D"] = std::move(mesh);
    }
    if (entity.rigidbody3D) {
        json body;
        const Rigidbody3DComponent& rigid = *entity.rigidbody3D;
        body["type"] = BodyTypeName(rigid.type);
        body["gravityScale"] = rigid.gravityScale;
        body["linearDamping"] = rigid.linearDamping;
        body["angularDamping"] = rigid.angularDamping;
        body["lockTranslationX"] = rigid.lockTranslationX;
        body["lockTranslationY"] = rigid.lockTranslationY;
        body["lockTranslationZ"] = rigid.lockTranslationZ;
        body["lockRotationX"] = rigid.lockRotationX;
        body["lockRotationY"] = rigid.lockRotationY;
        body["lockRotationZ"] = rigid.lockRotationZ;
        node["rigidbody3D"] = std::move(body);
    }
    if (entity.joint3D) {
        json joint;
        const Joint3DComponent& j = *entity.joint3D;
        switch (j.type) {
        case Joint3DType::Hinge:
            joint["type"] = "Hinge";
            break;
        case Joint3DType::Point:
            joint["type"] = "Point";
            break;
        case Joint3DType::Slider:
            joint["type"] = "Slider";
            break;
        case Joint3DType::Fixed:
            joint["type"] = "Fixed";
            break;
        }
        joint["connectedEntity"] = j.connectedEntity;
        joint["localAnchorA"] = WriteVec3(j.localAnchorA);
        joint["localAnchorB"] = WriteVec3(j.localAnchorB);
        joint["localAxis"] = WriteVec3(j.localAxis);
        joint["collideConnected"] = j.collideConnected;
        joint["enableLimit"] = j.enableLimit;
        joint["lowerLimit"] = j.lowerLimit;
        joint["upperLimit"] = j.upperLimit;
        joint["enableMotor"] = j.enableMotor;
        joint["motorSpeed"] = j.motorSpeed;
        joint["maxMotorTorque"] = j.maxMotorTorque;
        node["joint3D"] = std::move(joint);
    }
    if (entity.character3D) {
        json character;
        const CharacterController3DComponent& c = *entity.character3D;
        character["radius"] = c.radius;
        character["height"] = c.height;
        character["maxSlopeDegrees"] = c.maxSlopeDegrees;
        character["stepHeight"] = c.stepHeight;
        character["mass"] = c.mass;
        character["categoryBits"] = c.categoryBits;
        character["maskBits"] = c.maskBits;
        node["character3D"] = std::move(character);
    }

    if (entity.animator) {
        node["animator"] = WriteAnimator(*entity.animator);
    }

    if (entity.ui) {
        node["ui"] = WriteUi(*entity.ui);
    }
    if (entity.text) {
        json text;
        const TextComponent& label = *entity.text;
        text["text"] = label.text;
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

    if (entity.camera) {
        json camera;
        camera["projection"] =
            entity.camera->projection == ProjectionMode::Perspective ? "perspective" : "orthographic";
        camera["orthographicSize"] = entity.camera->orthographicSize;
        camera["fovY"] = entity.camera->fovYDegrees;
        camera["nearClip"] = entity.camera->nearClip;
        camera["farClip"] = entity.camera->farClip;
        camera["rectMin"] = WriteVec2(entity.camera->rectMin);
        camera["rectMax"] = WriteVec2(entity.camera->rectMax);
        camera["primary"] = entity.camera->primary;
        node["camera"] = std::move(camera);
    }

    if (entity.camera2D) {
        json cam2d;
        const Camera2DControllerComponent& c = *entity.camera2D;
        if (c.followTarget != kNullEntity) {
            cam2d["followTarget"] = c.followTarget;
        }
        cam2d["followOffset"] = WriteVec2(c.followOffset);
        cam2d["smoothTime"] = c.smoothTime;
        cam2d["deadzone"] = WriteVec2(c.deadzone);
        cam2d["clampToBounds"] = c.clampToBounds;
        cam2d["boundsMin"] = WriteVec2(c.boundsMin);
        cam2d["boundsMax"] = WriteVec2(c.boundsMax);
        cam2d["traumaDecay"] = c.traumaDecay;
        cam2d["maxShakeOffset"] = c.maxShakeOffset;
        cam2d["maxShakeAngleDegrees"] = c.maxShakeAngleDegrees;
        cam2d["shakeFrequency"] = c.shakeFrequency;
        cam2d["pixelPerfect"] = c.pixelPerfect;
        cam2d["pixelsPerUnit"] = c.pixelsPerUnit;
        node["camera2d"] = std::move(cam2d);
    }

    if (entity.camera3D) {
        json camera;
        const Camera3DControllerComponent& c = *entity.camera3D;
        camera["mode"] = c.mode == Camera3DMode::FirstPerson ? "firstPerson" : "thirdPerson";
        if (c.target != kNullEntity) {
            camera["target"] = c.target;
        }
        camera["pivotOffset"] = WriteVec3(c.pivotOffset);
        camera["eyeOffset"] = WriteVec3(c.eyeOffset);
        camera["yawDegrees"] = c.yawDegrees;
        camera["pitchDegrees"] = c.pitchDegrees;
        camera["minPitchDegrees"] = c.minPitchDegrees;
        camera["maxPitchDegrees"] = c.maxPitchDegrees;
        camera["distance"] = c.distance;
        camera["minDistance"] = c.minDistance;
        camera["maxDistance"] = c.maxDistance;
        camera["zoomStep"] = c.zoomStep;
        camera["mouseLook"] = c.mouseLook;
        camera["mouseSensitivity"] = c.mouseSensitivity;
        camera["requireRightMouse"] = c.requireRightMouse;
        camera["collisionPullback"] = c.collisionPullback;
        camera["collisionRadius"] = c.collisionRadius;
        camera["collisionMask"] = c.collisionMask;
        camera["positionSmoothTime"] = c.positionSmoothTime;
        camera["rotationSmoothTime"] = c.rotationSmoothTime;
        camera["traumaDecay"] = c.traumaDecay;
        camera["maxShakeOffset"] = c.maxShakeOffset;
        camera["maxShakeAngleDegrees"] = c.maxShakeAngleDegrees;
        camera["shakeFrequency"] = c.shakeFrequency;
        node["camera3d"] = std::move(camera);
    }

    if (entity.light2D) {
        json light;
        const Light2DComponent& l = *entity.light2D;
        light["type"] = l.type == Light2DType::Spot ? "spot" : "point";
        light["color"] = WriteVec3(l.color);
        light["intensity"] = l.intensity;
        light["radius"] = l.radius;
        light["falloff"] = l.falloff;
        light["innerAngleDegrees"] = l.innerAngleDegrees;
        light["outerAngleDegrees"] = l.outerAngleDegrees;
        light["castShadows"] = l.castShadows;
        light["zHeight"] = l.zHeight;
        node["light2d"] = std::move(light);
    }

    if (entity.shadowCaster2D) {
        json caster;
        const ShadowCaster2DComponent& s = *entity.shadowCaster2D;
        caster["offset"] = WriteVec2(s.offset);
        caster["halfExtents"] = WriteVec2(s.halfExtents);
        if (!s.points.empty()) {
            json pts = json::array();
            for (const glm::vec2& p : s.points) {
                pts.push_back(WriteVec2(p));
            }
            caster["points"] = std::move(pts);
        }
        node["shadowCaster2d"] = std::move(caster);
    }

    if (entity.mesh) {
        json mesh;
        mesh["primitive"] = MeshPrimitiveName(entity.mesh->primitive);
        if (!entity.mesh->meshPath.empty()) {
            mesh["mesh"] = entity.mesh->meshPath;
        }
        node["mesh"] = std::move(mesh);
    }

    if (entity.material) {
        json material;
        material["albedo"] = WriteVec4(entity.material->albedo);
        if (!entity.material->albedoPath.empty()) {
            material["albedoTexture"] = entity.material->albedoPath;
        }
        material["metallic"] = entity.material->metallic;
        material["roughness"] = entity.material->roughness;
        material["emissive"] = WriteVec3(entity.material->emissive);
        if (!entity.material->normalPath.empty()) {
            material["normalTexture"] = entity.material->normalPath;
        }
        if (!entity.material->metallicRoughnessPath.empty()) {
            material["metallicRoughnessTexture"] = entity.material->metallicRoughnessPath;
        }
        if (!entity.material->aoPath.empty()) {
            material["aoTexture"] = entity.material->aoPath;
        }
        if (!entity.material->emissivePath.empty()) {
            material["emissiveTexture"] = entity.material->emissivePath;
        }
        if (!entity.material->shaderVertex.empty()) {
            material["shaderVertex"] = entity.material->shaderVertex;
        }
        if (!entity.material->shaderFragment.empty()) {
            material["shaderFragment"] = entity.material->shaderFragment;
        }
        WriteBlend(material, entity.material->blend);
        WriteUniforms(material, entity.material->uniforms);
        node["material"] = std::move(material);
    }

    if (entity.light3D) {
        json light;
        const Light3DComponent& source = *entity.light3D;
        const char* typeName = "directional";
        if (source.type == Light3DType::Point) {
            typeName = "point";
        } else if (source.type == Light3DType::Spot) {
            typeName = "spot";
        }
        light["type"] = typeName;
        light["color"] = WriteVec3(source.color);
        light["intensity"] = source.intensity;
        light["range"] = source.range;
        light["innerAngleDegrees"] = source.innerAngleDegrees;
        light["outerAngleDegrees"] = source.outerAngleDegrees;
        light["castShadows"] = source.castShadows;
        node["light3d"] = std::move(light);
    }

    if (entity.skybox) {
        json sky;
        const SkyboxComponent& source = *entity.skybox;
        sky["mode"] = source.mode == SkyboxMode::Hdri ? "hdri" : "procedural";
        sky["zenith"] = WriteVec3(source.zenith);
        sky["horizon"] = WriteVec3(source.horizon);
        sky["ground"] = WriteVec3(source.ground);
        sky["sunSize"] = source.sunSize;
        sky["exposure"] = source.exposure;
        sky["ibl"] = source.ibl;
        if (!source.hdriPath.empty()) {
            sky["hdri"] = source.hdriPath;
        }
        node["skybox"] = std::move(sky);
    }

    if (entity.audioSource) {
        json audioSource;
        if (!entity.audioSource->soundPath.empty()) {
            audioSource["sound"] = entity.audioSource->soundPath;
        }
        const char* busName = "sfx";
        switch (entity.audioSource->bus) {
        case AudioBus::Master:
            busName = "master";
            break;
        case AudioBus::Music:
            busName = "music";
            break;
        case AudioBus::Sfx:
            busName = "sfx";
            break;
        }
        audioSource["bus"] = busName;
        audioSource["volume"] = entity.audioSource->volume;
        audioSource["pitch"] = entity.audioSource->pitch;
        audioSource["loop"] = entity.audioSource->loop;
        audioSource["playOnStart"] = entity.audioSource->playOnStart;
        audioSource["spatial"] = entity.audioSource->spatial;
        const char* rolloffName = "inverse";
        switch (entity.audioSource->rolloffModel) {
        case AudioRolloff::Inverse:
            rolloffName = "inverse";
            break;
        case AudioRolloff::Linear:
            rolloffName = "linear";
            break;
        case AudioRolloff::Exponential:
            rolloffName = "exponential";
            break;
        }
        audioSource["rolloffModel"] = rolloffName;
        audioSource["minDistance"] = entity.audioSource->minDistance;
        audioSource["maxDistance"] = entity.audioSource->maxDistance;
        audioSource["rolloff"] = entity.audioSource->rolloff;
        node["audioSource"] = std::move(audioSource);
    }

    if (entity.particles) {
        const hyko::ParticleEmitterComponent& emitter = *entity.particles;
        json particles;
        const ParticleEmitterComponent defaults;
        particles["spawnRate"] = emitter.spawnRate;
        particles["lifetime"] = emitter.lifetime;
        particles["velocity"] = WriteVec3(emitter.velocity);
        particles["velocityVariance"] = WriteVec3(emitter.velocityVariance);
        particles["gravityScale"] = emitter.gravityScale;
        particles["colorStart"] = WriteVec4(emitter.colorStart);
        particles["colorEnd"] = WriteVec4(emitter.colorEnd);
        particles["sizeStart"] = emitter.sizeStart;
        particles["sizeEnd"] = emitter.sizeEnd;
        particles["maxParticles"] = emitter.maxParticles;
        if (emitter.looping != defaults.looping) {
            particles["looping"] = emitter.looping;
        }
        if (emitter.duration != defaults.duration) {
            particles["duration"] = emitter.duration;
        }
        if (emitter.playOnStart != defaults.playOnStart) {
            particles["playOnStart"] = emitter.playOnStart;
        }
        if (emitter.shape != defaults.shape) {
            particles["shape"] = ParticleShapeName(emitter.shape);
        }
        if (emitter.shapeRadius != defaults.shapeRadius) {
            particles["shapeRadius"] = emitter.shapeRadius;
        }
        if (emitter.shapeEdge != defaults.shapeEdge) {
            particles["shapeEdge"] = emitter.shapeEdge;
        }
        if (emitter.shapeAngleDegrees != defaults.shapeAngleDegrees) {
            particles["shapeAngle"] = emitter.shapeAngleDegrees;
        }
        if (emitter.shapeSize != defaults.shapeSize) {
            particles["shapeSize"] = WriteVec3(emitter.shapeSize);
        }
        if (emitter.rotationDegrees != defaults.rotationDegrees) {
            particles["rotation"] = emitter.rotationDegrees;
        }
        if (emitter.rotationVarianceDegrees != defaults.rotationVarianceDegrees) {
            particles["rotationVariance"] = emitter.rotationVarianceDegrees;
        }
        if (emitter.angularVelocityDegrees != defaults.angularVelocityDegrees) {
            particles["angularVelocity"] = emitter.angularVelocityDegrees;
        }
        if (emitter.angularVelocityVarianceDegrees != defaults.angularVelocityVarianceDegrees) {
            particles["angularVelocityVariance"] = emitter.angularVelocityVarianceDegrees;
        }
        if (emitter.drag != defaults.drag) {
            particles["drag"] = emitter.drag;
        }
        if (emitter.localSpace != defaults.localSpace) {
            particles["localSpace"] = emitter.localSpace;
        }
        if (emitter.sheetFps != defaults.sheetFps) {
            particles["sheetFps"] = emitter.sheetFps;
        }
        if (emitter.renderMode != defaults.renderMode) {
            particles["renderMode"] = ParticleRenderModeName(emitter.renderMode);
        }
        if (emitter.meshPrimitive != defaults.meshPrimitive) {
            particles["meshPrimitive"] = MeshPrimitiveName(emitter.meshPrimitive);
        }
        if (!emitter.meshPath.empty()) {
            particles["mesh"] = emitter.meshPath;
        }
        if (!emitter.spritePath.empty()) {
            particles["sprite"] = emitter.spritePath;
        }
        particles["frame"] = emitter.frame;
        particles["sortingLayer"] = emitter.sortingLayer;
        particles["order"] = emitter.orderInLayer;
        WriteBlend(particles, emitter.blend);
        node["particles"] = std::move(particles);
    }

    if (!entity.scripts.empty()) {
        node["scripts"] = WriteScripts(entity);
    }

    return node;
}

bool ReadEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    if (!node.is_object() || !ReadId(node.value("id", json()), entity.id) || entity.id == kNullEntity) {
        Warn("Skipping a scene entry with no entity id");
        return false;
    }

    entity.parent = kNullEntity;
    if (node.contains("parent")) {
        EntityId parent = kNullEntity;
        if (ReadId(node.at("parent"), parent)) {
            entity.parent = parent;
        }
    }

    entity.name = ReadString(node, "name");
    if (entity.name.empty()) {
        entity.name = "Entity";
    }
    entity.tag = ReadString(node, "tag");
    entity.active = node.contains("active") && node.at("active").is_boolean() ? node.at("active").get<bool>() : true;
    entity.persistent = node.contains("persistent") && node.at("persistent").is_boolean() ? node.at("persistent").get<bool>() : false;

    TransformComponent transform;
    if (node.contains("transform") && node.at("transform").is_object()) {
        const json& value = node.at("transform");
        if (value.contains("position")) {
            ReadVec3(value.at("position"), transform.position, 0.0f);
        }
        if (value.contains("rotation")) {
            ReadQuat(value.at("rotation"), transform.rotation);
        }
        if (value.contains("scale")) {
            ReadVec3(value.at("scale"), transform.scale, 1.0f);
        }
    }
    entity.transform = transform;

    if (node.contains("sprite") && node.at("sprite").is_object()) {
        SpriteComponent sprite;
        const json& value = node.at("sprite");
        if (value.contains("tint")) {
            ReadVec4(value.at("tint"), sprite.tint);
        }
        sprite.spritePath = ReadString(value, "sprite");
        sprite.animation = ReadString(value, "animation");
        if (value.contains("frame")) {
            ReadInt(value.at("frame"), sprite.frame);
        }
        if (value.contains("framesPerSecond") && value.at("framesPerSecond").is_number()) {
            sprite.framesPerSecond = value.at("framesPerSecond").get<float>();
        }
        if (value.contains("accumulator") && value.at("accumulator").is_number()) {
            sprite.accumulator = value.at("accumulator").get<float>();
        }
        sprite.sortingLayer = ReadString(value, "sortingLayer");
        if (sprite.sortingLayer.empty()) {
            sprite.sortingLayer = "Default";
        }
        if (value.contains("order")) {
            ReadInt(value.at("order"), sprite.orderInLayer);
        }
        if (value.contains("flipX") && value.at("flipX").is_boolean()) {
            sprite.flipX = value.at("flipX").get<bool>();
        }
        if (value.contains("flipY") && value.at("flipY").is_boolean()) {
            sprite.flipY = value.at("flipY").get<bool>();
        }
        ReadBlend(value, sprite.blend);
        ReadShaderBinding(value, assets, entity.name, sprite.shader);
        sprite.normalMapPath = ReadString(value, "normalMap");
        if (!sprite.normalMapPath.empty() && assets.textureFromId) {
            sprite.normalMap = assets.textureFromId(sprite.normalMapPath);
        }
        if (!sprite.spritePath.empty()) {
            sprite.asset = ResolveSprite(assets, sprite.spritePath, entity.name);
        } else if (version < 2) {
            const std::string textureId = ReadString(value, "texture");
            if (!textureId.empty()) {
                Warn("Sprite on '{}' used texture '{}'. It loads as a solid color.", entity.name, textureId);
            }
        }
        entity.sprite = std::move(sprite);
    }

    if (node.contains("shape") && node.at("shape").is_object()) {
        ShapeComponent shape;
        const json& value = node.at("shape");
        const std::string kind = ReadString(value, "kind");
        if (kind == "circle") {
            shape.kind = ShapeKind::Circle;
        } else if (kind == "triangle") {
            shape.kind = ShapeKind::Triangle;
        } else if (kind == "diamond") {
            shape.kind = ShapeKind::Diamond;
        } else if (kind == "hexagon") {
            shape.kind = ShapeKind::Hexagon;
        } else if (kind == "star") {
            shape.kind = ShapeKind::Star;
        } else {
            shape.kind = ShapeKind::Square;
        }
        if (value.contains("color")) {
            ReadVec4(value.at("color"), shape.color);
        }
        const std::string layer = ReadString(value, "sortingLayer");
        if (!layer.empty()) {
            shape.sortingLayer = layer;
        }
        if (value.contains("order")) {
            ReadInt(value.at("order"), shape.orderInLayer);
        }
        ReadBlend(value, shape.blend);
        ReadShaderBinding(value, assets, entity.name, shape.shader);
        entity.shape = std::move(shape);
    }

    if (node.contains("animation") && node.at("animation").is_object()) {
        Warn("Animation on '{}' was dropped. Animations now live on a sprite file.", entity.name);
    }

    if (node.contains("tilemap") && node.at("tilemap").is_object()) {
        TilemapComponent tilemap;
        const json& value = node.at("tilemap");
        int columns = tilemap.columns;
        int rows = tilemap.rows;
        if (value.contains("columns")) {
            ReadInt(value.at("columns"), columns);
        }
        if (value.contains("rows")) {
            ReadInt(value.at("rows"), rows);
        }
        columns = std::clamp(columns, kMinMapSize, kMaxMapSize);
        rows = std::clamp(rows, kMinMapSize, kMaxMapSize);
        tilemap.columns = columns;
        tilemap.rows = rows;
        tilemap.cells.assign(static_cast<std::size_t>(columns * rows), -1);
        if (value.contains("tileSize") && value.at("tileSize").is_number()) {
            tilemap.tileSize = value.at("tileSize").get<float>();
        }
        if (value.contains("cells") && value.at("cells").is_array()) {
            const json& cells = value.at("cells");
            const std::size_t count = std::min(cells.size(), tilemap.cells.size());
            for (std::size_t index = 0; index < count; ++index) {
                int cell = -1;
                if (ReadInt(cells.at(index), cell)) {
                    tilemap.cells[index] = cell;
                }
            }
        }
        tilemap.spritePath = ReadString(value, "sprite");
        tilemap.sortingLayer = ReadString(value, "sortingLayer");
        if (tilemap.sortingLayer.empty()) {
            tilemap.sortingLayer = "Default";
        }
        if (value.contains("order")) {
            ReadInt(value.at("order"), tilemap.orderInLayer);
        }
        ReadBlend(value, tilemap.blend);
        if (value.contains("generateColliders") && value.at("generateColliders").is_boolean()) {
            tilemap.generateColliders = value.at("generateColliders").get<bool>();
        }
        if (value.contains("colliderFriction") && value.at("colliderFriction").is_number()) {
            tilemap.colliderFriction = value.at("colliderFriction").get<float>();
        }
        if (value.contains("colliderRestitution") && value.at("colliderRestitution").is_number()) {
            tilemap.colliderRestitution = value.at("colliderRestitution").get<float>();
        }
        if (value.contains("categoryBits") && value.at("categoryBits").is_number_unsigned()) {
            tilemap.categoryBits = value.at("categoryBits").get<std::uint64_t>();
        }
        if (value.contains("maskBits") && value.at("maskBits").is_number_unsigned()) {
            tilemap.maskBits = value.at("maskBits").get<std::uint64_t>();
        }
        if (value.contains("autoTile") && value.at("autoTile").is_boolean()) {
            tilemap.autoTile = value.at("autoTile").get<bool>();
        }
        if (value.contains("rules") && value.at("rules").is_array()) {
            for (const json& ruleNode : value.at("rules")) {
                if (!ruleNode.is_array()) {
                    continue;
                }
                AutoTileRule rule;
                const std::size_t count = std::min(ruleNode.size(), rule.frames.size());
                for (std::size_t index = 0; index < count; ++index) {
                    int frame = 0;
                    if (ReadInt(ruleNode.at(index), frame)) {
                        rule.frames[index] = frame;
                    }
                }
                tilemap.rules.push_back(rule);
            }
        }
        if (value.contains("terrain") && value.at("terrain").is_array()) {
            const json& terrain = value.at("terrain");
            tilemap.terrain.assign(tilemap.cells.size(), -1);
            const std::size_t count = std::min(terrain.size(), tilemap.terrain.size());
            for (std::size_t index = 0; index < count; ++index) {
                int id = -1;
                if (ReadInt(terrain.at(index), id)) {
                    tilemap.terrain[index] = id;
                }
            }
        }
        if (!tilemap.spritePath.empty()) {
            tilemap.asset = ResolveSprite(assets, tilemap.spritePath, entity.name);
        } else {
            const std::string sheetId = ReadString(value, "sheet");
            if (!sheetId.empty()) {
                Warn("Tilemap on '{}' used sprite sheet '{}', which is no longer available", entity.name, sheetId);
            }
        }
        entity.tilemap = std::move(tilemap);
    }

    if (node.contains("collider") && node.at("collider").is_object()) {
        BoxColliderComponent collider;
        const json& value = node.at("collider");
        if (value.contains("offset")) {
            ReadVec2(value.at("offset"), collider.offset);
        }
        if (value.contains("halfExtents")) {
            ReadVec2(value.at("halfExtents"), collider.halfExtents);
        }
        if (value.contains("friction") && value.at("friction").is_number()) {
            collider.friction = value.at("friction").get<float>();
        }
        if (value.contains("restitution") && value.at("restitution").is_number()) {
            collider.restitution = value.at("restitution").get<float>();
        }
        if (value.contains("density") && value.at("density").is_number()) {
            collider.density = value.at("density").get<float>();
        }
        if (value.contains("sensor") && value.at("sensor").is_boolean()) {
            collider.sensor = value.at("sensor").get<bool>();
        }
        if (value.contains("oneWay") && value.at("oneWay").is_boolean()) {
            collider.oneWay = value.at("oneWay").get<bool>();
        }
        if (value.contains("categoryBits") && value.at("categoryBits").is_number_unsigned()) {
            collider.categoryBits = value.at("categoryBits").get<std::uint64_t>();
        }
        if (value.contains("maskBits") && value.at("maskBits").is_number_unsigned()) {
            collider.maskBits = value.at("maskBits").get<std::uint64_t>();
        }
        entity.collider = collider;
    }

    if (node.contains("circleCollider") && node.at("circleCollider").is_object()) {
        CircleCollider2DComponent c;
        const json& value = node.at("circleCollider");
        if (value.contains("offset")) {
            ReadVec2(value.at("offset"), c.offset);
        }
        if (value.contains("radius") && value.at("radius").is_number()) {
            c.radius = value.at("radius").get<float>();
        }
        if (value.contains("friction") && value.at("friction").is_number()) {
            c.friction = value.at("friction").get<float>();
        }
        if (value.contains("restitution") && value.at("restitution").is_number()) {
            c.restitution = value.at("restitution").get<float>();
        }
        if (value.contains("density") && value.at("density").is_number()) {
            c.density = value.at("density").get<float>();
        }
        if (value.contains("sensor") && value.at("sensor").is_boolean()) {
            c.sensor = value.at("sensor").get<bool>();
        }
        if (value.contains("categoryBits") && value.at("categoryBits").is_number_unsigned()) {
            c.categoryBits = value.at("categoryBits").get<std::uint64_t>();
        }
        if (value.contains("maskBits") && value.at("maskBits").is_number_unsigned()) {
            c.maskBits = value.at("maskBits").get<std::uint64_t>();
        }
        entity.circleCollider = c;
    }

    if (node.contains("capsuleCollider") && node.at("capsuleCollider").is_object()) {
        CapsuleCollider2DComponent c;
        const json& value = node.at("capsuleCollider");
        if (value.contains("offset")) {
            ReadVec2(value.at("offset"), c.offset);
        }
        if (value.contains("radius") && value.at("radius").is_number()) {
            c.radius = value.at("radius").get<float>();
        }
        if (value.contains("height") && value.at("height").is_number()) {
            c.height = value.at("height").get<float>();
        }
        if (value.contains("friction") && value.at("friction").is_number()) {
            c.friction = value.at("friction").get<float>();
        }
        if (value.contains("restitution") && value.at("restitution").is_number()) {
            c.restitution = value.at("restitution").get<float>();
        }
        if (value.contains("density") && value.at("density").is_number()) {
            c.density = value.at("density").get<float>();
        }
        if (value.contains("sensor") && value.at("sensor").is_boolean()) {
            c.sensor = value.at("sensor").get<bool>();
        }
        if (value.contains("categoryBits") && value.at("categoryBits").is_number_unsigned()) {
            c.categoryBits = value.at("categoryBits").get<std::uint64_t>();
        }
        if (value.contains("maskBits") && value.at("maskBits").is_number_unsigned()) {
            c.maskBits = value.at("maskBits").get<std::uint64_t>();
        }
        entity.capsuleCollider = c;
    }

    if (node.contains("polygonCollider") && node.at("polygonCollider").is_object()) {
        PolygonCollider2DComponent p;
        const json& value = node.at("polygonCollider");
        if (value.contains("offset")) {
            ReadVec2(value.at("offset"), p.offset);
        }
        if (value.contains("points") && value.at("points").is_array()) {
            p.points.clear();
            for (const json& pt : value.at("points")) {
                glm::vec2 v{0.0f, 0.0f};
                if (ReadVec2(pt, v)) {
                    p.points.push_back(v);
                }
            }
        }
        if (value.contains("friction") && value.at("friction").is_number()) {
            p.friction = value.at("friction").get<float>();
        }
        if (value.contains("restitution") && value.at("restitution").is_number()) {
            p.restitution = value.at("restitution").get<float>();
        }
        if (value.contains("density") && value.at("density").is_number()) {
            p.density = value.at("density").get<float>();
        }
        if (value.contains("sensor") && value.at("sensor").is_boolean()) {
            p.sensor = value.at("sensor").get<bool>();
        }
        if (value.contains("categoryBits") && value.at("categoryBits").is_number_unsigned()) {
            p.categoryBits = value.at("categoryBits").get<std::uint64_t>();
        }
        if (value.contains("maskBits") && value.at("maskBits").is_number_unsigned()) {
            p.maskBits = value.at("maskBits").get<std::uint64_t>();
        }
        entity.polygonCollider = std::move(p);
    }

    if (node.contains("joint2D") && node.at("joint2D").is_object()) {
        Joint2DComponent j;
        const json& value = node.at("joint2D");
        const std::string typeName = ReadString(value, "type");
        if (typeName == "Revolute") {
            j.type = Joint2DType::Revolute;
        } else if (typeName == "Weld") {
            j.type = Joint2DType::Weld;
        } else if (typeName == "Prismatic") {
            j.type = Joint2DType::Prismatic;
        } else {
            j.type = Joint2DType::Distance;
        }
        if (value.contains("connectedEntity") && value.at("connectedEntity").is_number_unsigned()) {
            j.connectedEntity = value.at("connectedEntity").get<EntityId>();
        }
        if (value.contains("localAnchorA")) {
            ReadVec2(value.at("localAnchorA"), j.localAnchorA);
        }
        if (value.contains("localAnchorB")) {
            ReadVec2(value.at("localAnchorB"), j.localAnchorB);
        }
        if (value.contains("collideConnected") && value.at("collideConnected").is_boolean()) {
            j.collideConnected = value.at("collideConnected").get<bool>();
        }
        if (value.contains("length") && value.at("length").is_number()) {
            j.length = value.at("length").get<float>();
        }
        if (value.contains("enableSpring") && value.at("enableSpring").is_boolean()) {
            j.enableSpring = value.at("enableSpring").get<bool>();
        }
        if (value.contains("hertz") && value.at("hertz").is_number()) {
            j.hertz = value.at("hertz").get<float>();
        }
        if (value.contains("dampingRatio") && value.at("dampingRatio").is_number()) {
            j.dampingRatio = value.at("dampingRatio").get<float>();
        }
        if (value.contains("minLength") && value.at("minLength").is_number()) {
            j.minLength = value.at("minLength").get<float>();
        }
        if (value.contains("maxLength") && value.at("maxLength").is_number()) {
            j.maxLength = value.at("maxLength").get<float>();
        }
        if (value.contains("enableLimit") && value.at("enableLimit").is_boolean()) {
            j.enableLimit = value.at("enableLimit").get<bool>();
        }
        if (value.contains("lowerAngle") && value.at("lowerAngle").is_number()) {
            j.lowerAngle = value.at("lowerAngle").get<float>();
        }
        if (value.contains("upperAngle") && value.at("upperAngle").is_number()) {
            j.upperAngle = value.at("upperAngle").get<float>();
        }
        if (value.contains("lowerTranslation") && value.at("lowerTranslation").is_number()) {
            j.lowerTranslation = value.at("lowerTranslation").get<float>();
        }
        if (value.contains("upperTranslation") && value.at("upperTranslation").is_number()) {
            j.upperTranslation = value.at("upperTranslation").get<float>();
        }
        if (value.contains("localAxisA")) {
            ReadVec2(value.at("localAxisA"), j.localAxisA);
        }
        if (value.contains("enableMotor") && value.at("enableMotor").is_boolean()) {
            j.enableMotor = value.at("enableMotor").get<bool>();
        }
        if (value.contains("motorSpeed") && value.at("motorSpeed").is_number()) {
            j.motorSpeed = value.at("motorSpeed").get<float>();
        }
        if (value.contains("maxMotorTorque") && value.at("maxMotorTorque").is_number()) {
            j.maxMotorTorque = value.at("maxMotorTorque").get<float>();
        }
        if (value.contains("maxMotorForce") && value.at("maxMotorForce").is_number()) {
            j.maxMotorForce = value.at("maxMotorForce").get<float>();
        }
        if (value.contains("linearHertz") && value.at("linearHertz").is_number()) {
            j.linearHertz = value.at("linearHertz").get<float>();
        }
        if (value.contains("angularHertz") && value.at("angularHertz").is_number()) {
            j.angularHertz = value.at("angularHertz").get<float>();
        }
        entity.joint2D = j;
    }

    if (node.contains("rigidbody") && node.at("rigidbody").is_object()) {
        entity.rigidbody = ReadRigidbody(node.at("rigidbody"));
    }

    auto readBits = [](const json& value, const char* key, std::uint32_t fallback) {
        if (!value.contains(key) || !value.at(key).is_number()) {
            return fallback;
        }
        const double number = value.at(key).get<double>();
        if (number < 0.0) {
            return fallback;
        }
        return static_cast<std::uint32_t>(number);
    };
    auto readFlag = [](const json& value, const char* key, bool fallback) {
        if (value.contains(key) && value.at(key).is_boolean()) {
            return value.at(key).get<bool>();
        }
        return fallback;
    };
    auto readNumber = [](const json& value, const char* key, float fallback) {
        if (value.contains(key) && value.at(key).is_number()) {
            return value.at(key).get<float>();
        }
        return fallback;
    };

    if (node.contains("boxCollider3D") && node.at("boxCollider3D").is_object()) {
        BoxCollider3DComponent box;
        const json& value = node.at("boxCollider3D");
        if (value.contains("offset")) {
            ReadVec3(value.at("offset"), box.offset, 0.0f);
        }
        if (value.contains("halfExtents")) {
            ReadVec3(value.at("halfExtents"), box.halfExtents, box.halfExtents.z);
        }
        box.friction = readNumber(value, "friction", box.friction);
        box.restitution = readNumber(value, "restitution", box.restitution);
        box.density = readNumber(value, "density", box.density);
        box.sensor = readFlag(value, "sensor", box.sensor);
        box.categoryBits = readBits(value, "categoryBits", box.categoryBits);
        box.maskBits = readBits(value, "maskBits", box.maskBits);
        entity.boxCollider3D = box;
    }
    if (node.contains("sphereCollider3D") && node.at("sphereCollider3D").is_object()) {
        SphereCollider3DComponent sphere;
        const json& value = node.at("sphereCollider3D");
        if (value.contains("offset")) {
            ReadVec3(value.at("offset"), sphere.offset, 0.0f);
        }
        sphere.radius = readNumber(value, "radius", sphere.radius);
        sphere.friction = readNumber(value, "friction", sphere.friction);
        sphere.restitution = readNumber(value, "restitution", sphere.restitution);
        sphere.density = readNumber(value, "density", sphere.density);
        sphere.sensor = readFlag(value, "sensor", sphere.sensor);
        sphere.categoryBits = readBits(value, "categoryBits", sphere.categoryBits);
        sphere.maskBits = readBits(value, "maskBits", sphere.maskBits);
        entity.sphereCollider3D = sphere;
    }
    if (node.contains("capsuleCollider3D") && node.at("capsuleCollider3D").is_object()) {
        CapsuleCollider3DComponent capsule;
        const json& value = node.at("capsuleCollider3D");
        if (value.contains("offset")) {
            ReadVec3(value.at("offset"), capsule.offset, 0.0f);
        }
        capsule.radius = readNumber(value, "radius", capsule.radius);
        capsule.height = readNumber(value, "height", capsule.height);
        capsule.friction = readNumber(value, "friction", capsule.friction);
        capsule.restitution = readNumber(value, "restitution", capsule.restitution);
        capsule.density = readNumber(value, "density", capsule.density);
        capsule.sensor = readFlag(value, "sensor", capsule.sensor);
        capsule.categoryBits = readBits(value, "categoryBits", capsule.categoryBits);
        capsule.maskBits = readBits(value, "maskBits", capsule.maskBits);
        entity.capsuleCollider3D = capsule;
    }
    if (node.contains("convexHullCollider3D") && node.at("convexHullCollider3D").is_object()) {
        ConvexHullCollider3DComponent hull;
        const json& value = node.at("convexHullCollider3D");
        if (value.contains("offset")) {
            ReadVec3(value.at("offset"), hull.offset, 0.0f);
        }
        hull.friction = readNumber(value, "friction", hull.friction);
        hull.restitution = readNumber(value, "restitution", hull.restitution);
        hull.density = readNumber(value, "density", hull.density);
        hull.sensor = readFlag(value, "sensor", hull.sensor);
        hull.fromMesh = readFlag(value, "fromMesh", hull.fromMesh);
        hull.categoryBits = readBits(value, "categoryBits", hull.categoryBits);
        hull.maskBits = readBits(value, "maskBits", hull.maskBits);
        if (value.contains("points") && value.at("points").is_array()) {
            hull.points.clear();
            for (const json& point : value.at("points")) {
                glm::vec3 parsed{0.0f};
                if (ReadVec3(point, parsed, 0.0f)) {
                    hull.points.push_back(parsed);
                }
            }
        }
        entity.convexHullCollider3D = std::move(hull);
    }
    if (node.contains("meshCollider3D") && node.at("meshCollider3D").is_object()) {
        MeshCollider3DComponent mesh;
        const json& value = node.at("meshCollider3D");
        if (value.contains("offset")) {
            ReadVec3(value.at("offset"), mesh.offset, 0.0f);
        }
        const std::string primitive = ReadString(value, "primitive");
        if (!MeshPrimitiveFromName(primitive, mesh.primitive)) {
            mesh.primitive = MeshPrimitive::Cube;
        }
        mesh.meshPath = ReadString(value, "mesh");
        mesh.friction = readNumber(value, "friction", mesh.friction);
        mesh.restitution = readNumber(value, "restitution", mesh.restitution);
        mesh.sensor = readFlag(value, "sensor", mesh.sensor);
        mesh.categoryBits = readBits(value, "categoryBits", mesh.categoryBits);
        mesh.maskBits = readBits(value, "maskBits", mesh.maskBits);
        entity.meshCollider3D = std::move(mesh);
    }
    if (node.contains("rigidbody3D") && node.at("rigidbody3D").is_object()) {
        Rigidbody3DComponent body;
        const json& value = node.at("rigidbody3D");
        body.type = value.contains("type") ? ReadBodyType(value.at("type")) : BodyType::Dynamic;
        body.gravityScale = readNumber(value, "gravityScale", body.gravityScale);
        body.linearDamping = readNumber(value, "linearDamping", body.linearDamping);
        body.angularDamping = readNumber(value, "angularDamping", body.angularDamping);
        body.lockTranslationX = readFlag(value, "lockTranslationX", false);
        body.lockTranslationY = readFlag(value, "lockTranslationY", false);
        body.lockTranslationZ = readFlag(value, "lockTranslationZ", false);
        body.lockRotationX = readFlag(value, "lockRotationX", false);
        body.lockRotationY = readFlag(value, "lockRotationY", false);
        body.lockRotationZ = readFlag(value, "lockRotationZ", false);
        entity.rigidbody3D = body;
    }
    if (node.contains("joint3D") && node.at("joint3D").is_object()) {
        Joint3DComponent joint;
        const json& value = node.at("joint3D");
        const std::string type = ReadString(value, "type");
        if (type == "Hinge") {
            joint.type = Joint3DType::Hinge;
        } else if (type == "Point") {
            joint.type = Joint3DType::Point;
        } else if (type == "Slider") {
            joint.type = Joint3DType::Slider;
        } else {
            joint.type = Joint3DType::Fixed;
        }
        if (value.contains("connectedEntity")) {
            EntityId connected = kNullEntity;
            if (ReadId(value.at("connectedEntity"), connected)) {
                joint.connectedEntity = connected;
            }
        }
        if (value.contains("localAnchorA")) {
            ReadVec3(value.at("localAnchorA"), joint.localAnchorA, 0.0f);
        }
        if (value.contains("localAnchorB")) {
            ReadVec3(value.at("localAnchorB"), joint.localAnchorB, 0.0f);
        }
        if (value.contains("localAxis")) {
            ReadVec3(value.at("localAxis"), joint.localAxis, 0.0f);
        }
        joint.collideConnected = readFlag(value, "collideConnected", joint.collideConnected);
        joint.enableLimit = readFlag(value, "enableLimit", joint.enableLimit);
        joint.lowerLimit = readNumber(value, "lowerLimit", joint.lowerLimit);
        joint.upperLimit = readNumber(value, "upperLimit", joint.upperLimit);
        joint.enableMotor = readFlag(value, "enableMotor", joint.enableMotor);
        joint.motorSpeed = readNumber(value, "motorSpeed", joint.motorSpeed);
        joint.maxMotorTorque = readNumber(value, "maxMotorTorque", joint.maxMotorTorque);
        entity.joint3D = joint;
    }
    if (node.contains("character3D") && node.at("character3D").is_object()) {
        CharacterController3DComponent character;
        const json& value = node.at("character3D");
        character.radius = readNumber(value, "radius", character.radius);
        character.height = readNumber(value, "height", character.height);
        character.maxSlopeDegrees = readNumber(value, "maxSlopeDegrees", character.maxSlopeDegrees);
        character.stepHeight = readNumber(value, "stepHeight", character.stepHeight);
        character.mass = readNumber(value, "mass", character.mass);
        character.categoryBits = readBits(value, "categoryBits", character.categoryBits);
        character.maskBits = readBits(value, "maskBits", character.maskBits);
        entity.character3D = character;
    }

    if (node.contains("animator") && node.at("animator").is_object()) {
        entity.animator = ReadAnimator(node.at("animator"));
    }
    if (node.contains("ui") && node.at("ui").is_object()) {
        entity.ui = ReadUi(node.at("ui"), assets, entity.name);
    }
    if (node.contains("text") && node.at("text").is_object()) {
        TextComponent label;
        const json& value = node.at("text");
        label.text = ReadString(value, "text");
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

    if (node.contains("camera") && node.at("camera").is_object()) {
        CameraComponent camera;
        const json& value = node.at("camera");
        const std::string projection = ReadString(value, "projection");
        if (projection == "perspective") {
            camera.projection = ProjectionMode::Perspective;
            camera.nearClip = CameraComponent::kPerspectiveNear;
            camera.farClip = CameraComponent::kPerspectiveFar;
        }
        if (value.contains("orthographicSize") && value.at("orthographicSize").is_number()) {
            camera.orthographicSize = value.at("orthographicSize").get<float>();
        }
        if (value.contains("fovY") && value.at("fovY").is_number()) {
            camera.fovYDegrees = value.at("fovY").get<float>();
        }
        if (value.contains("nearClip") && value.at("nearClip").is_number()) {
            camera.nearClip = value.at("nearClip").get<float>();
        }
        if (value.contains("farClip") && value.at("farClip").is_number()) {
            camera.farClip = value.at("farClip").get<float>();
        }
        if (value.contains("rectMin")) {
            ReadVec2(value.at("rectMin"), camera.rectMin);
        }
        if (value.contains("rectMax")) {
            ReadVec2(value.at("rectMax"), camera.rectMax);
        }
        camera.ClampViewportRect();
        if (value.contains("primary") && value.at("primary").is_boolean()) {
            camera.primary = value.at("primary").get<bool>();
        }
        entity.camera = camera;
    }

    if (node.contains("camera2d") && node.at("camera2d").is_object()) {
        Camera2DControllerComponent cam2d;
        const json& value = node.at("camera2d");
        if (value.contains("followTarget")) {
            EntityId target = kNullEntity;
            if (ReadId(value.at("followTarget"), target)) {
                cam2d.followTarget = target;
            }
        }
        if (value.contains("followOffset")) {
            ReadVec2(value.at("followOffset"), cam2d.followOffset);
        }
        if (value.contains("smoothTime") && value.at("smoothTime").is_number()) {
            cam2d.smoothTime = value.at("smoothTime").get<float>();
        }
        if (value.contains("deadzone")) {
            ReadVec2(value.at("deadzone"), cam2d.deadzone);
        }
        if (value.contains("clampToBounds") && value.at("clampToBounds").is_boolean()) {
            cam2d.clampToBounds = value.at("clampToBounds").get<bool>();
        }
        if (value.contains("boundsMin")) {
            ReadVec2(value.at("boundsMin"), cam2d.boundsMin);
        }
        if (value.contains("boundsMax")) {
            ReadVec2(value.at("boundsMax"), cam2d.boundsMax);
        }
        if (value.contains("traumaDecay") && value.at("traumaDecay").is_number()) {
            cam2d.traumaDecay = value.at("traumaDecay").get<float>();
        }
        if (value.contains("maxShakeOffset") && value.at("maxShakeOffset").is_number()) {
            cam2d.maxShakeOffset = value.at("maxShakeOffset").get<float>();
        }
        if (value.contains("maxShakeAngleDegrees") && value.at("maxShakeAngleDegrees").is_number()) {
            cam2d.maxShakeAngleDegrees = value.at("maxShakeAngleDegrees").get<float>();
        }
        if (value.contains("shakeFrequency") && value.at("shakeFrequency").is_number()) {
            cam2d.shakeFrequency = value.at("shakeFrequency").get<float>();
        }
        if (value.contains("pixelPerfect") && value.at("pixelPerfect").is_boolean()) {
            cam2d.pixelPerfect = value.at("pixelPerfect").get<bool>();
        }
        if (value.contains("pixelsPerUnit") && value.at("pixelsPerUnit").is_number()) {
            cam2d.pixelsPerUnit = value.at("pixelsPerUnit").get<float>();
        }
        entity.camera2D = cam2d;
    }

    if (node.contains("camera3d") && node.at("camera3d").is_object()) {
        Camera3DControllerComponent camera;
        const json& value = node.at("camera3d");
        if (ReadString(value, "mode") == "firstPerson") {
            camera.mode = Camera3DMode::FirstPerson;
        }
        if (value.contains("target")) {
            EntityId target = kNullEntity;
            if (ReadId(value.at("target"), target)) {
                camera.target = target;
            }
        }
        if (value.contains("pivotOffset")) {
            ReadVec3(value.at("pivotOffset"), camera.pivotOffset, 0.0f);
        }
        if (value.contains("eyeOffset")) {
            ReadVec3(value.at("eyeOffset"), camera.eyeOffset, 0.0f);
        }
        const auto readNumber = [&](const char* key, float& out) {
            if (value.contains(key) && value.at(key).is_number()) {
                out = value.at(key).get<float>();
            }
        };
        readNumber("yawDegrees", camera.yawDegrees);
        readNumber("pitchDegrees", camera.pitchDegrees);
        readNumber("minPitchDegrees", camera.minPitchDegrees);
        readNumber("maxPitchDegrees", camera.maxPitchDegrees);
        readNumber("distance", camera.distance);
        readNumber("minDistance", camera.minDistance);
        readNumber("maxDistance", camera.maxDistance);
        readNumber("zoomStep", camera.zoomStep);
        readNumber("mouseSensitivity", camera.mouseSensitivity);
        readNumber("collisionRadius", camera.collisionRadius);
        readNumber("positionSmoothTime", camera.positionSmoothTime);
        readNumber("rotationSmoothTime", camera.rotationSmoothTime);
        readNumber("traumaDecay", camera.traumaDecay);
        readNumber("maxShakeOffset", camera.maxShakeOffset);
        readNumber("maxShakeAngleDegrees", camera.maxShakeAngleDegrees);
        readNumber("shakeFrequency", camera.shakeFrequency);
        if (value.contains("mouseLook") && value.at("mouseLook").is_boolean()) {
            camera.mouseLook = value.at("mouseLook").get<bool>();
        }
        if (value.contains("requireRightMouse") && value.at("requireRightMouse").is_boolean()) {
            camera.requireRightMouse = value.at("requireRightMouse").get<bool>();
        }
        if (value.contains("collisionPullback") && value.at("collisionPullback").is_boolean()) {
            camera.collisionPullback = value.at("collisionPullback").get<bool>();
        }
        if (value.contains("collisionMask") && value.at("collisionMask").is_number_unsigned()) {
            camera.collisionMask = value.at("collisionMask").get<std::uint32_t>();
        } else if (value.contains("collisionMask") && value.at("collisionMask").is_number_integer()) {
            camera.collisionMask = static_cast<std::uint32_t>(value.at("collisionMask").get<std::int64_t>());
        }
        camera.currentDistance = camera.distance;
        entity.camera3D = camera;
    }

    if (node.contains("light2d") && node.at("light2d").is_object()) {
        Light2DComponent light;
        const json& value = node.at("light2d");
        if (ReadString(value, "type") == "spot") {
            light.type = Light2DType::Spot;
        }
        if (value.contains("color")) {
            ReadVec3(value.at("color"), light.color, 1.0f);
        }
        if (value.contains("intensity") && value.at("intensity").is_number()) {
            light.intensity = value.at("intensity").get<float>();
        }
        if (value.contains("radius") && value.at("radius").is_number()) {
            light.radius = value.at("radius").get<float>();
        }
        if (value.contains("falloff") && value.at("falloff").is_number()) {
            light.falloff = value.at("falloff").get<float>();
        }
        if (value.contains("innerAngleDegrees") && value.at("innerAngleDegrees").is_number()) {
            light.innerAngleDegrees = value.at("innerAngleDegrees").get<float>();
        }
        if (value.contains("outerAngleDegrees") && value.at("outerAngleDegrees").is_number()) {
            light.outerAngleDegrees = value.at("outerAngleDegrees").get<float>();
        }
        if (value.contains("castShadows") && value.at("castShadows").is_boolean()) {
            light.castShadows = value.at("castShadows").get<bool>();
        }
        if (value.contains("zHeight") && value.at("zHeight").is_number()) {
            light.zHeight = value.at("zHeight").get<float>();
        }
        entity.light2D = light;
    }

    if (node.contains("shadowCaster2d") && node.at("shadowCaster2d").is_object()) {
        ShadowCaster2DComponent caster;
        const json& value = node.at("shadowCaster2d");
        if (value.contains("offset")) {
            ReadVec2(value.at("offset"), caster.offset);
        }
        if (value.contains("halfExtents")) {
            ReadVec2(value.at("halfExtents"), caster.halfExtents);
        }
        if (value.contains("points") && value.at("points").is_array()) {
            for (const json& pt : value.at("points")) {
                glm::vec2 parsed(0.0f);
                if (ReadVec2(pt, parsed)) {
                    caster.points.push_back(parsed);
                }
            }
        }
        entity.shadowCaster2D = std::move(caster);
    }

    if (node.contains("particles") && node.at("particles").is_object()) {
        ParticleEmitterComponent emitter;
        const json& value = node.at("particles");
        if (value.contains("spawnRate") && value.at("spawnRate").is_number()) {
            emitter.spawnRate = value.at("spawnRate").get<float>();
        }
        if (value.contains("lifetime") && value.at("lifetime").is_number()) {
            emitter.lifetime = value.at("lifetime").get<float>();
        }
        if (value.contains("velocity") && value.at("velocity").is_array()) {
            ReadVec3(value.at("velocity"), emitter.velocity, 0.0f);
        }
        if (value.contains("velocityVariance") && value.at("velocityVariance").is_array()) {
            ReadVec3(value.at("velocityVariance"), emitter.velocityVariance, 0.0f);
        }
        if (value.contains("gravityScale") && value.at("gravityScale").is_number()) {
            emitter.gravityScale = value.at("gravityScale").get<float>();
        }
        if (value.contains("colorStart")) {
            ReadVec4(value.at("colorStart"), emitter.colorStart);
        }
        if (value.contains("colorEnd")) {
            ReadVec4(value.at("colorEnd"), emitter.colorEnd);
        }
        if (value.contains("sizeStart") && value.at("sizeStart").is_number()) {
            emitter.sizeStart = value.at("sizeStart").get<float>();
        }
        if (value.contains("sizeEnd") && value.at("sizeEnd").is_number()) {
            emitter.sizeEnd = value.at("sizeEnd").get<float>();
        }
        if (value.contains("maxParticles") && value.at("maxParticles").is_number_integer()) {
            emitter.maxParticles = value.at("maxParticles").get<int>();
        }
        if (value.contains("looping") && value.at("looping").is_boolean()) {
            emitter.looping = value.at("looping").get<bool>();
        }
        if (value.contains("duration") && value.at("duration").is_number()) {
            emitter.duration = value.at("duration").get<float>();
        }
        if (value.contains("playOnStart") && value.at("playOnStart").is_boolean()) {
            emitter.playOnStart = value.at("playOnStart").get<bool>();
        }
        emitter.shape = ParticleShapeFromName(ReadString(value, "shape"));
        if (value.contains("shapeRadius") && value.at("shapeRadius").is_number()) {
            emitter.shapeRadius = value.at("shapeRadius").get<float>();
        }
        if (value.contains("shapeEdge") && value.at("shapeEdge").is_boolean()) {
            emitter.shapeEdge = value.at("shapeEdge").get<bool>();
        }
        if (value.contains("shapeAngle") && value.at("shapeAngle").is_number()) {
            emitter.shapeAngleDegrees = value.at("shapeAngle").get<float>();
        }
        if (value.contains("shapeSize")) {
            ReadVec3(value.at("shapeSize"), emitter.shapeSize, emitter.shapeSize.z);
        }
        if (value.contains("rotation") && value.at("rotation").is_number()) {
            emitter.rotationDegrees = value.at("rotation").get<float>();
        }
        if (value.contains("rotationVariance") && value.at("rotationVariance").is_number()) {
            emitter.rotationVarianceDegrees = value.at("rotationVariance").get<float>();
        }
        if (value.contains("angularVelocity") && value.at("angularVelocity").is_number()) {
            emitter.angularVelocityDegrees = value.at("angularVelocity").get<float>();
        }
        if (value.contains("angularVelocityVariance") && value.at("angularVelocityVariance").is_number()) {
            emitter.angularVelocityVarianceDegrees = value.at("angularVelocityVariance").get<float>();
        }
        if (value.contains("drag") && value.at("drag").is_number()) {
            emitter.drag = value.at("drag").get<float>();
        }
        if (value.contains("localSpace") && value.at("localSpace").is_boolean()) {
            emitter.localSpace = value.at("localSpace").get<bool>();
        }
        if (value.contains("sheetFps") && value.at("sheetFps").is_number()) {
            emitter.sheetFps = value.at("sheetFps").get<float>();
        }
        emitter.renderMode = ParticleRenderModeFromName(ReadString(value, "renderMode"));
        if (!MeshPrimitiveFromName(ReadString(value, "meshPrimitive"), emitter.meshPrimitive)) {
            emitter.meshPrimitive = MeshPrimitive::Cube;
        }
        emitter.meshPath = ReadString(value, "mesh");
        if (!emitter.meshPath.empty() && assets.meshFromId) {
            emitter.mesh = assets.meshFromId(emitter.meshPath);
        }
        emitter.spritePath = ReadString(value, "sprite");
        if (value.contains("frame") && value.at("frame").is_number_integer()) {
            emitter.frame = value.at("frame").get<int>();
        }
        emitter.sortingLayer = ReadString(value, "sortingLayer");
        if (emitter.sortingLayer.empty()) {
            emitter.sortingLayer = "Default";
        }
        if (value.contains("order") && value.at("order").is_number_integer()) {
            emitter.orderInLayer = value.at("order").get<int>();
        }
        ReadBlend(value, emitter.blend);
        if (!emitter.spritePath.empty()) {
            emitter.asset = ResolveSprite(assets, emitter.spritePath, entity.name);
        }
        emitter.maxParticles = std::clamp(emitter.maxParticles, 1, 4096);
        entity.particles = std::move(emitter);
    }

    if (node.contains("mesh") && node.at("mesh").is_object()) {
        MeshComponent mesh;
        const json& value = node.at("mesh");
        const std::string primitive = ReadString(value, "primitive");
        if (!MeshPrimitiveFromName(primitive, mesh.primitive)) {
            mesh.primitive = MeshPrimitive::Cube;
        }
        mesh.meshPath = ReadString(value, "mesh");
        if (!mesh.meshPath.empty() && assets.meshFromId) {
            mesh.mesh = assets.meshFromId(mesh.meshPath);
            if (mesh.mesh.IsNull()) {
                Warn("Entity '{}' is missing mesh '{}'", entity.name, mesh.meshPath);
            }
        }
        entity.mesh = std::move(mesh);
    }

    if (node.contains("material") && node.at("material").is_object()) {
        MaterialComponent material;
        const json& value = node.at("material");
        if (value.contains("albedo")) {
            ReadVec4(value.at("albedo"), material.albedo);
        }
        if (value.contains("metallic") && value.at("metallic").is_number()) {
            material.metallic = value.at("metallic").get<float>();
        }
        if (value.contains("roughness") && value.at("roughness").is_number()) {
            material.roughness = value.at("roughness").get<float>();
        }
        if (value.contains("emissive")) {
            ReadVec3(value.at("emissive"), material.emissive, 0.0f);
        }
        material.shaderVertex = ReadString(value, "shaderVertex");
        material.shaderFragment = ReadString(value, "shaderFragment");
        ReadBlend(value, material.blend);
        ReadUniforms(value, assets, entity.name, material.uniforms);
        const auto readTexture = [&](const char* key, std::string& path, TextureHandle& handle) {
            path = ReadString(value, key);
            if (!path.empty() && assets.textureFromId) {
                handle = assets.textureFromId(path);
                if (handle.IsNull()) {
                    Warn("Entity '{}' is missing texture '{}'", entity.name, path);
                }
            }
        };
        readTexture("albedoTexture", material.albedoPath, material.albedoTexture);
        readTexture("normalTexture", material.normalPath, material.normalTexture);
        readTexture("metallicRoughnessTexture", material.metallicRoughnessPath, material.metallicRoughnessTexture);
        readTexture("aoTexture", material.aoPath, material.aoTexture);
        readTexture("emissiveTexture", material.emissivePath, material.emissiveTexture);
        if (!material.shaderVertex.empty() && !material.shaderFragment.empty() && assets.shaderFromPaths) {
            material.shader = assets.shaderFromPaths(material.shaderVertex, material.shaderFragment);
            if (material.shader.IsNull()) {
                Warn(
                    "Entity '{}' is missing shader '{}' / '{}'",
                    entity.name,
                    material.shaderVertex,
                    material.shaderFragment);
            }
        }
        entity.material = std::move(material);
    }

    if (node.contains("light3d") && node.at("light3d").is_object()) {
        Light3DComponent light;
        const json& value = node.at("light3d");
        const std::string typeName = ReadString(value, "type");
        if (typeName == "point") {
            light.type = Light3DType::Point;
        } else if (typeName == "spot") {
            light.type = Light3DType::Spot;
        } else {
            light.type = Light3DType::Directional;
        }
        if (value.contains("color")) {
            ReadVec3(value.at("color"), light.color, 1.0f);
        }
        if (value.contains("intensity") && value.at("intensity").is_number()) {
            light.intensity = value.at("intensity").get<float>();
        }
        if (value.contains("range") && value.at("range").is_number()) {
            light.range = value.at("range").get<float>();
        }
        if (value.contains("innerAngleDegrees") && value.at("innerAngleDegrees").is_number()) {
            light.innerAngleDegrees = value.at("innerAngleDegrees").get<float>();
        }
        if (value.contains("outerAngleDegrees") && value.at("outerAngleDegrees").is_number()) {
            light.outerAngleDegrees = value.at("outerAngleDegrees").get<float>();
        }
        if (value.contains("castShadows") && value.at("castShadows").is_boolean()) {
            light.castShadows = value.at("castShadows").get<bool>();
        }
        entity.light3D = light;
    }

    if (node.contains("skybox") && node.at("skybox").is_object()) {
        SkyboxComponent sky;
        const json& value = node.at("skybox");
        sky.mode = ReadString(value, "mode") == "hdri" ? SkyboxMode::Hdri : SkyboxMode::Procedural;
        if (value.contains("zenith")) {
            ReadVec3(value.at("zenith"), sky.zenith, 0.0f);
        }
        if (value.contains("horizon")) {
            ReadVec3(value.at("horizon"), sky.horizon, 0.0f);
        }
        if (value.contains("ground")) {
            ReadVec3(value.at("ground"), sky.ground, 0.0f);
        }
        if (value.contains("sunSize") && value.at("sunSize").is_number()) {
            sky.sunSize = value.at("sunSize").get<float>();
        }
        if (value.contains("exposure") && value.at("exposure").is_number()) {
            sky.exposure = value.at("exposure").get<float>();
        }
        if (value.contains("ibl") && value.at("ibl").is_boolean()) {
            sky.ibl = value.at("ibl").get<bool>();
        }
        sky.hdriPath = ReadString(value, "hdri");
        if (!sky.hdriPath.empty() && assets.pathFromId) {
            sky.resolvedHdri = assets.pathFromId(sky.hdriPath);
        }
        entity.skybox = std::move(sky);
    }

    if (node.contains("audioSource") && node.at("audioSource").is_object()) {
        AudioSourceComponent source;
        const json& value = node.at("audioSource");
        source.soundPath = ReadString(value, "sound");
        const std::string busName = ReadString(value, "bus");
        if (busName == "master") {
            source.bus = AudioBus::Master;
        } else if (busName == "music") {
            source.bus = AudioBus::Music;
        } else {
            source.bus = AudioBus::Sfx;
        }
        if (value.contains("volume") && value.at("volume").is_number()) {
            source.volume = value.at("volume").get<float>();
        }
        if (value.contains("pitch") && value.at("pitch").is_number()) {
            source.pitch = value.at("pitch").get<float>();
        }
        if (value.contains("loop") && value.at("loop").is_boolean()) {
            source.loop = value.at("loop").get<bool>();
        }
        if (value.contains("playOnStart") && value.at("playOnStart").is_boolean()) {
            source.playOnStart = value.at("playOnStart").get<bool>();
        }
        if (value.contains("spatial") && value.at("spatial").is_boolean()) {
            source.spatial = value.at("spatial").get<bool>();
        }
        const std::string rolloffName = ReadString(value, "rolloffModel");
        if (rolloffName == "linear") {
            source.rolloffModel = AudioRolloff::Linear;
        } else if (rolloffName == "exponential") {
            source.rolloffModel = AudioRolloff::Exponential;
        } else {
            source.rolloffModel = AudioRolloff::Inverse;
        }
        if (value.contains("minDistance") && value.at("minDistance").is_number()) {
            source.minDistance = value.at("minDistance").get<float>();
        }
        if (value.contains("maxDistance") && value.at("maxDistance").is_number()) {
            source.maxDistance = value.at("maxDistance").get<float>();
        }
        if (value.contains("rolloff") && value.at("rolloff").is_number()) {
            source.rolloff = value.at("rolloff").get<float>();
        }
        if (!source.soundPath.empty() && assets.soundFromId) {
            source.sound = assets.soundFromId(source.soundPath);
            if (source.sound.IsNull()) {
                Warn("Entity '{}' is missing sound '{}'", entity.name, source.soundPath);
            }
        }
        entity.audioSource = std::move(source);
    }

    ReadScripts(node, entity);
    return true;
}

bool SaveScene(
    const Scene& scene,
    const std::filesystem::path& path,
    const SceneAssetLookup& assets,
    const glm::vec4& clearColor) {
    std::error_code error;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            Error("Could not create {}: {}", path.parent_path().generic_string(), error.message());
            return false;
        }
    }

    json entities = json::array();
    for (const Entity& entity : scene.Entities()) {
        entities.push_back(WriteEntity(entity, assets));
    }

    json layers = json::array();
    for (const SortingLayer& layer : scene.Layers()) {
        json node;
        node["name"] = layer.name;
        node["ySort"] = layer.ySort;
        layers.push_back(std::move(node));
    }

    json doc;
    doc["version"] = kVersion;
    doc["nextId"] = scene.NextId();
    doc["clearColor"] = WriteVec4(clearColor);
    json physics2d;
    physics2d["gravity"] = WriteVec2(scene.Physics2D().gravity);
    physics2d["fixedDeltaTime"] = scene.Physics2D().fixedDeltaTime;
    doc["physics2d"] = std::move(physics2d);
    json physics3d;
    physics3d["gravity"] = WriteVec3(scene.Physics3D().gravity);
    physics3d["fixedDeltaTime"] = scene.Physics3D().fixedDeltaTime;
    doc["physics3d"] = std::move(physics3d);
    json lighting2d;
    lighting2d["enabled"] = scene.Lighting2D().enabled;
    lighting2d["ambientColor"] = WriteVec3(scene.Lighting2D().ambientColor);
    lighting2d["ambientIntensity"] = scene.Lighting2D().ambientIntensity;
    lighting2d["enableShadows"] = scene.Lighting2D().enableShadows;
    doc["lighting2d"] = std::move(lighting2d);
    const PostProcessSettings& post = scene.PostProcess();
    json postProcess;
    postProcess["bloom"] = post.bloom;
    postProcess["bloomThreshold"] = post.bloomThreshold;
    postProcess["bloomKnee"] = post.bloomKnee;
    postProcess["bloomIntensity"] = post.bloomIntensity;
    postProcess["bloomRadius"] = post.bloomRadius;
    postProcess["aces"] = post.aces;
    postProcess["exposure"] = post.exposure;
    postProcess["contrast"] = post.contrast;
    postProcess["saturation"] = post.saturation;
    if (!post.lutPath.empty()) {
        postProcess["lut"] = post.lutPath;
    }
    postProcess["vignetteIntensity"] = post.vignetteIntensity;
    postProcess["vignetteSmoothness"] = post.vignetteSmoothness;
    postProcess["fxaa"] = post.fxaa;
    postProcess["pixelScale"] = post.pixelScale;
    postProcess["transitionColor"] = WriteVec3(post.transitionColor);
    postProcess["wipeDirection"] = WriteVec2(post.wipeDirection);
    postProcess["wipeSoftness"] = post.wipeSoftness;
    doc["postProcess"] = std::move(postProcess);
    doc["layers"] = std::move(layers);
    doc["entities"] = std::move(entities);

    std::ofstream out(path, std::ios::binary);
    if (!out) {
        Error("Could not write scene {}", path.generic_string());
        return false;
    }
    out << doc.dump(2) << '\n';
    if (!out) {
        Error("Could not write scene {}", path.generic_string());
        return false;
    }
    return true;
}

bool LoadScene(Scene& scene, const std::filesystem::path& path, const SceneAssetLookup& assets, glm::vec4& clearColor) {
    std::ifstream in(path);
    if (!in) {
        Error("Could not open scene {}", path.generic_string());
        return false;
    }

    json doc;
    try {
        doc = json::parse(in);
    } catch (const json::exception& ex) {
        Error("Could not parse scene {}: {}", path.generic_string(), ex.what());
        return false;
    }

    if (!doc.is_object()) {
        Error("Scene file {} is not a JSON object", path.generic_string());
        return false;
    }
    int version = 0;
    if (!doc.contains("version") || !ReadInt(doc.at("version"), version) || version < 1 || version > kVersion) {
        Error("Scene file {} uses an unsupported version", path.generic_string());
        return false;
    }
    if (!doc.contains("entities") || !doc.at("entities").is_array()) {
        Error("Scene file {} has no entity list", path.generic_string());
        return false;
    }

    try {
        std::vector<Entity> entities;
        std::unordered_set<EntityId> seen;
        for (const json& node : doc.at("entities")) {
            Entity entity;
            if (!ReadEntity(node, assets, version, entity)) {
                continue;
            }
            if (!seen.insert(entity.id).second) {
                Warn("Skipping duplicate entity id {}", entity.id);
                continue;
            }
            entities.push_back(std::move(entity));
        }

        for (Entity& entity : entities) {
            if (entity.parent != kNullEntity && !seen.contains(entity.parent)) {
                Warn("Entity '{}' referred to a missing parent and is now a root", entity.name);
                entity.parent = kNullEntity;
            }
        }

        EntityId nextId = 1;
        if (doc.contains("nextId")) {
            EntityId parsed = 1;
            if (ReadId(doc.at("nextId"), parsed)) {
                nextId = parsed;
            }
        }

        if (doc.contains("clearColor")) {
            glm::vec4 loaded = clearColor;
            if (ReadVec4(doc.at("clearColor"), loaded)) {
                clearColor = loaded;
            }
        }

        std::vector<SortingLayer> layers;
        const auto known = [&layers](const std::string& name) {
            return std::find_if(layers.begin(), layers.end(), [&](const SortingLayer& layer) {
                       return layer.name == name;
                   }) != layers.end();
        };
        if (doc.contains("layers") && doc.at("layers").is_array()) {
            for (const json& layer : doc.at("layers")) {
                SortingLayer parsed;
                if (layer.is_string()) {
                    parsed.name = layer.get<std::string>();
                } else if (layer.is_object()) {
                    parsed.name = ReadString(layer, "name");
                    if (layer.contains("ySort") && layer.at("ySort").is_boolean()) {
                        parsed.ySort = layer.at("ySort").get<bool>();
                    }
                }
                if (!parsed.name.empty() && !known(parsed.name)) {
                    layers.push_back(std::move(parsed));
                }
            }
        }
        if (layers.empty()) {
            layers.push_back(SortingLayer{"Default"});
        }
        for (const Entity& entity : entities) {
            const auto note = [&layers, &known](const std::string& name) {
                if (!name.empty() && !known(name)) {
                    layers.push_back(SortingLayer{name, false});
                }
            };
            if (entity.sprite) {
                note(entity.sprite->sortingLayer);
            }
            if (entity.shape) {
                note(entity.shape->sortingLayer);
            }
            if (entity.tilemap) {
                note(entity.tilemap->sortingLayer);
            }
            if (entity.particles) {
                note(entity.particles->sortingLayer);
            }
        }

        scene.Reset(std::move(entities), nextId);
        scene.SetLayers(std::move(layers));
        Physics2DSettings physics2d;
        if (doc.contains("physics2d") && doc.at("physics2d").is_object()) {
            const json& p = doc.at("physics2d");
            if (p.contains("gravity")) {
                ReadVec2(p.at("gravity"), physics2d.gravity);
            }
            if (p.contains("fixedDeltaTime") && p.at("fixedDeltaTime").is_number()) {
                physics2d.fixedDeltaTime = p.at("fixedDeltaTime").get<float>();
            }
        }
        scene.SetPhysics2D(physics2d);
        Physics3DSettings physics3d;
        if (doc.contains("physics3d") && doc.at("physics3d").is_object()) {
            const json& p = doc.at("physics3d");
            if (p.contains("gravity")) {
                ReadVec3(p.at("gravity"), physics3d.gravity, physics3d.gravity.z);
            }
            if (p.contains("fixedDeltaTime") && p.at("fixedDeltaTime").is_number()) {
                physics3d.fixedDeltaTime = p.at("fixedDeltaTime").get<float>();
            }
        }
        scene.SetPhysics3D(physics3d);
        Lighting2DSettings lighting2d;
        if (doc.contains("lighting2d") && doc.at("lighting2d").is_object()) {
            const json& l = doc.at("lighting2d");
            if (l.contains("enabled") && l.at("enabled").is_boolean()) {
                lighting2d.enabled = l.at("enabled").get<bool>();
            }
            if (l.contains("ambientColor")) {
                ReadVec3(l.at("ambientColor"), lighting2d.ambientColor, 0.2f);
            }
            if (l.contains("ambientIntensity") && l.at("ambientIntensity").is_number()) {
                lighting2d.ambientIntensity = l.at("ambientIntensity").get<float>();
            }
            if (l.contains("enableShadows") && l.at("enableShadows").is_boolean()) {
                lighting2d.enableShadows = l.at("enableShadows").get<bool>();
            }
        }
        scene.SetLighting2D(lighting2d);
        PostProcessSettings post;
        if (doc.contains("postProcess") && doc.at("postProcess").is_object()) {
            const json& node = doc.at("postProcess");
            if (node.contains("bloom") && node.at("bloom").is_boolean()) {
                post.bloom = node.at("bloom").get<bool>();
            }
            if (node.contains("bloomThreshold") && node.at("bloomThreshold").is_number()) {
                post.bloomThreshold = node.at("bloomThreshold").get<float>();
            }
            if (node.contains("bloomKnee") && node.at("bloomKnee").is_number()) {
                post.bloomKnee = node.at("bloomKnee").get<float>();
            }
            if (node.contains("bloomIntensity") && node.at("bloomIntensity").is_number()) {
                post.bloomIntensity = node.at("bloomIntensity").get<float>();
            }
            if (node.contains("bloomRadius") && node.at("bloomRadius").is_number()) {
                post.bloomRadius = node.at("bloomRadius").get<float>();
            }
            if (node.contains("aces") && node.at("aces").is_boolean()) {
                post.aces = node.at("aces").get<bool>();
            }
            if (node.contains("exposure") && node.at("exposure").is_number()) {
                post.exposure = node.at("exposure").get<float>();
            }
            if (node.contains("contrast") && node.at("contrast").is_number()) {
                post.contrast = node.at("contrast").get<float>();
            }
            if (node.contains("saturation") && node.at("saturation").is_number()) {
                post.saturation = node.at("saturation").get<float>();
            }
            post.lutPath = ReadString(node, "lut");
            if (!post.lutPath.empty() && assets.textureFromId) {
                post.lut = assets.textureFromId(post.lutPath);
            }
            if (node.contains("vignetteIntensity") && node.at("vignetteIntensity").is_number()) {
                post.vignetteIntensity = node.at("vignetteIntensity").get<float>();
            }
            if (node.contains("vignetteSmoothness") && node.at("vignetteSmoothness").is_number()) {
                post.vignetteSmoothness = node.at("vignetteSmoothness").get<float>();
            }
            if (node.contains("fxaa") && node.at("fxaa").is_boolean()) {
                post.fxaa = node.at("fxaa").get<bool>();
            }
            if (node.contains("pixelScale") && node.at("pixelScale").is_number()) {
                post.pixelScale = node.at("pixelScale").get<int>();
            }
            if (node.contains("transitionColor")) {
                ReadVec3(node.at("transitionColor"), post.transitionColor, 0.0f);
            }
            if (node.contains("wipeDirection")) {
                ReadVec2(node.at("wipeDirection"), post.wipeDirection);
            }
            if (node.contains("wipeSoftness") && node.at("wipeSoftness").is_number()) {
                post.wipeSoftness = node.at("wipeSoftness").get<float>();
            }
        }
        scene.SetPostProcess(std::move(post));
        scene.ClearScreenTransition();
        return true;
    } catch (const json::exception& ex) {
        Error("Could not read scene {}: {}", path.generic_string(), ex.what());
        return false;
    }
}

}  // namespace hyko

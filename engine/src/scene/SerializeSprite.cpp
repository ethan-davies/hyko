#include "hyko/SceneSerializer.h"

#include "scene/SceneJson.h"
#include "scene/SerializeDetail.h"

#include "hyko/Behavior.h"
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

namespace {
const char* StateKindName(AnimatorStateKind kind) {
    switch (kind) {
    case AnimatorStateKind::BlendTree1D:
        return "blendTree1D";
    case AnimatorStateKind::BlendTree2D:
        return "blendTree2D";
    case AnimatorStateKind::Clip:
    default:
        return "clip";
    }
}

AnimatorStateKind ReadStateKind(const json& value) {
    const std::string name = value.is_string() ? value.get<std::string>() : std::string();
    if (name == "blendTree1D") {
        return AnimatorStateKind::BlendTree1D;
    }
    if (name == "blendTree2D") {
        return AnimatorStateKind::BlendTree2D;
    }
    return AnimatorStateKind::Clip;
}

const char* LayerBlendName(AnimatorLayerBlend blend) {
    return blend == AnimatorLayerBlend::Additive ? "additive" : "override";
}

AnimatorLayerBlend ReadLayerBlend(const json& value) {
    const std::string name = value.is_string() ? value.get<std::string>() : std::string();
    return name == "additive" ? AnimatorLayerBlend::Additive : AnimatorLayerBlend::Override;
}

json WriteAnimatorState(const AnimatorState& state) {
    json item;
    item["name"] = state.name;
    if (state.kind != AnimatorStateKind::Clip) {
        item["kind"] = StateKindName(state.kind);
    }
    item["clip"] = state.clip;
    if (!state.blendParameter.empty()) {
        item["blendParameter"] = state.blendParameter;
    }
    if (!state.blendParameterY.empty()) {
        item["blendParameterY"] = state.blendParameterY;
    }
    if (!state.motions.empty()) {
        json motions = json::array();
        for (const BlendTreeMotion& motion : state.motions) {
            json entry;
            entry["clip"] = motion.clip;
            entry["threshold"] = motion.threshold;
            entry["x"] = motion.positionX;
            entry["y"] = motion.positionY;
            motions.push_back(std::move(entry));
        }
        item["motions"] = std::move(motions);
    }
    item["loop"] = state.loop;
    item["speed"] = state.speed;
    json transitions = json::array();
    for (const AnimatorTransition& transition : state.transitions) {
        json edge;
        edge["to"] = transition.to;
        edge["blendDuration"] = transition.blendDuration;
        if (transition.hasExitTime) {
            edge["hasExitTime"] = true;
            if (std::abs(transition.exitTime - 1.0f) > 1.0e-5f) {
                edge["exitTime"] = transition.exitTime;
            }
        }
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
    if (!state.events.empty()) {
        json events = json::array();
        for (const AnimationEvent& event : state.events) {
            json marker;
            marker["name"] = event.name;
            marker["time"] = event.time;
            events.push_back(std::move(marker));
        }
        item["events"] = std::move(events);
    }
    if (state.graphPlaced) {
        item["x"] = state.graphX;
        item["y"] = state.graphY;
    }
    return item;
}

AnimatorState ReadAnimatorState(const json& item) {
    AnimatorState state;
    state.name = ReadString(item, "name");
    state.clip = ReadString(item, "clip");
    if (item.contains("kind")) {
        state.kind = ReadStateKind(item.at("kind"));
    }
    state.blendParameter = ReadString(item, "blendParameter");
    state.blendParameterY = ReadString(item, "blendParameterY");
    if (item.contains("loop") && item.at("loop").is_boolean()) {
        state.loop = item.at("loop").get<bool>();
    }
    if (item.contains("speed") && item.at("speed").is_number()) {
        state.speed = item.at("speed").get<float>();
    }
    if (item.contains("motions") && item.at("motions").is_array()) {
        for (const json& entry : item.at("motions")) {
            if (!entry.is_object()) {
                continue;
            }
            BlendTreeMotion motion;
            motion.clip = ReadString(entry, "clip");
            if (entry.contains("threshold") && entry.at("threshold").is_number()) {
                motion.threshold = entry.at("threshold").get<float>();
            }
            if (entry.contains("x") && entry.at("x").is_number()) {
                motion.positionX = entry.at("x").get<float>();
            }
            if (entry.contains("y") && entry.at("y").is_number()) {
                motion.positionY = entry.at("y").get<float>();
            }
            state.motions.push_back(std::move(motion));
        }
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
            if (edge.contains("hasExitTime") && edge.at("hasExitTime").is_boolean()) {
                transition.hasExitTime = edge.at("hasExitTime").get<bool>();
            }
            if (edge.contains("exitTime") && edge.at("exitTime").is_number()) {
                transition.exitTime = edge.at("exitTime").get<float>();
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
    if (item.contains("events") && item.at("events").is_array()) {
        for (const json& marker : item.at("events")) {
            if (!marker.is_object()) {
                continue;
            }
            AnimationEvent event;
            event.name = ReadString(marker, "name");
            if (marker.contains("time") && marker.at("time").is_number()) {
                event.time = marker.at("time").get<float>();
            }
            state.events.push_back(std::move(event));
        }
    }
    if (item.contains("x") || item.contains("y")) {
        state.graphPlaced = true;
        if (item.contains("x") && item.at("x").is_number()) {
            state.graphX = item.at("x").get<float>();
        }
        if (item.contains("y") && item.at("y").is_number()) {
            state.graphY = item.at("y").get<float>();
        }
    }
    return state;
}
}  // namespace

json WriteAnimator(const AnimatorComponent& animator) {
    json node;
    node["entry"] = animator.entry;
    if (animator.applyRootMotion) {
        node["applyRootMotion"] = true;
    }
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
        states.push_back(WriteAnimatorState(state));
    }
    node["states"] = std::move(states);
    if (!animator.layers.empty()) {
        json layers = json::array();
        for (const AnimatorLayer& layer : animator.layers) {
            json item;
            item["name"] = layer.name;
            item["weight"] = layer.weight;
            item["blend"] = LayerBlendName(layer.blend);
            item["entry"] = layer.entry;
            if (!layer.mask.joints.empty()) {
                item["mask"] = layer.mask.joints;
            }
            json layerStates = json::array();
            for (const AnimatorState& state : layer.states) {
                layerStates.push_back(WriteAnimatorState(state));
            }
            item["states"] = std::move(layerStates);
            layers.push_back(std::move(item));
        }
        node["layers"] = std::move(layers);
    }
    return node;
}

AnimatorComponent ReadAnimator(const json& node) {
    AnimatorComponent animator;
    animator.entry = ReadString(node, "entry");
    if (node.contains("applyRootMotion") && node.at("applyRootMotion").is_boolean()) {
        animator.applyRootMotion = node.at("applyRootMotion").get<bool>();
    }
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
            AnimatorState state = ReadAnimatorState(item);
            if (state.name.empty()) {
                continue;
            }
            animator.states.push_back(std::move(state));
        }
    }
    if (node.contains("layers") && node.at("layers").is_array()) {
        for (const json& item : node.at("layers")) {
            if (!item.is_object()) {
                continue;
            }
            AnimatorLayer layer;
            layer.name = ReadString(item, "name");
            layer.entry = ReadString(item, "entry");
            if (item.contains("weight") && item.at("weight").is_number()) {
                layer.weight = item.at("weight").get<float>();
            }
            if (item.contains("blend")) {
                layer.blend = ReadLayerBlend(item.at("blend"));
            }
            if (item.contains("mask") && item.at("mask").is_array()) {
                for (const json& joint : item.at("mask")) {
                    if (joint.is_string()) {
                        layer.mask.joints.push_back(joint.get<std::string>());
                    }
                }
            }
            if (item.contains("states") && item.at("states").is_array()) {
                for (const json& stateNode : item.at("states")) {
                    if (!stateNode.is_object()) {
                        continue;
                    }
                    AnimatorState state = ReadAnimatorState(stateNode);
                    if (state.name.empty()) {
                        continue;
                    }
                    layer.states.push_back(std::move(state));
                }
            }
            animator.layers.push_back(std::move(layer));
        }
    }
    return animator;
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
    case ScriptFieldType::Vec3:
        return "vec3";
    case ScriptFieldType::Color:
        return "color";
    case ScriptFieldType::Asset:
        return "asset";
    case ScriptFieldType::Enum:
        return "enum";
    case ScriptFieldType::Vector:
        return "vector";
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
    if (name == "vec3") {
        out = ScriptFieldType::Vec3;
        return true;
    }
    if (name == "color") {
        out = ScriptFieldType::Color;
        return true;
    }
    if (name == "asset") {
        out = ScriptFieldType::Asset;
        return true;
    }
    if (name == "enum") {
        out = ScriptFieldType::Enum;
        return true;
    }
    if (name == "vector") {
        out = ScriptFieldType::Vector;
        return true;
    }
    return false;
}

const char* AssetKindName(int kind) {
    switch (static_cast<AssetKind>(kind)) {
    case AssetKind::Sprite:
        return "sprite";
    case AssetKind::Mesh:
        return "mesh";
    case AssetKind::Material:
        return "material";
    case AssetKind::Prefab:
        return "prefab";
    case AssetKind::Sound:
        return "sound";
    case AssetKind::Scene:
        return "scene";
    case AssetKind::DataAsset:
        return "data_asset";
    }
    return "sprite";
}

bool AssetKindFromName(const std::string& name, int& out) {
    if (name == "sprite") {
        out = static_cast<int>(AssetKind::Sprite);
        return true;
    }
    if (name == "mesh") {
        out = static_cast<int>(AssetKind::Mesh);
        return true;
    }
    if (name == "material") {
        out = static_cast<int>(AssetKind::Material);
        return true;
    }
    if (name == "prefab") {
        out = static_cast<int>(AssetKind::Prefab);
        return true;
    }
    if (name == "sound") {
        out = static_cast<int>(AssetKind::Sound);
        return true;
    }
    if (name == "scene") {
        out = static_cast<int>(AssetKind::Scene);
        return true;
    }
    return false;
}

json WriteFieldValue(const ScriptField& field) {
    switch (field.type) {
    case ScriptFieldType::Bool:
        return field.boolean;
    case ScriptFieldType::Int:
    case ScriptFieldType::Enum:
        return field.integer;
    case ScriptFieldType::Float:
        return field.number;
    case ScriptFieldType::Vec2:
        return WriteVec2(field.vec);
    case ScriptFieldType::Vec3:
        return WriteVec3(field.vec3);
    case ScriptFieldType::Color:
        return WriteVec4(field.color);
    case ScriptFieldType::String:
        return field.text;
    case ScriptFieldType::Entity:
        return field.entity;
    case ScriptFieldType::Asset:
        return json{{"kind", AssetKindName(field.assetKind)}, {"path", field.text}};
    case ScriptFieldType::Vector: {
        json values = json::array();
        for (const ScriptField& element : field.elements) {
            values.push_back(WriteFieldValue(element));
        }
        return values;
    }
    }
    return json();
}

void ReadFieldValue(const json& value, ScriptField& field) {
    switch (field.type) {
    case ScriptFieldType::Bool:
        if (value.is_boolean()) {
            field.boolean = value.get<bool>();
        }
        break;
    case ScriptFieldType::Int:
    case ScriptFieldType::Enum:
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
    case ScriptFieldType::Vec3:
        ReadVec3(value, field.vec3, 0.0f);
        break;
    case ScriptFieldType::Color:
        ReadVec4(value, field.color);
        break;
    case ScriptFieldType::String:
        if (value.is_string()) {
            field.text = value.get<std::string>();
        }
        break;
    case ScriptFieldType::Entity:
        ReadId(value, field.entity);
        break;
    case ScriptFieldType::Asset:
        if (value.is_object()) {
            AssetKindFromName(ReadString(value, "kind"), field.assetKind);
            field.text = ReadString(value, "path");
        }
        break;
    case ScriptFieldType::Vector:
        field.elements.clear();
        if (!value.is_array()) {
            break;
        }
        for (const json& elementValue : value) {
            ScriptField element;
            element.type = static_cast<ScriptFieldType>(field.elementType);
            ReadFieldValue(elementValue, element);
            field.elements.push_back(std::move(element));
        }
        break;
    }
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
            if (field.type == ScriptFieldType::Asset) {
                item["kind"] = AssetKindName(field.assetKind);
            }
            if (field.type == ScriptFieldType::Vector) {
                item["element"] = ScriptTypeName(static_cast<ScriptFieldType>(field.elementType));
            }
            item["value"] = WriteFieldValue(field);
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
                if (field.type == ScriptFieldType::Asset) {
                    AssetKindFromName(ReadString(fieldNode, "kind"), field.assetKind);
                }
                if (field.type == ScriptFieldType::Vector) {
                    ScriptFieldType elementType = ScriptFieldType::Float;
                    if (!ScriptTypeFromName(ReadString(fieldNode, "element"), elementType)) {
                        Warn("Script '{}' on '{}' has unknown vector element '{}'", script.behavior, entity.name, ReadString(fieldNode, "element"));
                        continue;
                    }
                    field.elementType = static_cast<int>(elementType);
                }
                const json value = fieldNode.contains("value") ? fieldNode.at("value") : json();
                ReadFieldValue(value, field);
                script.fields.push_back(std::move(field));
            }
        }
        entity.scripts.push_back(std::move(script));
    }
}

void WriteSpriteEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)node;
    (void)entity;
    (void)assets;
    if (entity.sprite) {
        json sprite;
        sprite["tint"] = WriteVec4(entity.sprite->tint);
        if (entity.sprite->shape != ShapeKind::Square) {
            const char* shapeKind = "square";
            switch (entity.sprite->shape) {
            case ShapeKind::Square: shapeKind = "square"; break;
            case ShapeKind::Circle: shapeKind = "circle"; break;
            case ShapeKind::Triangle: shapeKind = "triangle"; break;
            case ShapeKind::Diamond: shapeKind = "diamond"; break;
            case ShapeKind::Hexagon: shapeKind = "hexagon"; break;
            case ShapeKind::Star: shapeKind = "star"; break;
            }
            sprite["shape"] = shapeKind;
        }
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

    if (entity.animator) {
        node["animator"] = WriteAnimator(*entity.animator);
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
}


void ReadSpriteEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)node;
    (void)assets;
    (void)version;
    (void)entity;
    const auto parseShapeKind = [](const std::string& kind) -> ShapeKind {
        if (kind == "circle") {
            return ShapeKind::Circle;
        }
        if (kind == "triangle") {
            return ShapeKind::Triangle;
        }
        if (kind == "diamond") {
            return ShapeKind::Diamond;
        }
        if (kind == "hexagon") {
            return ShapeKind::Hexagon;
        }
        if (kind == "star") {
            return ShapeKind::Star;
        }
        return ShapeKind::Square;
    };

    if (node.contains("sprite") && node.at("sprite").is_object()) {
        SpriteComponent sprite;
        const json& value = node.at("sprite");
        if (value.contains("tint")) {
            ReadVec4(value.at("tint"), sprite.tint);
        }
        const std::string shapeKind = ReadString(value, "shape");
        if (!shapeKind.empty()) {
            sprite.shape = parseShapeKind(shapeKind);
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
        const json& value = node.at("shape");
        const ShapeKind kind = parseShapeKind(ReadString(value, "kind"));
        glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
        if (value.contains("color")) {
            ReadVec4(value.at("color"), color);
        }
        const std::string layer = ReadString(value, "sortingLayer");
        int order = 0;
        if (value.contains("order")) {
            ReadInt(value.at("order"), order);
        }
        BlendMode blend = BlendMode::Alpha;
        ReadBlend(value, blend);
        ShaderBinding shader;
        ReadShaderBinding(value, assets, entity.name, shader);

        if (!entity.sprite) {
            SpriteComponent migrated;
            migrated.shape = kind;
            migrated.tint = color;
            migrated.sortingLayer = layer.empty() ? std::string("Default") : layer;
            migrated.orderInLayer = order;
            migrated.blend = blend;
            migrated.shader = std::move(shader);
            entity.sprite = std::move(migrated);
        } else {
            ShapeComponent shape;
            shape.kind = kind;
            shape.color = color;
            if (!layer.empty()) {
                shape.sortingLayer = layer;
            }
            shape.orderInLayer = order;
            shape.blend = blend;
            shape.shader = std::move(shader);
            entity.shape = std::move(shape);
        }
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


    if (node.contains("animator") && node.at("animator").is_object()) {
        entity.animator = ReadAnimator(node.at("animator"));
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

}
}  // namespace hyko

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

void WriteRenderEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)node;
    (void)entity;
    (void)assets;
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
        const bool defaultUi = entity.camera->uiScale == UiScaleMode::World &&
            entity.camera->uiReference == glm::ivec2(1920, 1080) && entity.camera->uiMatch == 0.5f;
        if (!defaultUi) {
            camera["uiScale"] = entity.camera->uiScale == UiScaleMode::Screen ? "screen" : "world";
            camera["uiReference"] = json::array({entity.camera->uiReference.x, entity.camera->uiReference.y});
            camera["uiMatch"] = entity.camera->uiMatch;
        }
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
}


void ReadRenderEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)node;
    (void)assets;
    (void)version;
    (void)entity;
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
        if (ReadString(value, "uiScale") == "screen") {
            camera.uiScale = UiScaleMode::Screen;
        }
        if (value.contains("uiReference") && value.at("uiReference").is_array() && value.at("uiReference").size() >= 2 &&
            value.at("uiReference").at(0).is_number_integer() && value.at("uiReference").at(1).is_number_integer()) {
            camera.uiReference.x = std::max(value.at("uiReference").at(0).get<int>(), 1);
            camera.uiReference.y = std::max(value.at("uiReference").at(1).get<int>(), 1);
        }
        if (value.contains("uiMatch") && value.at("uiMatch").is_number()) {
            camera.uiMatch = std::clamp(value.at("uiMatch").get<float>(), 0.0f, 1.0f);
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

}
}  // namespace hyko

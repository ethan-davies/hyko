#include "hyko/SceneSerializer.h"

#include "scene/SceneJson.h"
#include "scene/SerializeDetail.h"

#include <utility>

namespace hyko {

void WriteNavigationEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)assets;
    if (entity.navAgent2D) {
        json agent;
        const NavAgent2DComponent& c = *entity.navAgent2D;
        agent["speed"] = c.speed;
        agent["stoppingDistance"] = c.stoppingDistance;
        agent["allowDiagonal"] = c.allowDiagonal;
        agent["autoRepath"] = c.autoRepath;
        if (c.tilemapEntity != kNullEntity) {
            agent["tilemapEntity"] = c.tilemapEntity;
        }
        node["navAgent2D"] = std::move(agent);
    }
    if (entity.navAgent3D) {
        json agent;
        const NavAgent3DComponent& c = *entity.navAgent3D;
        agent["speed"] = c.speed;
        agent["acceleration"] = c.acceleration;
        agent["radius"] = c.radius;
        agent["height"] = c.height;
        agent["stoppingDistance"] = c.stoppingDistance;
        agent["crowdAvoidance"] = c.crowdAvoidance;
        node["navAgent3D"] = std::move(agent);
    }
    if (entity.offMeshLink3D) {
        json link;
        const OffMeshLink3DComponent& c = *entity.offMeshLink3D;
        link["startOffset"] = WriteVec3(c.startOffset);
        link["endOffset"] = WriteVec3(c.endOffset);
        if (c.endEntity != kNullEntity) {
            link["endEntity"] = c.endEntity;
        }
        link["radius"] = c.radius;
        link["bidirectional"] = c.bidirectional;
        node["offMeshLink3D"] = std::move(link);
    }
    if (entity.twoBoneIk) {
        json ik;
        const TwoBoneIkComponent& c = *entity.twoBoneIk;
        ik["rootBone"] = c.rootBone;
        ik["midBone"] = c.midBone;
        ik["tipBone"] = c.tipBone;
        if (c.targetEntity != kNullEntity) {
            ik["targetEntity"] = c.targetEntity;
        }
        ik["targetPosition"] = WriteVec3(c.targetPosition);
        if (c.hintEntity != kNullEntity) {
            ik["hintEntity"] = c.hintEntity;
        }
        ik["hintPosition"] = WriteVec3(c.hintPosition);
        ik["weight"] = c.weight;
        ik["enabled"] = c.enabled;
        node["twoBoneIk"] = std::move(ik);
    }
    if (entity.lookAtIk) {
        json ik;
        const LookAtIkComponent& c = *entity.lookAtIk;
        ik["bone"] = c.bone;
        if (c.targetEntity != kNullEntity) {
            ik["targetEntity"] = c.targetEntity;
        }
        ik["targetPosition"] = WriteVec3(c.targetPosition);
        ik["weight"] = c.weight;
        ik["maxYawDegrees"] = c.maxYawDegrees;
        ik["maxPitchDegrees"] = c.maxPitchDegrees;
        ik["enabled"] = c.enabled;
        node["lookAtIk"] = std::move(ik);
    }
}

void ReadNavigationEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)assets;
    (void)version;
    if (node.contains("navAgent2D") && node.at("navAgent2D").is_object()) {
        NavAgent2DComponent agent;
        const json& value = node.at("navAgent2D");
        if (value.contains("speed") && value.at("speed").is_number()) {
            agent.speed = value.at("speed").get<float>();
        }
        if (value.contains("stoppingDistance") && value.at("stoppingDistance").is_number()) {
            agent.stoppingDistance = value.at("stoppingDistance").get<float>();
        }
        if (value.contains("allowDiagonal") && value.at("allowDiagonal").is_boolean()) {
            agent.allowDiagonal = value.at("allowDiagonal").get<bool>();
        }
        if (value.contains("autoRepath") && value.at("autoRepath").is_boolean()) {
            agent.autoRepath = value.at("autoRepath").get<bool>();
        }
        if (value.contains("tilemapEntity")) {
            EntityId id = kNullEntity;
            if (ReadId(value.at("tilemapEntity"), id)) {
                agent.tilemapEntity = id;
            }
        }
        entity.navAgent2D = agent;
    }
    if (node.contains("navAgent3D") && node.at("navAgent3D").is_object()) {
        NavAgent3DComponent agent;
        const json& value = node.at("navAgent3D");
        if (value.contains("speed") && value.at("speed").is_number()) {
            agent.speed = value.at("speed").get<float>();
        }
        if (value.contains("acceleration") && value.at("acceleration").is_number()) {
            agent.acceleration = value.at("acceleration").get<float>();
        }
        if (value.contains("radius") && value.at("radius").is_number()) {
            agent.radius = value.at("radius").get<float>();
        }
        if (value.contains("height") && value.at("height").is_number()) {
            agent.height = value.at("height").get<float>();
        }
        if (value.contains("stoppingDistance") && value.at("stoppingDistance").is_number()) {
            agent.stoppingDistance = value.at("stoppingDistance").get<float>();
        }
        if (value.contains("crowdAvoidance") && value.at("crowdAvoidance").is_boolean()) {
            agent.crowdAvoidance = value.at("crowdAvoidance").get<bool>();
        }
        entity.navAgent3D = agent;
    }
    if (node.contains("offMeshLink3D") && node.at("offMeshLink3D").is_object()) {
        OffMeshLink3DComponent link;
        const json& value = node.at("offMeshLink3D");
        if (value.contains("startOffset")) {
            ReadVec3(value.at("startOffset"), link.startOffset, 0.0f);
        }
        if (value.contains("endOffset")) {
            ReadVec3(value.at("endOffset"), link.endOffset, 0.0f);
        }
        if (value.contains("endEntity")) {
            EntityId id = kNullEntity;
            if (ReadId(value.at("endEntity"), id)) {
                link.endEntity = id;
            }
        }
        if (value.contains("radius") && value.at("radius").is_number()) {
            link.radius = value.at("radius").get<float>();
        }
        if (value.contains("bidirectional") && value.at("bidirectional").is_boolean()) {
            link.bidirectional = value.at("bidirectional").get<bool>();
        }
        entity.offMeshLink3D = link;
    }
    if (node.contains("twoBoneIk") && node.at("twoBoneIk").is_object()) {
        TwoBoneIkComponent ik;
        const json& value = node.at("twoBoneIk");
        ik.rootBone = ReadString(value, "rootBone");
        ik.midBone = ReadString(value, "midBone");
        ik.tipBone = ReadString(value, "tipBone");
        if (value.contains("targetEntity")) {
            EntityId id = kNullEntity;
            if (ReadId(value.at("targetEntity"), id)) {
                ik.targetEntity = id;
            }
        }
        if (value.contains("targetPosition")) {
            ReadVec3(value.at("targetPosition"), ik.targetPosition, 0.0f);
        }
        if (value.contains("hintEntity")) {
            EntityId id = kNullEntity;
            if (ReadId(value.at("hintEntity"), id)) {
                ik.hintEntity = id;
            }
        }
        if (value.contains("hintPosition")) {
            ReadVec3(value.at("hintPosition"), ik.hintPosition, 0.0f);
        }
        if (value.contains("weight") && value.at("weight").is_number()) {
            ik.weight = value.at("weight").get<float>();
        }
        if (value.contains("enabled") && value.at("enabled").is_boolean()) {
            ik.enabled = value.at("enabled").get<bool>();
        }
        entity.twoBoneIk = ik;
    }
    if (node.contains("lookAtIk") && node.at("lookAtIk").is_object()) {
        LookAtIkComponent ik;
        const json& value = node.at("lookAtIk");
        ik.bone = ReadString(value, "bone");
        if (value.contains("targetEntity")) {
            EntityId id = kNullEntity;
            if (ReadId(value.at("targetEntity"), id)) {
                ik.targetEntity = id;
            }
        }
        if (value.contains("targetPosition")) {
            ReadVec3(value.at("targetPosition"), ik.targetPosition, 0.0f);
        }
        if (value.contains("weight") && value.at("weight").is_number()) {
            ik.weight = value.at("weight").get<float>();
        }
        if (value.contains("maxYawDegrees") && value.at("maxYawDegrees").is_number()) {
            ik.maxYawDegrees = value.at("maxYawDegrees").get<float>();
        }
        if (value.contains("maxPitchDegrees") && value.at("maxPitchDegrees").is_number()) {
            ik.maxPitchDegrees = value.at("maxPitchDegrees").get<float>();
        }
        if (value.contains("enabled") && value.at("enabled").is_boolean()) {
            ik.enabled = value.at("enabled").get<bool>();
        }
        entity.lookAtIk = ik;
    }
}

}  // namespace hyko

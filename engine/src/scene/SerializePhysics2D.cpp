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

void WritePhysics2DEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)node;
    (void)entity;
    (void)assets;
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
}


void ReadPhysics2DEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)node;
    (void)assets;
    (void)version;
    (void)entity;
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
}
}  // namespace hyko

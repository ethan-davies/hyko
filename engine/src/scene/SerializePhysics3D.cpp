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
void WritePhysics3DEntity(json& node, const Entity& entity, const SceneAssetLookup& assets) {
    (void)node;
    (void)entity;
    (void)assets;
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
}


void ReadPhysics3DEntity(const json& node, const SceneAssetLookup& assets, int version, Entity& entity) {
    (void)node;
    (void)assets;
    (void)version;
    (void)entity;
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

}
}  // namespace hyko

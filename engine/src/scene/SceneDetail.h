#pragma once

#include "hyko/Scene.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <span>
#include <string>
#include <vector>

namespace hyko {

constexpr int kMinMapSize = 1;
constexpr int kMaxMapSize = 256;

inline glm::mat4 LocalMatrix(const TransformComponent& transform) {
    return glm::translate(glm::mat4(1.0f), transform.position) * glm::mat4_cast(transform.rotation) *
        glm::scale(glm::mat4(1.0f), transform.scale);
}

inline void DecomposeTransform(const glm::mat4& matrix, glm::vec3& position, glm::quat& rotation, glm::vec3& scale) {
    position = glm::vec3(matrix[3]);
    glm::vec3 x(matrix[0]);
    glm::vec3 y(matrix[1]);
    glm::vec3 z(matrix[2]);
    scale.x = glm::length(x);
    scale.y = glm::length(y);
    scale.z = glm::length(z);
    constexpr float kEpsilon = 1.0e-8f;
    if (scale.x > kEpsilon) {
        x /= scale.x;
    } else {
        x = glm::vec3(1.0f, 0.0f, 0.0f);
    }
    if (scale.y > kEpsilon) {
        y /= scale.y;
    } else {
        y = glm::vec3(0.0f, 1.0f, 0.0f);
    }
    if (scale.z > kEpsilon) {
        z /= scale.z;
    } else {
        z = glm::vec3(0.0f, 0.0f, 1.0f);
    }
    if (glm::determinant(glm::mat3(x, y, z)) < 0.0f) {
        scale.x = -scale.x;
        x = -x;
    }
    rotation = glm::normalize(glm::quat_cast(glm::mat3(x, y, z)));
}

inline glm::vec2 TransformPoint(const Scene::WorldTransform& transform, const glm::vec2& local) {
    const glm::vec4 world = transform.matrix * glm::vec4(local.x, local.y, 0.0f, 1.0f);
    return glm::vec2(world.x, world.y);
}

inline glm::vec2 XY(const glm::vec3& value) {
    return glm::vec2(value.x, value.y);
}

inline glm::vec3 ParticleWorldPosition(const Scene::WorldTransform& world, const glm::vec3& position, bool localSpace) {
    if (!localSpace) {
        return position;
    }
    return glm::vec3(world.matrix * glm::vec4(position, 1.0f));
}

inline glm::vec3 ParticleWorldVelocity(const Scene::WorldTransform& world, const glm::vec3& velocity, bool localSpace) {
    if (!localSpace) {
        return velocity;
    }
    return world.rotation * velocity;
}

inline bool ParticleAlive(float age, float lifetime) {
    return age >= 0.0f && lifetime > 0.0f;
}

inline int LayerByName(const std::vector<SortingLayer>& layers, const std::string& name) {
    for (int index = 0; index < static_cast<int>(layers.size()); ++index) {
        if (layers[static_cast<std::size_t>(index)].name == name) {
            return index;
        }
    }
    return -1;
}

inline bool LayerHidden(std::span<const std::string> hidden, const std::string& name) {
    return std::find(hidden.begin(), hidden.end(), name) != hidden.end();
}

}  // namespace hyko

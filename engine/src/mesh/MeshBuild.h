#pragma once

#include "hyko/Mesh.h"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>

namespace hyko {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kSphereStacks = 16;
constexpr int kSphereSlices = 24;
constexpr int kCylinderSlices = 24;
constexpr int kCapsuleRings = 8;

inline void AddVertex(MeshData& mesh, const glm::vec3& position, const glm::vec3& normal, const glm::vec2& uv) {
    MeshVertex vertex;
    vertex.position = position;
    vertex.normal = normal;
    vertex.uv = uv;
    mesh.vertices.push_back(vertex);
}

inline void AddTriangle(MeshData& mesh, std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    mesh.indices.push_back(a);
    mesh.indices.push_back(b);
    mesh.indices.push_back(c);
}

inline void AddQuad(
    MeshData& mesh,
    const glm::vec3& normal,
    const glm::vec3& tangent,
    const glm::vec3& bitangent) {
    const glm::vec3 center = normal * 0.5f;
    const glm::vec3 corners[4] = {
        center - tangent * 0.5f - bitangent * 0.5f,
        center + tangent * 0.5f - bitangent * 0.5f,
        center + tangent * 0.5f + bitangent * 0.5f,
        center - tangent * 0.5f + bitangent * 0.5f,
    };
    const glm::vec2 uvs[4] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int corner = 0; corner < 4; ++corner) {
        AddVertex(mesh, corners[corner], normal, uvs[corner]);
    }
    AddTriangle(mesh, base, base + 1, base + 2);
    AddTriangle(mesh, base, base + 2, base + 3);
}

}  // namespace hyko

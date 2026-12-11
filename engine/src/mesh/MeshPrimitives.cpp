#include "hyko/Mesh.h"

#include "mesh/MeshBuild.h"

#include "hyko/Log.h"

#include <glad/gl.h>

#include <cgltf.h>

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>

#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hyko {
namespace {
MeshData MakeCube() {
    MeshData mesh;
    AddQuad(mesh, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
    AddQuad(mesh, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f});
    AddQuad(mesh, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
    AddQuad(mesh, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    AddQuad(mesh, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    AddQuad(mesh, {0.0f, 0.0f, -1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    mesh.RecalculateBounds();
    return mesh;
}

MeshData MakePlane() {
    MeshData mesh;
    const glm::vec3 normal(0.0f, 1.0f, 0.0f);
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    AddVertex(mesh, {-0.5f, 0.0f, -0.5f}, normal, {0.0f, 0.0f});
    AddVertex(mesh, {0.5f, 0.0f, -0.5f}, normal, {1.0f, 0.0f});
    AddVertex(mesh, {0.5f, 0.0f, 0.5f}, normal, {1.0f, 1.0f});
    AddVertex(mesh, {-0.5f, 0.0f, 0.5f}, normal, {0.0f, 1.0f});
    AddTriangle(mesh, base, base + 1, base + 2);
    AddTriangle(mesh, base, base + 2, base + 3);
    mesh.RecalculateBounds();
    return mesh;
}

void AddRingSurface(
    MeshData& mesh,
    int stacks,
    int slices,
    const glm::vec3& center,
    float radius,
    float phi0,
    float phi1) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int stack = 0; stack <= stacks; ++stack) {
        const float v = static_cast<float>(stack) / static_cast<float>(stacks);
        const float phi = phi0 + (phi1 - phi0) * v;
        const float ring = std::sin(phi);
        const float y = std::cos(phi);
        for (int slice = 0; slice <= slices; ++slice) {
            const float u = static_cast<float>(slice) / static_cast<float>(slices);
            const float theta = u * 2.0f * kPi;
            const glm::vec3 normal(ring * std::cos(theta), y, ring * std::sin(theta));
            AddVertex(mesh, center + normal * radius, normal, {u, 1.0f - v});
        }
    }
    const int stride = slices + 1;
    for (int stack = 0; stack < stacks; ++stack) {
        for (int slice = 0; slice < slices; ++slice) {
            const auto i0 = base + static_cast<std::uint32_t>(stack * stride + slice);
            const auto i1 = i0 + static_cast<std::uint32_t>(stride);
            AddTriangle(mesh, i0, i0 + 1, i1);
            AddTriangle(mesh, i0 + 1, i1 + 1, i1);
        }
    }
}

MeshData MakeSphere() {
    MeshData mesh;
    AddRingSurface(mesh, kSphereStacks, kSphereSlices, glm::vec3(0.0f), 0.5f, 0.0f, kPi);
    mesh.RecalculateBounds();
    return mesh;
}

void AddCylinderSide(MeshData& mesh, float y0, float y1, float radius, int slices) {
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int slice = 0; slice <= slices; ++slice) {
        const float u = static_cast<float>(slice) / static_cast<float>(slices);
        const float theta = u * 2.0f * kPi;
        const glm::vec3 normal(std::cos(theta), 0.0f, std::sin(theta));
        const glm::vec3 radial = normal * radius;
        AddVertex(mesh, glm::vec3(radial.x, y0, radial.z), normal, {u, 0.0f});
        AddVertex(mesh, glm::vec3(radial.x, y1, radial.z), normal, {u, 1.0f});
    }
    for (int slice = 0; slice < slices; ++slice) {
        const auto b0 = base + static_cast<std::uint32_t>(slice * 2);
        const auto t0 = b0 + 1;
        const auto b1 = b0 + 2;
        const auto t1 = b0 + 3;
        AddTriangle(mesh, b0, t0, b1);
        AddTriangle(mesh, t0, t1, b1);
    }
}

void AddCap(MeshData& mesh, float y, float radius, int slices, bool top) {
    const glm::vec3 normal(0.0f, top ? 1.0f : -1.0f, 0.0f);
    const auto center = static_cast<std::uint32_t>(mesh.vertices.size());
    AddVertex(mesh, {0.0f, y, 0.0f}, normal, {0.5f, 0.5f});
    const auto ring = center + 1;
    for (int slice = 0; slice <= slices; ++slice) {
        const float u = static_cast<float>(slice) / static_cast<float>(slices);
        const float theta = u * 2.0f * kPi;
        const float x = std::cos(theta) * radius;
        const float z = std::sin(theta) * radius;
        AddVertex(mesh, {x, y, z}, normal, {x + 0.5f, z + 0.5f});
    }
    for (int slice = 0; slice < slices; ++slice) {
        const auto a = ring + static_cast<std::uint32_t>(slice);
        const auto b = a + 1;
        if (top) {
            AddTriangle(mesh, center, b, a);
        } else {
            AddTriangle(mesh, center, a, b);
        }
    }
}

MeshData MakeCylinder() {
    MeshData mesh;
    AddCylinderSide(mesh, -0.5f, 0.5f, 0.5f, kCylinderSlices);
    AddCap(mesh, 0.5f, 0.5f, kCylinderSlices, true);
    AddCap(mesh, -0.5f, 0.5f, kCylinderSlices, false);
    mesh.RecalculateBounds();
    return mesh;
}

MeshData MakeCapsule() {
    MeshData mesh;
    constexpr float kRadius = 0.5f;
    constexpr float kBody = 0.5f;
    AddRingSurface(mesh, kCapsuleRings, kCylinderSlices, glm::vec3(0.0f, kBody, 0.0f), kRadius, 0.0f, kPi * 0.5f);
    AddCylinderSide(mesh, -kBody, kBody, kRadius, kCylinderSlices);
    AddRingSurface(mesh, kCapsuleRings, kCylinderSlices, glm::vec3(0.0f, -kBody, 0.0f), kRadius, kPi * 0.5f, kPi);
    mesh.RecalculateBounds();
    return mesh;
}

MeshData MakeTorus() {
    MeshData mesh;
    constexpr float kMajorRadius = 0.35f;
    constexpr float kMinorRadius = 0.15f;
    constexpr int kMajorSegments = 32;
    constexpr int kMinorSegments = 16;
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    for (int major = 0; major <= kMajorSegments; ++major) {
        const float u = static_cast<float>(major) / static_cast<float>(kMajorSegments);
        const float theta = u * 2.0f * kPi;
        const float cosTheta = std::cos(theta);
        const float sinTheta = std::sin(theta);
        for (int minor = 0; minor <= kMinorSegments; ++minor) {
            const float v = static_cast<float>(minor) / static_cast<float>(kMinorSegments);
            const float phi = v * 2.0f * kPi;
            const float cosPhi = std::cos(phi);
            const float sinPhi = std::sin(phi);
            const float ring = kMajorRadius + kMinorRadius * cosPhi;
            const glm::vec3 pos(ring * cosTheta, kMinorRadius * sinPhi, ring * sinTheta);
            const glm::vec3 normal(cosPhi * cosTheta, sinPhi, cosPhi * sinTheta);
            AddVertex(mesh, pos, glm::normalize(normal), {u, v});
        }
    }
    const int stride = kMinorSegments + 1;
    for (int major = 0; major < kMajorSegments; ++major) {
        for (int minor = 0; minor < kMinorSegments; ++minor) {
            const auto i0 = base + static_cast<std::uint32_t>(major * stride + minor);
            const auto i1 = i0 + static_cast<std::uint32_t>(stride);
            AddTriangle(mesh, i0, i1, i0 + 1);
            AddTriangle(mesh, i0 + 1, i1, i1 + 1);
        }
    }
    mesh.RecalculateBounds();
    return mesh;
}

}  // namespace

const char* MeshPrimitiveName(MeshPrimitive kind) {
    switch (kind) {
    case MeshPrimitive::Cube:
        return "cube";
    case MeshPrimitive::Sphere:
        return "sphere";
    case MeshPrimitive::Plane:
        return "plane";
    case MeshPrimitive::Capsule:
        return "capsule";
    case MeshPrimitive::Cylinder:
        return "cylinder";
    case MeshPrimitive::Torus:
        return "torus";
    }
    return "cube";
}

bool MeshPrimitiveFromName(std::string_view name, MeshPrimitive& out) {
    if (name == "cube") {
        out = MeshPrimitive::Cube;
        return true;
    }
    if (name == "sphere") {
        out = MeshPrimitive::Sphere;
        return true;
    }
    if (name == "plane") {
        out = MeshPrimitive::Plane;
        return true;
    }
    if (name == "capsule") {
        out = MeshPrimitive::Capsule;
        return true;
    }
    if (name == "cylinder") {
        out = MeshPrimitive::Cylinder;
        return true;
    }
    if (name == "torus") {
        out = MeshPrimitive::Torus;
        return true;
    }
    return false;
}

MeshBounds MeshData::PrimitiveBounds(MeshPrimitive kind) {
    switch (kind) {
    case MeshPrimitive::Plane:
        return {{-0.5f, 0.0f, -0.5f}, {0.5f, 0.0f, 0.5f}};
    case MeshPrimitive::Capsule:
        return {{-0.5f, -1.0f, -0.5f}, {0.5f, 1.0f, 0.5f}};
    case MeshPrimitive::Torus:
        return {{-0.5f, -0.15f, -0.5f}, {0.5f, 0.15f, 0.5f}};
    case MeshPrimitive::Cube:
    case MeshPrimitive::Sphere:
    case MeshPrimitive::Cylinder:
        return {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
    }
    return {{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
}

MeshData MeshData::Primitive(MeshPrimitive kind) {
    MeshData mesh;
    switch (kind) {
    case MeshPrimitive::Cube:
        mesh = MakeCube();
        break;
    case MeshPrimitive::Sphere:
        mesh = MakeSphere();
        break;
    case MeshPrimitive::Plane:
        mesh = MakePlane();
        break;
    case MeshPrimitive::Capsule:
        mesh = MakeCapsule();
        break;
    case MeshPrimitive::Cylinder:
        mesh = MakeCylinder();
        break;
    case MeshPrimitive::Torus:
        mesh = MakeTorus();
        break;
    }
    mesh.GenerateTangents();
    return mesh;
}
}  // namespace hyko

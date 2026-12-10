#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>

namespace hyko {

struct Aabb3 {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};
};

struct Sphere {
    glm::vec3 center{0.0f};
    float radius = 0.0f;
};

// Six inward planes, stored as (normal, distance): dot(normal, point) + w >= 0 is inside.
struct Frustum {
    glm::vec4 planes[6]{};

    static Frustum FromViewProjection(const glm::mat4& viewProjection);
    bool Intersects(const Aabb3& box) const;
    bool Intersects(const Sphere& sphere) const;
};

// World AABB of a local box after `model`.
Aabb3 TransformedBounds(const glm::vec3& localMin, const glm::vec3& localMax, const glm::mat4& model);
Sphere BoundingSphere(const Aabb3& box);

// `outFar` receives `count` distances, strictly increasing, ending at `farDist`.
// Non-positive near distances use uniform splits. Otherwise splits mix uniform and logarithmic.
void CascadeSplitDistances(float nearDist, float farDist, int count, float lambda, float* outFar);

struct DirectionalCascade {
    glm::mat4 viewProjection{1.0f};
    float splitFar = 0.0f;
};

// `corners` is near (0..3) then far (4..7), matching Camera::FrustumCorners.
// `out` receives `cascadeCount` fits. A zero light direction points down.
void BuildDirectionalCascades(
    const glm::vec3 corners[8],
    float nearClip,
    float farClip,
    const glm::vec3& lightDirection,
    int cascadeCount,
    float mapResolution,
    float lambda,
    DirectionalCascade* out);

// Opaques draw first, nearest center first. Transparents draw after, farthest first.
// Entity id breaks ties.
struct DrawOrder {
    bool transparent = false;
    float viewDepth = 0.0f;
    std::uint64_t id = 0;
};

bool DrawPrecedes(const DrawOrder& a, const DrawOrder& b);

}  // namespace hyko

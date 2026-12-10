#include "hyko/Frustum.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace hyko {
namespace {

void NormalizePlane(glm::vec4& plane) {
    const float length = glm::length(glm::vec3(plane));
    if (length > 1.0e-8f) {
        plane /= length;
    }
}

glm::vec3 SafeDirection(const glm::vec3& direction) {
    if (glm::dot(direction, direction) > 1.0e-8f) {
        return glm::normalize(direction);
    }
    return glm::vec3(0.0f, -1.0f, 0.0f);
}

}  // namespace

Frustum Frustum::FromViewProjection(const glm::mat4& viewProjection) {
    Frustum frustum;
    const glm::vec4 row0(viewProjection[0][0], viewProjection[1][0], viewProjection[2][0], viewProjection[3][0]);
    const glm::vec4 row1(viewProjection[0][1], viewProjection[1][1], viewProjection[2][1], viewProjection[3][1]);
    const glm::vec4 row2(viewProjection[0][2], viewProjection[1][2], viewProjection[2][2], viewProjection[3][2]);
    const glm::vec4 row3(viewProjection[0][3], viewProjection[1][3], viewProjection[2][3], viewProjection[3][3]);
    frustum.planes[0] = row3 + row0;
    frustum.planes[1] = row3 - row0;
    frustum.planes[2] = row3 + row1;
    frustum.planes[3] = row3 - row1;
    frustum.planes[4] = row3 + row2;
    frustum.planes[5] = row3 - row2;
    for (glm::vec4& plane : frustum.planes) {
        NormalizePlane(plane);
    }
    return frustum;
}

bool Frustum::Intersects(const Aabb3& box) const {
    for (const glm::vec4& plane : planes) {
        glm::vec3 support = box.min;
        if (plane.x >= 0.0f) {
            support.x = box.max.x;
        }
        if (plane.y >= 0.0f) {
            support.y = box.max.y;
        }
        if (plane.z >= 0.0f) {
            support.z = box.max.z;
        }
        if (glm::dot(glm::vec3(plane), support) + plane.w < 0.0f) {
            return false;
        }
    }
    return true;
}

bool Frustum::Intersects(const Sphere& sphere) const {
    for (const glm::vec4& plane : planes) {
        const float distance = glm::dot(glm::vec3(plane), sphere.center) + plane.w;
        if (distance < -sphere.radius) {
            return false;
        }
    }
    return true;
}

Aabb3 TransformedBounds(const glm::vec3& localMin, const glm::vec3& localMax, const glm::mat4& model) {
    const glm::vec3 corners[8] = {
        {localMin.x, localMin.y, localMin.z},
        {localMax.x, localMin.y, localMin.z},
        {localMin.x, localMax.y, localMin.z},
        {localMax.x, localMax.y, localMin.z},
        {localMin.x, localMin.y, localMax.z},
        {localMax.x, localMin.y, localMax.z},
        {localMin.x, localMax.y, localMax.z},
        {localMax.x, localMax.y, localMax.z},
    };
    Aabb3 bounds;
    bounds.min = glm::vec3(model * glm::vec4(corners[0], 1.0f));
    bounds.max = bounds.min;
    for (int index = 1; index < 8; ++index) {
        const glm::vec3 point(model * glm::vec4(corners[index], 1.0f));
        bounds.min = glm::min(bounds.min, point);
        bounds.max = glm::max(bounds.max, point);
    }
    return bounds;
}

Sphere BoundingSphere(const Aabb3& box) {
    Sphere sphere;
    sphere.center = (box.min + box.max) * 0.5f;
    sphere.radius = glm::length(box.max - sphere.center);
    return sphere;
}

void CascadeSplitDistances(float nearDist, float farDist, int count, float lambda, float* outFar) {
    if (outFar == nullptr || count <= 0 || !(nearDist < farDist)) {
        return;
    }
    const float blend = std::clamp(lambda, 0.0f, 1.0f);
    const bool logarithmic = nearDist > 0.0f;
    for (int index = 1; index <= count; ++index) {
        const float t = static_cast<float>(index) / static_cast<float>(count);
        const float uniform = nearDist + (farDist - nearDist) * t;
        float split = uniform;
        if (logarithmic) {
            const float logSplit = nearDist * std::pow(farDist / nearDist, t);
            split = glm::mix(uniform, logSplit, blend);
        }
        outFar[index - 1] = split;
    }
    outFar[count - 1] = farDist;
}

void BuildDirectionalCascades(
    const glm::vec3 corners[8],
    float nearClip,
    float farClip,
    const glm::vec3& lightDirection,
    int cascadeCount,
    float mapResolution,
    float lambda,
    DirectionalCascade* out) {
    if (corners == nullptr || out == nullptr || cascadeCount <= 0) {
        return;
    }
    if (!(nearClip < farClip) || !std::isfinite(nearClip) || !std::isfinite(farClip)) {
        for (int index = 0; index < cascadeCount; ++index) {
            out[index] = {};
        }
        return;
    }

    const glm::vec3 direction = SafeDirection(lightDirection);
    const glm::vec3 upHint = std::abs(direction.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
    const float span = farClip - nearClip;
    const float resolution = std::max(mapResolution, 1.0f);

    std::vector<float> splits(static_cast<std::size_t>(cascadeCount));
    CascadeSplitDistances(nearClip, farClip, cascadeCount, lambda, splits.data());

    float previous = nearClip;
    for (int cascade = 0; cascade < cascadeCount; ++cascade) {
        const float splitFar = splits[static_cast<std::size_t>(cascade)];
        const float nearT = std::clamp((previous - nearClip) / span, 0.0f, 1.0f);
        const float farT = std::clamp((splitFar - nearClip) / span, 0.0f, 1.0f);
        glm::vec3 slice[8];
        for (int corner = 0; corner < 4; ++corner) {
            slice[corner] = glm::mix(corners[corner], corners[corner + 4], nearT);
            slice[corner + 4] = glm::mix(corners[corner], corners[corner + 4], farT);
        }

        glm::vec3 center(0.0f);
        for (const glm::vec3& point : slice) {
            center += point;
        }
        center /= 8.0f;

        float radius = 0.0f;
        for (const glm::vec3& point : slice) {
            radius = std::max(radius, glm::length(point - center));
        }
        radius = std::max(radius, 0.5f);

        const glm::vec3 eye = center - direction * (radius + 20.0f);
        const glm::mat4 lightView = glm::lookAt(eye, center, upHint);

        glm::vec3 minimum(std::numeric_limits<float>::max());
        glm::vec3 maximum(std::numeric_limits<float>::lowest());
        for (const glm::vec3& point : slice) {
            const glm::vec3 light = glm::vec3(lightView * glm::vec4(point, 1.0f));
            minimum = glm::min(minimum, light);
            maximum = glm::max(maximum, light);
        }

        const float texel = (2.0f * radius) / resolution;
        if (texel > 1.0e-6f) {
            minimum.x = std::floor(minimum.x / texel) * texel;
            minimum.y = std::floor(minimum.y / texel) * texel;
            maximum.x = std::ceil(maximum.x / texel) * texel;
            maximum.y = std::ceil(maximum.y / texel) * texel;
        }

        const float nearPlane = 0.05f;
        const float farPlane = std::max((-minimum.z) + 40.0f, nearPlane + radius);
        DirectionalCascade fit;
        fit.splitFar = splitFar;
        fit.viewProjection = glm::ortho(minimum.x, maximum.x, minimum.y, maximum.y, nearPlane, farPlane) * lightView;
        out[cascade] = fit;
        previous = splitFar;
    }
}

bool DrawPrecedes(const DrawOrder& a, const DrawOrder& b) {
    if (a.transparent != b.transparent) {
        return !a.transparent;
    }
    if (a.viewDepth != b.viewDepth) {
        return a.transparent ? a.viewDepth > b.viewDepth : a.viewDepth < b.viewDepth;
    }
    return a.id < b.id;
}

}  // namespace hyko

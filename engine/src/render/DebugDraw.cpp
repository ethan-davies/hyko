#include "hyko/DebugDraw.h"

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstddef>

namespace hyko {
namespace {

constexpr float kDegenerate = 1.0e-8f;

bool Finite(float value) {
    return std::isfinite(value);
}

bool Finite(const glm::vec3& value) {
    return Finite(value.x) && Finite(value.y) && Finite(value.z);
}

bool Finite(const glm::vec4& value) {
    return Finite(value.x) && Finite(value.y) && Finite(value.z) && Finite(value.w);
}

float SanitizeDuration(float duration) {
    if (!Finite(duration) || duration <= 0.0f) {
        return 0.0f;
    }
    return duration;
}

glm::quat Orient(const glm::quat& rotation) {
    if (!Finite(rotation.w) || !Finite(rotation.x) || !Finite(rotation.y) || !Finite(rotation.z)) {
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
    const float lenSq = glm::dot(rotation, rotation);
    if (!Finite(lenSq) || lenSq <= kDegenerate) {
        return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    }
    return glm::normalize(rotation);
}

}  // namespace

void DebugDraw::Add(const glm::vec3& a, const glm::vec3& b, const glm::vec4& color, float duration) {
    if (!Finite(a) || !Finite(b) || !Finite(color)) {
        return;
    }
    if (glm::dot(b - a, b - a) <= kDegenerate) {
        return;
    }
    DebugSegment segment;
    segment.a = a;
    segment.b = b;
    segment.color = color;
    segment.remaining = SanitizeDuration(duration);
    segment.oneShot = segment.remaining <= 0.0f;
    m_Segments.push_back(segment);
}

void DebugDraw::Line(const glm::vec3& a, const glm::vec3& b, const glm::vec4& color, float duration) {
    Add(a, b, color, duration);
}

void DebugDraw::Rect(
    const glm::vec2& center,
    const glm::vec2& halfExtents,
    float rotationRadians,
    const glm::vec4& color,
    float duration) {
    if (!Finite(center.x) || !Finite(center.y) || !Finite(rotationRadians)) {
        return;
    }
    const float hx = std::abs(halfExtents.x);
    const float hy = std::abs(halfExtents.y);
    if (!Finite(hx) || !Finite(hy) || (hx <= kDegenerate && hy <= kDegenerate)) {
        return;
    }

    const float c = std::cos(rotationRadians);
    const float s = std::sin(rotationRadians);
    const auto corner = [&](float x, float y) {
        return glm::vec3(center.x + c * x - s * y, center.y + s * x + c * y, 0.0f);
    };
    const glm::vec3 points[4] = {
        corner(-hx, -hy),
        corner(hx, -hy),
        corner(hx, hy),
        corner(-hx, hy),
    };
    for (int edge = 0; edge < 4; ++edge) {
        Add(points[edge], points[(edge + 1) % 4], color, duration);
    }
}

void DebugDraw::Circle(const glm::vec3& center, float radius, const glm::vec4& color, float duration) {
    if (!Finite(center) || !Finite(radius) || radius <= 0.0f) {
        return;
    }
    constexpr float kTau = 6.283185307179586f;
    const float step = kTau / static_cast<float>(kCircleSegments);
    glm::vec3 previous = center + glm::vec3(radius, 0.0f, 0.0f);
    for (int index = 1; index <= kCircleSegments; ++index) {
        const float angle = step * static_cast<float>(index);
        const glm::vec3 next = center + glm::vec3(std::cos(angle) * radius, std::sin(angle) * radius, 0.0f);
        Add(previous, next, color, duration);
        previous = next;
    }
}

void DebugDraw::Box(
    const glm::vec3& center,
    const glm::vec3& halfExtents,
    const glm::quat& rotation,
    const glm::vec4& color,
    float duration) {
    if (!Finite(center)) {
        return;
    }
    const glm::vec3 extents(std::abs(halfExtents.x), std::abs(halfExtents.y), std::abs(halfExtents.z));
    if (!Finite(extents) || (extents.x <= kDegenerate && extents.y <= kDegenerate && extents.z <= kDegenerate)) {
        return;
    }

    const glm::quat orient = Orient(rotation);
    glm::vec3 corners[8];
    for (int index = 0; index < 8; ++index) {
        const glm::vec3 local(
            (index & 1) != 0 ? extents.x : -extents.x,
            (index & 2) != 0 ? extents.y : -extents.y,
            (index & 4) != 0 ? extents.z : -extents.z);
        corners[index] = center + orient * local;
    }
    for (int index = 0; index < 8; ++index) {
        for (int axis = 0; axis < 3; ++axis) {
            const int bit = 1 << axis;
            if ((index & bit) != 0) {
                continue;
            }
            Add(corners[index], corners[index | bit], color, duration);
        }
    }
}

void DebugDraw::Sphere(const glm::vec3& center, float radius, const glm::vec4& color, float duration) {
    if (!Finite(center) || !Finite(radius) || radius <= 0.0f) {
        return;
    }
    constexpr float kTau = 6.283185307179586f;
    const float step = kTau / static_cast<float>(kSphereSegments);
    const glm::vec3 axes[3][2] = {
        {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)},
        {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)},
        {glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)},
    };
    for (const glm::vec3 (&pair)[2] : axes) {
        glm::vec3 previous = center + pair[0] * radius;
        for (int index = 1; index <= kSphereSegments; ++index) {
            const float angle = step * static_cast<float>(index);
            const glm::vec3 next = center + (pair[0] * std::cos(angle) + pair[1] * std::sin(angle)) * radius;
            Add(previous, next, color, duration);
            previous = next;
        }
    }
}

void DebugDraw::Expire(float dt) {
    if (!Finite(dt) || dt < 0.0f) {
        dt = 0.0f;
    }
    std::erase_if(m_Segments, [dt](DebugSegment& segment) {
        if (segment.oneShot) {
            return true;
        }
        segment.remaining -= dt;
        return segment.remaining <= 0.0f;
    });
}

void DebugDraw::Clear() {
    m_Segments.clear();
}

}  // namespace hyko

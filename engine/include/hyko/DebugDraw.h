#pragma once

#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <span>
#include <vector>

namespace hyko {

struct DebugSegment {
    glm::vec3 a{0.0f};
    glm::vec3 b{0.0f};
    glm::vec4 color{1.0f};
    // Seconds of scaled time left. Ignored when `oneShot` is set.
    float remaining = 0.0f;
    // Drawn once, then dropped on the next play tick. Survives an editor pause, which skips that tick.
    bool oneShot = true;
};

// World-space line segments queued by scripts. No GL resources, so tests can fill it directly.
class DebugDraw {
public:
    static constexpr int kCircleSegments = 32;
    static constexpr int kSphereSegments = 24;

    void Line(const glm::vec3& a, const glm::vec3& b, const glm::vec4& color, float duration);
    // `halfExtents` is the distance from the center to the edge. Rotation is around Z.
    void Rect(
        const glm::vec2& center,
        const glm::vec2& halfExtents,
        float rotationRadians,
        const glm::vec4& color,
        float duration);
    // Ring in the XY plane.
    void Circle(const glm::vec3& center, float radius, const glm::vec4& color, float duration);
    void Box(
        const glm::vec3& center,
        const glm::vec3& halfExtents,
        const glm::quat& rotation,
        const glm::vec4& color,
        float duration);
    // Three great circles, in the XY, XZ, and YZ planes.
    void Sphere(const glm::vec3& center, float radius, const glm::vec4& color, float duration);

    // Drops one-shots and ages the rest by `dt` seconds. A non-positive or non-finite `dt` only drops one-shots.
    void Expire(float dt);
    void Clear();

    std::span<const DebugSegment> Segments() const { return m_Segments; }

private:
    void Add(const glm::vec3& a, const glm::vec3& b, const glm::vec4& color, float duration);

    std::vector<DebugSegment> m_Segments;
};

}  // namespace hyko

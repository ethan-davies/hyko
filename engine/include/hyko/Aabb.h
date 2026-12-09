#pragma once

#include <glm/vec2.hpp>

namespace hyko {

struct Aabb {
    glm::vec2 min{0.0f, 0.0f};
    glm::vec2 max{0.0f, 0.0f};

    bool Contains(const glm::vec2& point) const;
    bool Overlaps(const Aabb& other) const;
};

// How far to move `a` so it no longer overlaps `b`, along the smallest axis.
// Zero when the boxes do not overlap.
glm::vec2 MinimumTranslation(const Aabb& a, const Aabb& b);

}  // namespace hyko

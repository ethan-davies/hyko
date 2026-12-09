#include "hyko/Aabb.h"

#include <algorithm>

namespace hyko {

bool Aabb::Contains(const glm::vec2& point) const {
    return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
}

bool Aabb::Overlaps(const Aabb& other) const {
    return min.x <= other.max.x && max.x >= other.min.x && min.y <= other.max.y && max.y >= other.min.y;
}

glm::vec2 MinimumTranslation(const Aabb& a, const Aabb& b) {
    const float overlapX = std::min(a.max.x, b.max.x) - std::max(a.min.x, b.min.x);
    const float overlapY = std::min(a.max.y, b.max.y) - std::max(a.min.y, b.min.y);
    if (overlapX <= 0.0f || overlapY <= 0.0f) {
        return glm::vec2(0.0f, 0.0f);
    }

    if (overlapX < overlapY) {
        const float sign = (a.min.x + a.max.x) < (b.min.x + b.max.x) ? -1.0f : 1.0f;
        return glm::vec2(sign * overlapX, 0.0f);
    }

    const float sign = (a.min.y + a.max.y) < (b.min.y + b.max.y) ? -1.0f : 1.0f;
    return glm::vec2(0.0f, sign * overlapY);
}

}  // namespace hyko

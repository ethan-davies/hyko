#include "hyko/Navigation2D.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>

namespace hyko {
namespace {

struct OpenNode {
    float f = 0.0f;
    float g = 0.0f;
    int x = 0;
    int y = 0;

    bool operator>(const OpenNode& other) const { return f > other.f; }
};

float Heuristic(int ax, int ay, int bx, int by, bool diagonal) {
    const float dx = static_cast<float>(std::abs(ax - bx));
    const float dy = static_cast<float>(std::abs(ay - by));
    if (diagonal) {
        const float diag = std::min(dx, dy);
        const float straight = std::abs(dx - dy);
        return diag * 1.41421356f + straight;
    }
    return dx + dy;
}

}  // namespace

void NavGrid2D::Clear() {
    m_Columns = 0;
    m_Rows = 0;
    m_Origin = glm::vec2(0.0f);
    m_TileSize = glm::vec2(1.0f, 1.0f);
    m_Walkable.clear();
    m_Terrain.clear();
}

void NavGrid2D::Build(
    const TilemapComponent& tilemap,
    const glm::vec2& origin,
    float tileSizeX,
    float tileSizeY) {
    Clear();
    if (tilemap.columns <= 0 || tilemap.rows <= 0) {
        return;
    }
    m_Columns = tilemap.columns;
    m_Rows = tilemap.rows;
    m_Origin = origin;
    m_TileSize = glm::vec2(std::max(tileSizeX, 1.0e-4f), std::max(tileSizeY, 1.0e-4f));
    const std::size_t count = static_cast<std::size_t>(m_Columns * m_Rows);
    m_Walkable.assign(count, 0);
    m_Terrain.assign(count, -1);
    for (int y = 0; y < m_Rows; ++y) {
        for (int x = 0; x < m_Columns; ++x) {
            const std::size_t index = static_cast<std::size_t>(Index(x, y));
            // Non-empty cells are solid / blocked, matching generateColliders.
            m_Walkable[index] = tilemap.Get(x, y) < 0 ? 1 : 0;
            m_Terrain[index] = tilemap.TerrainAt(x, y);
        }
    }
}

bool NavGrid2D::InBounds(int x, int y) const {
    return x >= 0 && y >= 0 && x < m_Columns && y < m_Rows;
}

bool NavGrid2D::Walkable(int x, int y) const {
    if (!InBounds(x, y)) {
        return false;
    }
    return m_Walkable[static_cast<std::size_t>(Index(x, y))] != 0;
}

float NavGrid2D::Cost(int x, int y, const NavPathOptions2D& options) const {
    if (!Walkable(x, y)) {
        return std::numeric_limits<float>::infinity();
    }
    const int terrain = Terrain(x, y);
    if (terrain >= 0) {
        const auto it = options.terrainCosts.find(terrain);
        if (it != options.terrainCosts.end() && it->second > 0.0f && std::isfinite(it->second)) {
            return it->second;
        }
    }
    return options.defaultCost > 0.0f && std::isfinite(options.defaultCost) ? options.defaultCost : 1.0f;
}

int NavGrid2D::Terrain(int x, int y) const {
    if (!InBounds(x, y) || m_Terrain.empty()) {
        return -1;
    }
    return m_Terrain[static_cast<std::size_t>(Index(x, y))];
}

bool NavGrid2D::WorldToCell(const glm::vec2& world, int& x, int& y) const {
    if (Empty()) {
        return false;
    }
    const float localX = (world.x - m_Origin.x) / m_TileSize.x;
    const float localY = (world.y - m_Origin.y) / m_TileSize.y;
    x = static_cast<int>(std::floor(localX));
    y = static_cast<int>(std::floor(localY));
    return InBounds(x, y);
}

glm::vec2 NavGrid2D::CellCenter(int x, int y) const {
    return m_Origin + glm::vec2((static_cast<float>(x) + 0.5f) * m_TileSize.x, (static_cast<float>(y) + 0.5f) * m_TileSize.y);
}

std::vector<glm::vec2> NavGrid2D::FindPath(
    const glm::vec2& startWorld,
    const glm::vec2& goalWorld,
    const NavPathOptions2D& options) const {
    std::vector<glm::vec2> path;
    if (Empty()) {
        return path;
    }

    int startX = 0;
    int startY = 0;
    int goalX = 0;
    int goalY = 0;
    if (!WorldToCell(startWorld, startX, startY) || !WorldToCell(goalWorld, goalX, goalY)) {
        return path;
    }
    if (!Walkable(startX, startY) || !Walkable(goalX, goalY)) {
        return path;
    }
    if (startX == goalX && startY == goalY) {
        path.push_back(CellCenter(goalX, goalY));
        return path;
    }

    const int count = m_Columns * m_Rows;
    std::vector<float> gScore(static_cast<std::size_t>(count), std::numeric_limits<float>::infinity());
    std::vector<int> cameFrom(static_cast<std::size_t>(count), -1);
    std::priority_queue<OpenNode, std::vector<OpenNode>, std::greater<OpenNode>> open;

    const int startIndex = Index(startX, startY);
    gScore[static_cast<std::size_t>(startIndex)] = 0.0f;
    open.push(OpenNode{
        Heuristic(startX, startY, goalX, goalY, options.allowDiagonal),
        0.0f,
        startX,
        startY,
    });

    static constexpr int kOrtho[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    static constexpr int kDiag[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

    while (!open.empty()) {
        const OpenNode current = open.top();
        open.pop();
        const int currentIndex = Index(current.x, current.y);
        if (current.g > gScore[static_cast<std::size_t>(currentIndex)] + 1.0e-4f) {
            continue;
        }
        if (current.x == goalX && current.y == goalY) {
            int index = currentIndex;
            std::vector<glm::ivec2> cells;
            while (index >= 0) {
                const int cx = index % m_Columns;
                const int cy = index / m_Columns;
                cells.push_back(glm::ivec2(cx, cy));
                index = cameFrom[static_cast<std::size_t>(index)];
            }
            std::reverse(cells.begin(), cells.end());
            path.reserve(cells.size());
            for (const glm::ivec2& cell : cells) {
                path.push_back(CellCenter(cell.x, cell.y));
            }
            return path;
        }

        auto tryNeighbor = [&](int nx, int ny, float stepCost) {
            if (!Walkable(nx, ny)) {
                return;
            }
            const float cellCost = Cost(nx, ny, options);
            if (!std::isfinite(cellCost)) {
                return;
            }
            const int neighborIndex = Index(nx, ny);
            const float tentative = current.g + stepCost * cellCost;
            if (tentative + 1.0e-5f >= gScore[static_cast<std::size_t>(neighborIndex)]) {
                return;
            }
            gScore[static_cast<std::size_t>(neighborIndex)] = tentative;
            cameFrom[static_cast<std::size_t>(neighborIndex)] = currentIndex;
            open.push(OpenNode{
                tentative + Heuristic(nx, ny, goalX, goalY, options.allowDiagonal),
                tentative,
                nx,
                ny,
            });
        };

        for (const auto& dir : kOrtho) {
            tryNeighbor(current.x + dir[0], current.y + dir[1], 1.0f);
        }
        if (options.allowDiagonal) {
            for (const auto& dir : kDiag) {
                const int nx = current.x + dir[0];
                const int ny = current.y + dir[1];
                if (options.cornerCutPrevention) {
                    if (!Walkable(current.x + dir[0], current.y) || !Walkable(current.x, current.y + dir[1])) {
                        continue;
                    }
                }
                tryNeighbor(nx, ny, 1.41421356f);
            }
        }
    }

    return path;
}

bool BuildNavGrid2D(const Scene& scene, EntityId tilemapEntity, NavGrid2D& out) {
    out.Clear();
    const Entity* mapEntity = nullptr;
    if (tilemapEntity != kNullEntity) {
        mapEntity = scene.Find(tilemapEntity);
        if (mapEntity == nullptr || !mapEntity->tilemap || !scene.IsActiveInHierarchy(tilemapEntity)) {
            return false;
        }
    } else {
        for (const Entity& entity : scene.Entities()) {
            if (!entity.tilemap || !scene.IsActiveInHierarchy(entity.id)) {
                continue;
            }
            mapEntity = &entity;
            break;
        }
    }
    if (mapEntity == nullptr || !mapEntity->tilemap) {
        return false;
    }

    const Scene::WorldTransform pose = scene.GetWorldTransform(mapEntity->id);
    const TilemapComponent& tilemap = *mapEntity->tilemap;
    const float sizeX = tilemap.tileSize * std::abs(pose.scale.x);
    const float sizeY = tilemap.tileSize * std::abs(pose.scale.y);
    out.Build(tilemap, glm::vec2(pose.position.x, pose.position.y), sizeX, sizeY);
    return !out.Empty();
}

void UpdateNavigation2D(Scene& scene, float dt) {
    if (!(dt > 0.0f) || !std::isfinite(dt)) {
        return;
    }

    std::vector<EntityId> agents;
    for (const Entity& entity : scene.Entities()) {
        if (entity.navAgent2D) {
            agents.push_back(entity.id);
        }
    }

    for (EntityId id : agents) {
        Entity* entity = scene.Find(id);
        if (entity == nullptr || !entity->navAgent2D || !entity->transform || !scene.IsActiveInHierarchy(id)) {
            continue;
        }
        NavAgent2DComponent& agent = *entity->navAgent2D;
        if (!agent.hasDestination) {
            agent.path.clear();
            agent.waypointIndex = 0;
            continue;
        }

        const glm::vec2 position(entity->transform->position.x, entity->transform->position.y);
        const float stop = std::max(agent.stoppingDistance, 0.0f);
        if (glm::distance(position, agent.destination) <= stop) {
            agent.hasDestination = false;
            agent.path.clear();
            agent.waypointIndex = 0;
            continue;
        }

        const bool needsPath = agent.path.empty() || agent.pathDirty ||
            (agent.autoRepath && agent.waypointIndex >= static_cast<int>(agent.path.size()));
        if (needsPath) {
            NavGrid2D grid;
            if (!BuildNavGrid2D(scene, agent.tilemapEntity, grid)) {
                continue;
            }
            NavPathOptions2D options;
            options.allowDiagonal = agent.allowDiagonal;
            options.cornerCutPrevention = true;
            agent.path = grid.FindPath(position, agent.destination, options);
            agent.waypointIndex = 0;
            agent.pathDirty = false;
            if (agent.path.empty()) {
                continue;
            }
        }

        while (agent.waypointIndex < static_cast<int>(agent.path.size())) {
            const glm::vec2& waypoint = agent.path[static_cast<std::size_t>(agent.waypointIndex)];
            if (glm::distance(position, waypoint) <= std::max(stop, 0.05f)) {
                ++agent.waypointIndex;
                continue;
            }
            break;
        }
        if (agent.waypointIndex >= static_cast<int>(agent.path.size())) {
            agent.hasDestination = false;
            agent.path.clear();
            agent.waypointIndex = 0;
            continue;
        }

        const glm::vec2 target = agent.path[static_cast<std::size_t>(agent.waypointIndex)];
        glm::vec2 toTarget = target - position;
        const float distance = glm::length(toTarget);
        if (distance < 1.0e-5f) {
            ++agent.waypointIndex;
            continue;
        }
        toTarget /= distance;
        const float speed = std::max(agent.speed, 0.0f);
        const float step = std::min(distance, speed * dt);

        entity->transform->position.x += toTarget.x * step;
        entity->transform->position.y += toTarget.y * step;
        ClearPoseSmoothing(*entity->transform);
    }
}

}  // namespace hyko

#pragma once

#include "hyko/Components.h"
#include "hyko/EntityId.h"
#include "hyko/Scene.h"

#include <glm/vec2.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace hyko {

struct NavPathOptions2D {
    bool allowDiagonal = true;
    // When diagonals are enabled, refuse a diagonal step if either orthogonal neighbor is blocked.
    bool cornerCutPrevention = true;
    // Terrain id -> movement cost. Missing ids and negative terrain use `defaultCost`.
    std::unordered_map<int, float> terrainCosts;
    float defaultCost = 1.0f;
};

// Walkable grid built from one tilemap. Solid (non-empty) cells are blocked.
class NavGrid2D {
public:
    void Clear();
    // `origin` is the world position of cell (0, 0)'s corner. `tileSize` is world size per cell.
    void Build(const TilemapComponent& tilemap, const glm::vec2& origin, float tileSizeX, float tileSizeY);

    bool Empty() const { return m_Columns <= 0 || m_Rows <= 0; }
    int Columns() const { return m_Columns; }
    int Rows() const { return m_Rows; }
    glm::vec2 Origin() const { return m_Origin; }
    glm::vec2 TileSize() const { return m_TileSize; }

    bool InBounds(int x, int y) const;
    bool Walkable(int x, int y) const;
    float Cost(int x, int y, const NavPathOptions2D& options) const;
    int Terrain(int x, int y) const;

    bool WorldToCell(const glm::vec2& world, int& x, int& y) const;
    glm::vec2 CellCenter(int x, int y) const;

    std::vector<glm::vec2> FindPath(
        const glm::vec2& startWorld,
        const glm::vec2& goalWorld,
        const NavPathOptions2D& options = {}) const;

private:
    int Index(int x, int y) const { return y * m_Columns + x; }

    int m_Columns = 0;
    int m_Rows = 0;
    glm::vec2 m_Origin{0.0f};
    glm::vec2 m_TileSize{1.0f, 1.0f};
    // 1 = walkable, 0 = blocked.
    std::vector<std::uint8_t> m_Walkable;
    std::vector<int> m_Terrain;
};

// Builds a grid from a scene tilemap (or the first active tilemap when `tilemapEntity` is null).
bool BuildNavGrid2D(const Scene& scene, EntityId tilemapEntity, NavGrid2D& out);

// Advances NavAgent2D components: repath when needed and steer toward waypoints.
void UpdateNavigation2D(Scene& scene, float dt);

}  // namespace hyko

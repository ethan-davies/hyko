#include "hyko/Scene.h"

#include "hyko/ActionMap.h"
#include "hyko/AudioEngine.h"
#include "hyko/EventBus.h"
#include "hyko/Events.h"
#include "hyko/Font.h"
#include "hyko/Camera.h"
#include "hyko/Frustum.h"
#include "hyko/Mesh.h"
#include "hyko/PhysicsWorld3D.h"
#include "hyko/Renderer2D.h"
#include "hyko/Renderer3D.h"
#include "hyko/ResourceManager.h"
#include "hyko/Shader.h"
#include "hyko/Shading.h"
#include "hyko/Sound.h"
#include "hyko/SpriteAsset.h"

#include "scene/SceneDetail.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hyko {
void TilemapComponent::Resize(int newColumns, int newRows) {
    newColumns = std::clamp(newColumns, kMinMapSize, kMaxMapSize);
    newRows = std::clamp(newRows, kMinMapSize, kMaxMapSize);
    if (newColumns == columns && newRows == rows &&
        static_cast<int>(cells.size()) == columns * rows) {
        if (!terrain.empty() && terrain.size() != cells.size()) {
            terrain.resize(cells.size(), -1);
        }
        return;
    }

    std::vector<int> next(static_cast<std::size_t>(newColumns * newRows), -1);
    const bool keepTerrain = !terrain.empty();
    std::vector<int> nextTerrain;
    if (keepTerrain) {
        nextTerrain.assign(static_cast<std::size_t>(newColumns * newRows), -1);
    }
    const int copyColumns = std::min(columns, newColumns);
    const int copyRows = std::min(rows, newRows);
    for (int y = 0; y < copyRows; ++y) {
        for (int x = 0; x < copyColumns; ++x) {
            const std::size_t source = static_cast<std::size_t>(y * columns + x);
            const std::size_t dest = static_cast<std::size_t>(y * newColumns + x);
            if (source < cells.size()) {
                next[dest] = cells[source];
            }
            if (keepTerrain && source < terrain.size()) {
                nextTerrain[dest] = terrain[source];
            }
        }
    }

    columns = newColumns;
    rows = newRows;
    cells = std::move(next);
    if (keepTerrain) {
        terrain = std::move(nextTerrain);
    }
}

int TilemapComponent::Get(int x, int y) const {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return -1;
    }
    const std::size_t index = static_cast<std::size_t>(y * columns + x);
    if (index >= cells.size()) {
        return -1;
    }
    return cells[index];
}

void TilemapComponent::Set(int x, int y, int frame) {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return;
    }
    const std::size_t index = static_cast<std::size_t>(y * columns + x);
    if (index >= cells.size()) {
        return;
    }
    cells[index] = frame;
    if (index < terrain.size()) {
        terrain[index] = -1;
    }
}

int TilemapComponent::TerrainAt(int x, int y) const {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return -1;
    }
    const std::size_t index = static_cast<std::size_t>(y * columns + x);
    if (index >= terrain.size()) {
        return -1;
    }
    return terrain[index];
}

void TilemapComponent::SetTerrainAt(int x, int y, int terrainId) {
    if (x < 0 || y < 0 || x >= columns || y >= rows) {
        return;
    }
    const std::size_t count = static_cast<std::size_t>(columns * rows);
    if (terrain.size() != count) {
        std::vector<int> next(count, -1);
        const std::size_t copy = std::min(terrain.size(), next.size());
        std::copy_n(terrain.begin(), copy, next.begin());
        terrain = std::move(next);
    }
    terrain[static_cast<std::size_t>(y * columns + x)] = terrainId;
}
}  // namespace hyko

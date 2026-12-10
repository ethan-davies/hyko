#include "hyko/TilemapOps.h"

#include <algorithm>
#include <vector>

namespace hyko {
namespace {

struct Cell {
    int x = 0;
    int y = 0;
};

void NormalizeRect(int& x0, int& y0, int& x1, int& y1) {
    if (x1 < x0) {
        std::swap(x0, x1);
    }
    if (y1 < y0) {
        std::swap(y0, y1);
    }
}

bool Inside(const TilemapComponent& map, int x, int y) {
    return x >= 0 && y >= 0 && x < map.columns && y < map.rows;
}

void WriteFrame(TilemapComponent& map, int x, int y, int frame) {
    if (!Inside(map, x, y)) {
        return;
    }
    const std::size_t index = static_cast<std::size_t>(y * map.columns + x);
    if (index < map.cells.size()) {
        map.cells[index] = frame;
    }
}

bool StampReady(std::span<const int> frames, int stampWidth, int stampHeight) {
    return stampWidth > 0 && stampHeight > 0 &&
        frames.size() >= static_cast<std::size_t>(stampWidth * stampHeight);
}

}  // namespace

AutoTileRule MakeDefaultAutoTileRule() {
    AutoTileRule rule;
    for (int mask = 0; mask < 16; ++mask) {
        rule.frames[static_cast<std::size_t>(mask)] = mask;
    }
    return rule;
}

void EnsureTerrain(TilemapComponent& map) {
    const std::size_t count = static_cast<std::size_t>(std::max(map.columns, 0) * std::max(map.rows, 0));
    if (map.terrain.size() == count) {
        return;
    }
    std::vector<int> next(count, -1);
    const std::size_t copy = std::min(map.terrain.size(), next.size());
    std::copy_n(map.terrain.begin(), copy, next.begin());
    map.terrain = std::move(next);
}

void EnsureDefaultAutoTileRule(TilemapComponent& map) {
    if (map.rules.empty()) {
        map.rules.push_back(MakeDefaultAutoTileRule());
    }
    EnsureTerrain(map);
}

void RemoveAutoTileRule(TilemapComponent& map, int index) {
    if (index < 0 || index >= static_cast<int>(map.rules.size())) {
        return;
    }
    map.rules.erase(map.rules.begin() + index);
    for (int& terrain : map.terrain) {
        if (terrain == index) {
            terrain = -1;
        } else if (terrain > index) {
            --terrain;
        }
    }
}

int AutoTileMask(const TilemapComponent& map, int x, int y) {
    const int terrain = map.TerrainAt(x, y);
    if (terrain < 0) {
        return 0;
    }
    int mask = 0;
    if (map.TerrainAt(x, y + 1) == terrain) {
        mask |= kAutoTileNorth;
    }
    if (map.TerrainAt(x + 1, y) == terrain) {
        mask |= kAutoTileEast;
    }
    if (map.TerrainAt(x, y - 1) == terrain) {
        mask |= kAutoTileSouth;
    }
    if (map.TerrainAt(x - 1, y) == terrain) {
        mask |= kAutoTileWest;
    }
    return mask;
}

void ResolveAutoTileCell(TilemapComponent& map, int x, int y) {
    const int terrain = map.TerrainAt(x, y);
    if (terrain < 0 || terrain >= static_cast<int>(map.rules.size()) || !Inside(map, x, y)) {
        return;
    }
    const int frame = map.rules[static_cast<std::size_t>(terrain)].frames[static_cast<std::size_t>(AutoTileMask(map, x, y))];
    WriteFrame(map, x, y, frame);
}

void ResolveAutoTileNeighborhood(TilemapComponent& map, int x, int y) {
    ResolveAutoTileCell(map, x, y);
    ResolveAutoTileCell(map, x, y + 1);
    ResolveAutoTileCell(map, x + 1, y);
    ResolveAutoTileCell(map, x, y - 1);
    ResolveAutoTileCell(map, x - 1, y);
}

void ResolveAutoTileAll(TilemapComponent& map) {
    for (int y = 0; y < map.rows; ++y) {
        for (int x = 0; x < map.columns; ++x) {
            ResolveAutoTileCell(map, x, y);
        }
    }
}

void PaintCell(TilemapComponent& map, int x, int y, int frame) {
    map.Set(x, y, frame);
    ResolveAutoTileNeighborhood(map, x, y);
}

void EraseCell(TilemapComponent& map, int x, int y) {
    PaintCell(map, x, y, -1);
}

void PaintTerrain(TilemapComponent& map, int x, int y, int terrainId) {
    if (!Inside(map, x, y)) {
        return;
    }
    if (terrainId < 0 || terrainId >= static_cast<int>(map.rules.size())) {
        map.Set(x, y, -1);
    } else {
        map.SetTerrainAt(x, y, terrainId);
    }
    ResolveAutoTileNeighborhood(map, x, y);
}

void FillRect(TilemapComponent& map, int x0, int y0, int x1, int y1, int frame) {
    NormalizeRect(x0, y0, x1, y1);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            map.Set(x, y, frame);
        }
    }
    ResolveAutoTileAll(map);
}

void FillRectTerrain(TilemapComponent& map, int x0, int y0, int x1, int y1, int terrainId) {
    NormalizeRect(x0, y0, x1, y1);
    const bool erase = terrainId < 0 || terrainId >= static_cast<int>(map.rules.size());
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (!Inside(map, x, y)) {
                continue;
            }
            if (erase) {
                map.Set(x, y, -1);
            } else {
                map.SetTerrainAt(x, y, terrainId);
            }
        }
    }
    ResolveAutoTileAll(map);
}

void FloodFill(TilemapComponent& map, int x, int y, int frame) {
    if (!Inside(map, x, y)) {
        return;
    }
    const int target = map.Get(x, y);
    if (target == frame) {
        return;
    }
    std::vector<char> seen(static_cast<std::size_t>(map.columns * map.rows), 0);
    std::vector<Cell> stack;
    stack.push_back({x, y});
    while (!stack.empty()) {
        const Cell cell = stack.back();
        stack.pop_back();
        if (!Inside(map, cell.x, cell.y) || map.Get(cell.x, cell.y) != target) {
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(cell.y * map.columns + cell.x);
        if (seen[index] != 0) {
            continue;
        }
        seen[index] = 1;
        map.Set(cell.x, cell.y, frame);
        stack.push_back({cell.x + 1, cell.y});
        stack.push_back({cell.x - 1, cell.y});
        stack.push_back({cell.x, cell.y + 1});
        stack.push_back({cell.x, cell.y - 1});
    }
    ResolveAutoTileAll(map);
}

void FloodFillTerrain(TilemapComponent& map, int x, int y, int terrainId) {
    if (!Inside(map, x, y)) {
        return;
    }
    const int targetTerrain = map.TerrainAt(x, y);
    const int targetFrame = map.Get(x, y);
    const bool matchTerrain = targetTerrain >= 0;
    if (matchTerrain && targetTerrain == terrainId) {
        return;
    }
    if (!matchTerrain && terrainId < 0 && targetFrame < 0) {
        return;
    }
    const bool erase = terrainId < 0 || terrainId >= static_cast<int>(map.rules.size());
    std::vector<char> seen(static_cast<std::size_t>(map.columns * map.rows), 0);
    std::vector<Cell> stack;
    stack.push_back({x, y});
    while (!stack.empty()) {
        const Cell cell = stack.back();
        stack.pop_back();
        if (!Inside(map, cell.x, cell.y)) {
            continue;
        }
        const bool same = matchTerrain ? map.TerrainAt(cell.x, cell.y) == targetTerrain
                                        : map.TerrainAt(cell.x, cell.y) < 0 && map.Get(cell.x, cell.y) == targetFrame;
        if (!same) {
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(cell.y * map.columns + cell.x);
        if (seen[index] != 0) {
            continue;
        }
        seen[index] = 1;
        if (erase) {
            map.Set(cell.x, cell.y, -1);
        } else {
            map.SetTerrainAt(cell.x, cell.y, terrainId);
        }
        stack.push_back({cell.x + 1, cell.y});
        stack.push_back({cell.x - 1, cell.y});
        stack.push_back({cell.x, cell.y + 1});
        stack.push_back({cell.x, cell.y - 1});
    }
    ResolveAutoTileAll(map);
}

void Stamp(
    TilemapComponent& map,
    int anchorX,
    int anchorY,
    std::span<const int> frames,
    int stampWidth,
    int stampHeight) {
    if (!StampReady(frames, stampWidth, stampHeight)) {
        return;
    }
    for (int row = 0; row < stampHeight; ++row) {
        for (int column = 0; column < stampWidth; ++column) {
            const int frame = frames[static_cast<std::size_t>(row * stampWidth + column)];
            map.Set(anchorX + column, anchorY - row, frame);
        }
    }
    ResolveAutoTileAll(map);
}

void FillRectStamp(
    TilemapComponent& map,
    int x0,
    int y0,
    int x1,
    int y1,
    std::span<const int> frames,
    int stampWidth,
    int stampHeight) {
    if (!StampReady(frames, stampWidth, stampHeight)) {
        return;
    }
    NormalizeRect(x0, y0, x1, y1);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const int column = (x - x0) % stampWidth;
            const int row = (y1 - y) % stampHeight;
            const int frame = frames[static_cast<std::size_t>(row * stampWidth + column)];
            map.Set(x, y, frame);
        }
    }
    ResolveAutoTileAll(map);
}

}  // namespace hyko

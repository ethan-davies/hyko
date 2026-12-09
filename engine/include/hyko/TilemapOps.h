#pragma once

#include "hyko/Components.h"

#include <span>

namespace hyko {

// Neighbor bits stored in AutoTileRule::frames.
constexpr int kAutoTileNorth = 1;
constexpr int kAutoTileEast = 2;
constexpr int kAutoTileSouth = 4;
constexpr int kAutoTileWest = 8;

// Frames 0..15, so a mask paints that frame until the user reassigns it.
AutoTileRule MakeDefaultAutoTileRule();

// Grows `terrain` to one entry per cell. New entries are -1. Row order is unchanged.
void EnsureTerrain(TilemapComponent& map);

// Appends the default rule when the map has none, and stores terrain for every cell.
void EnsureDefaultAutoTileRule(TilemapComponent& map);

// Drops a rule and remaps terrain ids that pointed at it or above it.
void RemoveAutoTileRule(TilemapComponent& map, int index);

int AutoTileMask(const TilemapComponent& map, int x, int y);
void ResolveAutoTileCell(TilemapComponent& map, int x, int y);
void ResolveAutoTileNeighborhood(TilemapComponent& map, int x, int y);
void ResolveAutoTileAll(TilemapComponent& map);

// Visual paint. Marks the cell hand-painted and refreshes autotile neighbors.
void PaintCell(TilemapComponent& map, int x, int y, int frame);
void EraseCell(TilemapComponent& map, int x, int y);

// Writes a rule index (or erases when `terrainId` is out of range) and refreshes neighbors.
void PaintTerrain(TilemapComponent& map, int x, int y, int terrainId);

void FillRect(TilemapComponent& map, int x0, int y0, int x1, int y1, int frame);
void FillRectTerrain(TilemapComponent& map, int x0, int y0, int x1, int y1, int terrainId);

// 4-connected. `FloodFill` matches the clicked visual frame.
// `FloodFillTerrain` matches the clicked terrain, or the visual frame when that cell is hand-painted.
void FloodFill(TilemapComponent& map, int x, int y, int frame);
void FloodFillTerrain(TilemapComponent& map, int x, int y, int terrainId);

// `frames` is row-major and row 0 is the top of the stamp.
// The anchor cell receives column 0 of that top row. Cells below it step down in map Y.
void Stamp(
    TilemapComponent& map,
    int anchorX,
    int anchorY,
    std::span<const int> frames,
    int stampWidth,
    int stampHeight);

// Tiles `frames` across the inclusive rectangle. The stamp's top-left sits on the rectangle's top-left.
void FillRectStamp(
    TilemapComponent& map,
    int x0,
    int y0,
    int x1,
    int y1,
    std::span<const int> frames,
    int stampWidth,
    int stampHeight);

}  // namespace hyko

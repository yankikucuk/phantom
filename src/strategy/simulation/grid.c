#include "strategy/simulation/grid.h"

#include "engine/terrain/terrainHeight.h"

#include <stdalign.h>
#include <string.h>

bool gridCreate(Grid* grid, Arena* arena, const GameDefinitions* definitions, uint32_t width,
                uint32_t height, const uint8_t* terrain) {
    *grid = (Grid){.width = width, .height = height};
    size_t cellCount = (size_t)width * height;
    grid->terrain = arenaAllocate(arena, cellCount, 1);
    grid->buildingCover = arenaAllocate(arena, cellCount, 1);
    grid->cornerHeights = arenaAllocate(arena, gridCornerBytes(width, height), alignof(Fixed));
    if (grid->terrain == NULL || grid->buildingCover == NULL || grid->cornerHeights == NULL) {
        return false;
    }
    memcpy(grid->terrain, terrain, cellCount);
    grid->movementClassCount = definitions->movementClassCount;
    for (uint32_t index = 0; index < definitions->movementClassCount; index++) {
        memcpy(grid->costs[index], definitions->movementClasses[index].costs,
               sizeof grid->costs[index]);
        grid->flying[index] = definitions->movementClasses[index].flying;
    }
    return true;
}

size_t gridCornerBytes(uint32_t width, uint32_t height) {
    return ((size_t)width + 1) * ((size_t)height + 1) * sizeof(Fixed);
}

Fixed gridHeightAt(const Grid* grid, Fixed x, Fixed y) {
    return terrainHeightAt(grid->cornerHeights, grid->width, grid->height, x, y);
}

uint32_t gridCell(const Grid* grid, int32_t x, int32_t y) {
    if (x < 0 || y < 0 || (uint32_t)x >= grid->width || (uint32_t)y >= grid->height) {
        return GRID_OUTSIDE;
    }
    return (uint32_t)y * grid->width + (uint32_t)x;
}

uint32_t gridCellAt(const Grid* grid, Fixed x, Fixed y) {
    return gridCell(grid, fixedFloor(x), fixedFloor(y));
}

Fixed gridCost(const Grid* grid, uint8_t movementClass, uint32_t cell) {
    if (cell == GRID_OUTSIDE || movementClass >= grid->movementClassCount ||
        grid->buildingCover[cell] != 0) {
        return 0;
    }
    return grid->costs[movementClass][grid->terrain[cell]];
}

Fixed gridMoveCost(const Grid* grid, uint8_t movementClass, uint32_t cell) {
    if (cell != GRID_OUTSIDE && movementClass < grid->movementClassCount &&
        grid->flying[movementClass]) {
        return FIXED_ONE;
    }
    return gridCost(grid, movementClass, cell);
}

void gridCoverCells(Grid* grid, int32_t x, int32_t y, uint32_t width, uint32_t height,
                    int32_t change) {
    for (int32_t row = y; row < y + (int32_t)height; row++) {
        for (int32_t column = x; column < x + (int32_t)width; column++) {
            uint32_t cell = gridCell(grid, column, row);
            if (cell != GRID_OUTSIDE) {
                grid->buildingCover[cell] = (uint8_t)(grid->buildingCover[cell] + change);
            }
        }
    }
}

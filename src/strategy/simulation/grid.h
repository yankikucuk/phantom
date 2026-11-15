#pragma once

#include "engine/core/arena.h"
#include "engine/core/fixedPoint.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The logic layer of the terrain that movement and route finding read.
 * Every cell has a terrain class and counts the buildings that cover it,
 * and the grid keeps a copy of the movement costs, so it can answer what
 * entering a cell costs for each movement class.
 *
 * Cells are numbered row by row from the southern edge, so the cell at
 * (x, y) has the number y * width + x, and its area runs from x to x + 1
 * and from y to y + 1 in world units.
 */
typedef struct Grid {
    uint32_t width;
    uint32_t height;
    uint8_t* terrain;
    uint8_t* buildingCover;
    /* The heights of the cells' corners, as terrainHeight.h lays them down; zero until set. */
    Fixed* cornerHeights;
    uint32_t movementClassCount;
    Fixed costs[DEFINITIONS_MAX_MOVEMENT_CLASSES][DEFINITIONS_MAX_TERRAIN_CLASSES];
    bool flying[DEFINITIONS_MAX_MOVEMENT_CLASSES];
} Grid;

/* This cell number stands for a place outside the grid. */
static const uint32_t GRID_OUTSIDE = UINT32_MAX;

/*
 * Creates a grid with memory from the arena and copies the terrain
 * classes, whose values must be below the number of terrain classes. It
 * returns false when the arena is too small.
 */
bool gridCreate(Grid* grid, Arena* arena, const GameDefinitions* definitions, uint32_t width,
                uint32_t height, const uint8_t* terrain);

/* Returns the number of the cell that contains the position, or GRID_OUTSIDE. */
uint32_t gridCellAt(const Grid* grid, Fixed x, Fixed y);

/*
 * Returns the number of the cell (x, y), or GRID_OUTSIDE when it lies
 * outside. It is defined here so that the searches, which ask it for every
 * neighbour of every cell, need no call for it.
 */
static inline uint32_t gridCell(const Grid* grid, int32_t x, int32_t y) {
    if (x < 0 || y < 0 || (uint32_t)x >= grid->width || (uint32_t)y >= grid->height) {
        return GRID_OUTSIDE;
    }
    return (uint32_t)y * grid->width + (uint32_t)x;
}

/* Returns the bytes of the corner heights of a grid of the size, which the arena must hold. */
size_t gridCornerBytes(uint32_t width, uint32_t height);

/* Returns the height of the ground at a place, as terrainHeightAt does for the grid's corners. */
Fixed gridHeightAt(const Grid* grid, Fixed x, Fixed y);

/*
 * Returns what entering the cell costs the movement class, where one is
 * the cost of plain ground. Zero means that the class cannot enter it,
 * either because of its terrain or because a building covers it. Like
 * gridCell, it is defined here for the searches.
 */
static inline Fixed gridCost(const Grid* grid, uint8_t movementClass, uint32_t cell) {
    if (cell == GRID_OUTSIDE || movementClass >= grid->movementClassCount ||
        grid->buildingCover[cell] != 0) {
        return 0;
    }
    return grid->costs[movementClass][grid->terrain[cell]];
}

/*
 * Returns what moving into the cell costs the movement class: one for a
 * flying class anywhere on the map, and gridCost for the others. Route
 * finding reads gridCost, so it never works for flying classes, which
 * never search a route; movement and the choice of free cells read this.
 */
Fixed gridMoveCost(const Grid* grid, uint8_t movementClass, uint32_t cell);

/*
 * Adds a building over the rectangle of cells that starts at (x, y), or
 * removes one when the change is negative. Cells outside are ignored.
 */
void gridCoverCells(Grid* grid, int32_t x, int32_t y, uint32_t width, uint32_t height,
                    int32_t change);

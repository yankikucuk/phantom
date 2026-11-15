#include "engine/terrain/terrainShadows.h"

#include "engine/terrain/terrainHeight.h"

#include <stddef.h>

/*
 * The way toward the sun along the ground, per world unit: west and north,
 * as the light (-0.5, 0.6, 0.9) of the terrain shader's slopes falls; and
 * how much the line toward the sun rises per world unit of that way.
 */
static const Fixed TOWARD_SUN_X = -41943;
static const Fixed TOWARD_SUN_Y = 50332;
static const Fixed SUN_RISE = 75497;

/* The way is looked along in steps of half a cell, at most this far. */
static const Fixed LOOK_STEP = FIXED_ONE / 2;
enum {
    MAX_LOOK_STEPS = 128,
};

/* Ground this far above the line toward the sun casts the deepest shadow; less, a lighter one. */
static const Fixed SOFT_EDGE = FIXED_ONE / 2;

static Fixed highestCorner(const Fixed* cornerHeights, uint32_t width, uint32_t height) {
    Fixed highest = 0;
    size_t count = ((size_t)width + 1) * ((size_t)height + 1);
    for (size_t corner = 0; corner < count; corner++) {
        highest = cornerHeights[corner] > highest ? cornerHeights[corner] : highest;
    }
    return highest;
}

/* Returns how deep the corner's shadow is, from 0 in full sun to FIXED_ONE. */
static Fixed shadowDepth(const Fixed* cornerHeights, uint32_t width, uint32_t height,
                         uint32_t column, uint32_t row, Fixed highest) {
    Fixed x = fixedFromInt((int32_t)column);
    Fixed y = fixedFromInt((int32_t)row);
    Fixed base = cornerHeights[(size_t)row * (width + 1) + column];
    Fixed deepest = 0;
    for (int32_t step = 1; step <= MAX_LOOK_STEPS; step++) {
        Fixed along = LOOK_STEP * step;
        Fixed line = base + fixedMultiply(SUN_RISE, along);
        if (line > highest) {
            break;
        }
        Fixed placeX = x + fixedMultiply(TOWARD_SUN_X, along);
        Fixed placeY = y + fixedMultiply(TOWARD_SUN_Y, along);
        if (placeX < 0 || placeY < 0 || placeX > fixedFromInt((int32_t)width) ||
            placeY > fixedFromInt((int32_t)height)) {
            break;
        }
        Fixed above = terrainHeightAt(cornerHeights, width, height, placeX, placeY) - line;
        if (above > 0) {
            Fixed depth = above >= SOFT_EDGE ? FIXED_ONE : fixedDivide(above, SOFT_EDGE);
            deepest = depth > deepest ? depth : deepest;
            if (deepest == FIXED_ONE) {
                break;
            }
        }
    }
    return deepest;
}

/* Lights the corners of the rectangle, given by its first and last column and row. */
static void lightCorners(const Fixed* cornerHeights, uint32_t width, uint32_t height,
                         uint32_t firstColumn, uint32_t lastColumn, uint32_t firstRow,
                         uint32_t lastRow, uint8_t* light) {
    Fixed highest = highestCorner(cornerHeights, width, height);
    int32_t range = TERRAIN_SHADOW_LIT - TERRAIN_SHADOW_DARKEST;
    for (uint32_t row = firstRow; row <= lastRow; row++) {
        for (uint32_t column = firstColumn; column <= lastColumn; column++) {
            Fixed depth = shadowDepth(cornerHeights, width, height, column, row, highest);
            int32_t darkening = (int32_t)(((int64_t)depth * range) >> FIXED_FRACTION_BITS);
            light[(size_t)row * (width + 1) + column] = (uint8_t)(TERRAIN_SHADOW_LIT - darkening);
        }
    }
}

void terrainCastShadows(const Fixed* cornerHeights, uint32_t width, uint32_t height,
                        uint8_t* light) {
    lightCorners(cornerHeights, width, height, 0, width, 0, height, light);
}

void terrainRecastShadows(const Fixed* cornerHeights, uint32_t width, uint32_t height,
                          uint32_t left, uint32_t bottom, uint32_t columns, uint32_t rows,
                          uint8_t* light) {
    /* A corner looks west and north toward the sun, so a change shades corners east and south. */
    Fixed reach = LOOK_STEP * MAX_LOOK_STEPS;
    uint32_t east = (uint32_t)fixedFloor(fixedMultiply(-TOWARD_SUN_X, reach)) + 1;
    uint32_t south = (uint32_t)fixedFloor(fixedMultiply(TOWARD_SUN_Y, reach)) + 1;
    uint32_t lastColumn = left + columns + east;
    uint32_t firstRow = bottom > south ? bottom - south : 0;
    uint32_t lastRow = bottom + rows;
    lightCorners(cornerHeights, width, height, left, lastColumn > width ? width : lastColumn,
                 firstRow, lastRow > height ? height : lastRow, light);
}

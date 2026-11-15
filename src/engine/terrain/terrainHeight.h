#pragma once

#include "engine/core/fixedPoint.h"

#include <stdint.h>

/*
 * The height of the ground at a place, from the heights at the corners of
 * the cells, as terrain.md lays them down: (width + 1) * (height + 1)
 * corners, row by row from the southern edge. Inside a cell the height is
 * blended between its four corners, first along x, then along y, all in
 * fixed point, so the simulation, the editor and the renderer agree on it.
 * Places beyond the map take the height at its nearest edge.
 */
Fixed terrainHeightAt(const Fixed* cornerHeights, uint32_t width, uint32_t height, Fixed x,
                      Fixed y);

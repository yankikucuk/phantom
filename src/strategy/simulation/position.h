#pragma once

#include "engine/core/fixedPoint.h"

/*
 * A position in world units, where one world unit is one cell. The x axis
 * points east and the y axis points north. The z axis points up, and it
 * stays at the terrain height, which is zero on the flat maps of today.
 */
typedef struct WorldPosition {
    Fixed x;
    Fixed y;
    Fixed z;
} WorldPosition;

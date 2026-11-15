#pragma once

#include "engine/core/fixedPoint.h"

#include <stdint.h>

/*
 * The shadows that hills cast on the ground, for drawing alone. The sun
 * shines from the north-west, high in the sky, the direction in which the
 * terrain shader shades slopes. Every corner of the cells looks toward the
 * sun along the ground: where higher ground rises above that line, the
 * corner lies in shadow, softly toward the shadow's edge. All in fixed
 * point, so every machine draws the same shadows.
 */

enum {
    /* The light of a corner in full sun, and in the deepest shadow. */
    TERRAIN_SHADOW_LIT = 255,
    TERRAIN_SHADOW_DARKEST = 150,
};

/*
 * Writes the light of every corner, (width + 1) * (height + 1) of them row
 * by row from the southern edge as the corner heights lie, from
 * TERRAIN_SHADOW_DARKEST in deep shadow to TERRAIN_SHADOW_LIT in full sun.
 * A flat map is lit everywhere.
 */
void terrainCastShadows(const Fixed* cornerHeights, uint32_t width, uint32_t height,
                        uint8_t* light);

/*
 * Lights again the corners whose shadows a change of the heights in the
 * rectangle of cells may have moved: the corners of the rectangle and
 * those that look toward the sun across it, east and south of it, as far
 * as a shadow reaches. The rest of the light keeps its values.
 */
void terrainRecastShadows(const Fixed* cornerHeights, uint32_t width, uint32_t height,
                          uint32_t left, uint32_t bottom, uint32_t columns, uint32_t rows,
                          uint8_t* light);

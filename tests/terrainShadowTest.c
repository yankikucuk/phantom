/*
 * Tests the shadows that hills cast: a flat map is lit everywhere; a wall
 * of high ground across the middle shades the ground east and south of it,
 * away from the sun in the north-west, and leaves the ground before it in
 * the sun; and relighting the part of the map that a change shades gives
 * the light that casting every shadow anew gives.
 */

#include "check.h"
#include "engine/terrain/terrainShadows.h"

#include <stdlib.h>
#include <string.h>

enum {
    EDGE = 32,
    CORNERS = (EDGE + 1) * (EDGE + 1),
};

static Fixed heights[CORNERS];
static uint8_t light[CORNERS];
static uint8_t again[CORNERS];

static uint8_t lightAt(const uint8_t* corners, uint32_t column, uint32_t row) {
    return corners[row * (EDGE + 1) + column];
}

int main(void) {
    terrainCastShadows(heights, EDGE, EDGE, light);
    for (uint32_t corner = 0; corner < CORNERS; corner++) {
        CHECK(light[corner] == TERRAIN_SHADOW_LIT);
    }

    /* A wall three units high along the column 16 casts its shadow east, away from the sun. */
    for (uint32_t row = 0; row <= EDGE; row++) {
        heights[row * (EDGE + 1) + 16] = 3 * FIXED_ONE;
    }
    terrainCastShadows(heights, EDGE, EDGE, light);
    CHECK(lightAt(light, 17, 20) == TERRAIN_SHADOW_DARKEST);
    CHECK(lightAt(light, 14, 20) == TERRAIN_SHADOW_LIT);
    CHECK(lightAt(light, 28, 20) == TERRAIN_SHADOW_LIT);
    CHECK(lightAt(light, 16, 20) == TERRAIN_SHADOW_LIT);

    /* A hill raised in a corner relights only what it shades, as a whole cast would. */
    memcpy(again, light, sizeof light);
    for (uint32_t row = 26; row <= 28; row++) {
        for (uint32_t column = 4; column <= 6; column++) {
            heights[row * (EDGE + 1) + column] = 2 * FIXED_ONE;
        }
    }
    terrainRecastShadows(heights, EDGE, EDGE, 4, 26, 2, 2, again);
    terrainCastShadows(heights, EDGE, EDGE, light);
    CHECK(memcmp(again, light, sizeof light) == 0);
    CHECK(lightAt(light, 7, 25) < TERRAIN_SHADOW_LIT);
    return EXIT_SUCCESS;
}

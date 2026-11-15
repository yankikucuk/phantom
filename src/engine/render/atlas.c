#include "engine/render/atlas.h"

#include <math.h>
#include <stdlib.h>

/*
 * The atlas is 64 by 32 pixels: the disc fills the left square, the dot
 * sits to its right, and two small white blocks follow, the first plain
 * and the second owned.
 */
enum {
    ATLAS_WIDTH = 64,
    ATLAS_HEIGHT = 32,
    DISC_SIZE = 32,
    DOT_LEFT = 32,
    DOT_SIZE = 16,
    BLOCK_TOP = 16,
    PLAIN_LEFT = 32,
    OWNED_LEFT = 40,
    BLOCK_SIZE = 8,
    BYTES_PER_PIXEL = 4,
};

/* The disc's rim is this many atlas pixels wide and this dark. */
static const float RIM_WIDTH = 2.5F;
static const float RIM_SHADE = 0.07F;

static float clampUnit(float value) {
    return fminf(fmaxf(value, 0.0F), 1.0F);
}

/* Writes one premultiplied pixel of the colour image and its mask. */
static void setPixel(Atlas* atlas, int x, int y, float shade, float alpha, float mask) {
    size_t offset = ((size_t)y * ATLAS_WIDTH + (size_t)x) * BYTES_PER_PIXEL;
    uint8_t value = (uint8_t)lroundf(shade * alpha * 255.0F);
    uint8_t* color = atlas->colors.pixels + offset;
    color[0] = value;
    color[1] = value;
    color[2] = value;
    color[3] = (uint8_t)lroundf(alpha * 255.0F);
    uint8_t* maskPixel = atlas->masks.pixels + offset;
    maskPixel[0] = (uint8_t)lroundf(mask * 255.0F);
    maskPixel[3] = 255;
}

/*
 * Draws a round shape into the square at (left, top). The edge covers a
 * pixel in proportion to how far the pixel's centre lies inside, which
 * gives the soft edge. With a rim, the outer ring is dark and unmasked,
 * and the inside is white and masked.
 */
static void drawRound(Atlas* atlas, int left, int top, int size, bool withRim) {
    float radius = (float)size / 2.0F - 0.5F;
    float centre = (float)size / 2.0F;
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            float offsetX = (float)x + 0.5F - centre;
            float offsetY = (float)y + 0.5F - centre;
            float distance = sqrtf(offsetX * offsetX + offsetY * offsetY);
            float coverage = clampUnit(radius - distance + 0.5F);
            float inside = withRim ? clampUnit(radius - RIM_WIDTH - distance + 0.5F) : 0.0F;
            float shade = withRim ? RIM_SHADE + (1.0F - RIM_SHADE) * inside : 1.0F;
            setPixel(atlas, left + x, top + y, shade, coverage, inside);
        }
    }
}

static void drawBlock(Atlas* atlas, int left, float mask) {
    for (int y = BLOCK_TOP; y < BLOCK_TOP + BLOCK_SIZE; y++) {
        for (int x = left; x < left + BLOCK_SIZE; x++) {
            setPixel(atlas, x, y, 1.0F, 1.0F, mask);
        }
    }
}

static AtlasRegion regionOf(int left, int top, int size) {
    return (AtlasRegion){
        (float)left / ATLAS_WIDTH,
        (float)top / ATLAS_HEIGHT,
        (float)(left + size) / ATLAS_WIDTH,
        (float)(top + size) / ATLAS_HEIGHT,
    };
}

/* A plain block is sampled only at its centre, so its edges never bleed into a quad. */
static AtlasRegion blockCentre(int left) {
    float u = ((float)left + BLOCK_SIZE / 2.0F) / ATLAS_WIDTH;
    float v = ((float)BLOCK_TOP + BLOCK_SIZE / 2.0F) / ATLAS_HEIGHT;
    return (AtlasRegion){u, v, u, v};
}

bool atlasGenerate(Atlas* atlas) {
    size_t size = (size_t)ATLAS_WIDTH * ATLAS_HEIGHT * BYTES_PER_PIXEL;
    *atlas = (Atlas){
        .colors = {calloc(size, 1), ATLAS_WIDTH, ATLAS_HEIGHT},
        .masks = {calloc(size, 1), ATLAS_WIDTH, ATLAS_HEIGHT},
    };
    if (atlas->colors.pixels == NULL || atlas->masks.pixels == NULL) {
        atlasRelease(atlas);
        return false;
    }
    drawRound(atlas, 0, 0, DISC_SIZE, true);
    drawRound(atlas, DOT_LEFT, 0, DOT_SIZE, false);
    drawBlock(atlas, PLAIN_LEFT, 0.0F);
    drawBlock(atlas, OWNED_LEFT, 1.0F);
    atlas->disc = regionOf(0, 0, DISC_SIZE);
    atlas->dot = regionOf(DOT_LEFT, 0, DOT_SIZE);
    atlas->plain = blockCentre(PLAIN_LEFT);
    atlas->owned = blockCentre(OWNED_LEFT);
    return true;
}

void atlasRelease(Atlas* atlas) {
    graphicsFreeImage(&atlas->colors);
    graphicsFreeImage(&atlas->masks);
}

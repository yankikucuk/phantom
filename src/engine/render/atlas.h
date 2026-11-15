#pragma once

#include "engine/platform/graphics.h"
#include "engine/render/spriteBatch.h"

#include <stdbool.h>

/*
 * The placeholder atlas holds the plain shapes that a scene draws when it
 * has no sprite for something, and for bars, frames, markers and lines. It
 * is generated when the renderer starts and has the same two layers as the
 * packed sprite pages: premultiplied colours, and a mask whose red channel
 * marks the parts that take a player's colour.
 */
typedef struct Atlas {
    GraphicsImage colors;
    GraphicsImage masks;
    /* A white region that keeps its tint. */
    AtlasRegion plain;
    /* A white region that takes the player's colour. */
    AtlasRegion owned;
    /* A disc in the player's colour with a dark rim and a soft edge. */
    AtlasRegion disc;
    /* A soft white dot without a rim, which keeps its tint. */
    AtlasRegion dot;
} Atlas;

/*
 * Draws the atlas images and writes their regions. It returns false when
 * memory runs out. The atlas owns its images until atlasRelease.
 */
bool atlasGenerate(Atlas* atlas);

/* Frees the images of the atlas. */
void atlasRelease(Atlas* atlas);

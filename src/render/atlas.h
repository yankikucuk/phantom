#pragma once

#include "platform/graphics.h"
#include "render/spriteBatch.h"

#include <stdbool.h>

/*
 * The placeholder atlas draws the entities that have no sprite, and the
 * health bars, selection frames, markers and shot lines. It is generated
 * when the renderer starts and has the same two layers as the packed
 * sprite pages: premultiplied colours, and a mask whose red channel marks
 * the parts that take the owner's colour. Vehicle bodies and buildings are
 * drawn as projected shapes in its plain regions, and infantry as its disc.
 */
typedef struct Atlas {
    GraphicsImage colors;
    GraphicsImage masks;
    /* A white region that keeps its tint. */
    AtlasRegion plain;
    /* A white region that takes the owner's colour. */
    AtlasRegion owned;
    /* A disc in the owner's colour with a dark rim and a soft edge. */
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

#pragma once

#include "engine/platform/graphics.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A sprite batch collects the quads of one frame on the processor, so the
 * graphics card draws them all with a single call. A quad has four
 * corners in window coordinates, a region of the atlas, a tint that
 * multiplies its colour and carries its alpha, and the colour that
 * replaces the masked part of the atlas. Quads are drawn in the order in
 * which they were added, so later quads cover earlier ones.
 */

/* A screen point is measured in pixels from the top left corner of the view. */
typedef struct ScreenPoint {
    float x;
    float y;
} ScreenPoint;

/* A colour with straight alpha, as the renderer writes colours. */
typedef struct Color {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;
} Color;

/* A rectangle of the atlas in texture coordinates, which run from 0 to 1. */
typedef struct AtlasRegion {
    float left;
    float top;
    float right;
    float bottom;
} AtlasRegion;

/*
 * The batch also records which atlas each run of quads samples, as a list
 * of draws, so a frame can mix the sprite atlases with the placeholder
 * atlas and still be drawn in its order.
 */
typedef struct SpriteBatch {
    bool lit;
    /* Whether the quads added now are shadows, which gather in the frame's shadow mask. */
    bool shadows;
    GraphicsVertex* vertices;
    uint32_t quadCount;
    /* The room for quads and for draws, which grow when a frame needs more. */
    uint32_t capacity;
    GraphicsDraw* draws;
    uint32_t drawCount;
    uint32_t drawCapacity;
} SpriteBatch;

/*
 * Takes the memory for the given number of quads, the room that an
 * ordinary frame needs. A frame that needs more makes the batch grow, up to
 * about a million quads; quads beyond that are left out. It returns false
 * when memory runs out. The batch owns its memory until spriteBatchDestroy.
 */
bool spriteBatchCreate(SpriteBatch* batch, uint32_t capacity);

/* Frees the memory of the batch. */
void spriteBatchDestroy(SpriteBatch* batch);

/* Empties the batch for the next frame. */
void spriteBatchClear(SpriteBatch* batch);

/*
 * Makes the quads added from now on sample the given textures. A quad
 * added before any textures were chosen is dropped.
 */
void spriteBatchUseTextures(SpriteBatch* batch, const GraphicsTexture* colors,
                            const GraphicsTexture* masks);

/*
 * Makes the quads added from now on sample the four layers of a sprite
 * sheet's page: colours, mask, normals and glow, the last two of which
 * may be NULL.
 */
void spriteBatchUseLayers(SpriteBatch* batch, const GraphicsTexture* colors,
                          const GraphicsTexture* masks, const GraphicsTexture* normals,
                          const GraphicsTexture* emissions);

/*
 * Makes the frame's lighting fall on the quads added from now on, or not:
 * the world is lit and the panels over it are not. A new batch is unlit.
 */
void spriteBatchSetLit(SpriteBatch* batch, bool lit);

/*
 * Makes the quads added from now on shadows: they gather in the frame's
 * shadow mask, where each pixel keeps the strongest of the shadows that
 * fall on it, instead of darkening the picture one after the other. The
 * shadows reach the picture at spriteBatchEndShadows.
 */
void spriteBatchBeginShadows(SpriteBatch* batch);

/*
 * Ends the shadows and lays the shadow mask over the picture at this place
 * of the order, with one quad over the whole view of the given size in
 * window coordinates. Later quads are pictures again.
 */
void spriteBatchEndShadows(SpriteBatch* batch, float viewWidth, float viewHeight);

/*
 * Makes the quads added from now on show the picture of the video, with
 * texture coordinates from 0 to 1 across it.
 */
void spriteBatchUseVideo(SpriteBatch* batch, const GraphicsVideo* video);

/*
 * Makes the quads added from now on draw glyphs from a single-channel
 * atlas through the text shader: white whose alpha is the coverage,
 * multiplied by each quad's tint. The owner's colour plays no part.
 */
void spriteBatchUseCoverage(SpriteBatch* batch, const GraphicsTexture* coverage);

/*
 * Adds a quad whose corners are given clockwise from the one that shows
 * the region's top left. A triangle is a quad whose last two corners are
 * the same. A full batch drops further quads.
 */
void spriteBatchAddQuad(SpriteBatch* batch, const ScreenPoint corners[4], AtlasRegion region,
                        Color tint, Color owner);

/*
 * Adds a quad as spriteBatchAddQuad does, with a tint for each corner in
 * the same order; the graphics card blends the tints across the quad.
 */
void spriteBatchAddShadedQuad(SpriteBatch* batch, const ScreenPoint corners[4], AtlasRegion region,
                              const Color tints[4], Color owner);

/* Adds a quad that is an upright rectangle on the screen. */
void spriteBatchAddRectangle(SpriteBatch* batch, float left, float top, float width, float height,
                             AtlasRegion region, Color tint, Color owner);

/* Adds a line of the given thickness, drawn in the region, which should be a plain one. */
void spriteBatchAddLine(SpriteBatch* batch, ScreenPoint from, ScreenPoint to, float thickness,
                        AtlasRegion region, Color tint);

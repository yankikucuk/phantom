#include "engine/render/spriteBatch.h"

#include <math.h>
#include <stdlib.h>

enum {
    CORNERS_PER_QUAD = 4,
    /*
     * A batch grows past its first capacity, by doubling, up to this many
     * quads: enough for every cell of the largest map in view at once with
     * its fog, its classes and its fields (about 200 MB at the most). Quads
     * beyond it are left out.
     */
    LARGEST_QUAD_CAPACITY = 1U << 20U,
};

/* Lines shorter than this many pixels have no direction and are left out. */
static const float SHORTEST_LINE = 0.001F;

bool spriteBatchCreate(SpriteBatch* batch, uint32_t capacity) {
    *batch = (SpriteBatch){0};
    capacity = capacity > 0 ? capacity : 1;
    batch->vertices = malloc(sizeof(GraphicsVertex) * CORNERS_PER_QUAD * capacity);
    batch->draws = malloc(sizeof(GraphicsDraw) * capacity);
    if (batch->vertices == NULL || batch->draws == NULL) {
        spriteBatchDestroy(batch);
        return false;
    }
    batch->capacity = capacity;
    batch->drawCapacity = capacity;
    return true;
}

/* Doubles the room for quads, up to the largest capacity; it returns false when it cannot. */
static bool growQuads(SpriteBatch* batch) {
    if (batch->capacity >= LARGEST_QUAD_CAPACITY) {
        return false;
    }
    uint32_t capacity =
        batch->capacity * 2 < LARGEST_QUAD_CAPACITY ? batch->capacity * 2 : LARGEST_QUAD_CAPACITY;
    GraphicsVertex* vertices =
        realloc(batch->vertices, sizeof(GraphicsVertex) * CORNERS_PER_QUAD * capacity);
    if (vertices == NULL) {
        return false;
    }
    batch->vertices = vertices;
    batch->capacity = capacity;
    return true;
}

/*
 * Doubles the room for draws. Every quad may start a draw of its own, so
 * there are never more draws than the largest number of quads.
 */
static bool growDraws(SpriteBatch* batch) {
    if (batch->drawCapacity >= LARGEST_QUAD_CAPACITY) {
        return false;
    }
    uint32_t doubled = batch->drawCapacity > 0 ? batch->drawCapacity * 2 : 1;
    uint32_t capacity = doubled < LARGEST_QUAD_CAPACITY ? doubled : LARGEST_QUAD_CAPACITY;
    GraphicsDraw* draws = realloc(batch->draws, sizeof(GraphicsDraw) * capacity);
    if (draws == NULL) {
        return false;
    }
    batch->draws = draws;
    batch->drawCapacity = capacity;
    return true;
}

void spriteBatchDestroy(SpriteBatch* batch) {
    free(batch->vertices);
    free(batch->draws);
    *batch = (SpriteBatch){0};
}

void spriteBatchClear(SpriteBatch* batch) {
    batch->quadCount = 0;
    batch->drawCount = 0;
    batch->lit = false;
    batch->shadows = false;
}

/* Makes room for one more draw; it returns false when the batch cannot grow. */
static bool roomForDraw(SpriteBatch* batch) {
    while (batch->drawCount >= batch->drawCapacity) {
        if (!growDraws(batch)) {
            return false;
        }
    }
    return true;
}

/* Makes room for one more quad; it returns false when the batch cannot grow. */
static bool roomForQuad(SpriteBatch* batch) {
    while (batch->quadCount >= batch->capacity) {
        if (!growQuads(batch)) {
            return false;
        }
    }
    return true;
}

/* Makes the quads added from now on use the textures or the video of the draw. */
static void useDraw(SpriteBatch* batch, GraphicsDraw wanted) {
    wanted.lit = batch->lit;
    if (batch->shadows && wanted.kind == GRAPHICS_RUN_PICTURE) {
        wanted.kind = GRAPHICS_RUN_SHADOW;
    }
    GraphicsDraw* last = batch->drawCount > 0 ? &batch->draws[batch->drawCount - 1] : NULL;
    if (last != NULL && last->colors == wanted.colors && last->masks == wanted.masks &&
        last->normals == wanted.normals && last->emissions == wanted.emissions &&
        last->lit == wanted.lit && last->video == wanted.video &&
        last->coverage == wanted.coverage && last->kind == wanted.kind) {
        return;
    }
    wanted.firstQuad = batch->quadCount;
    wanted.quadCount = 0;
    /* A draw that has no quads yet simply takes the new textures. */
    if (last != NULL && last->quadCount == 0) {
        *last = wanted;
        return;
    }
    if (batch->draws != NULL && roomForDraw(batch)) {
        batch->draws[batch->drawCount++] = wanted;
    }
}

void spriteBatchUseTextures(SpriteBatch* batch, const GraphicsTexture* colors,
                            const GraphicsTexture* masks) {
    useDraw(batch, (GraphicsDraw){.colors = colors, .masks = masks});
}

void spriteBatchUseLayers(SpriteBatch* batch, const GraphicsTexture* colors,
                          const GraphicsTexture* masks, const GraphicsTexture* normals,
                          const GraphicsTexture* emissions) {
    useDraw(batch,
            (GraphicsDraw){
                .colors = colors, .masks = masks, .normals = normals, .emissions = emissions});
}

void spriteBatchSetLit(SpriteBatch* batch, bool lit) {
    if (batch->lit == lit) {
        return;
    }
    batch->lit = lit;
    /* The last run goes on with its textures under the new lighting. */
    if (batch->drawCount > 0) {
        useDraw(batch, batch->draws[batch->drawCount - 1]);
    }
}

void spriteBatchBeginShadows(SpriteBatch* batch) {
    batch->shadows = true;
    if (batch->drawCount > 0) {
        useDraw(batch, batch->draws[batch->drawCount - 1]);
    }
}

void spriteBatchEndShadows(SpriteBatch* batch, float viewWidth, float viewHeight) {
    batch->shadows = false;
    GraphicsDraw previous =
        batch->drawCount > 0 ? batch->draws[batch->drawCount - 1] : (GraphicsDraw){0};
    useDraw(batch, (GraphicsDraw){.kind = GRAPHICS_RUN_SHADOW_OVERLAY});
    spriteBatchAddRectangle(batch, 0.0F, 0.0F, viewWidth, viewHeight, (AtlasRegion){0, 0, 1, 1},
                            (Color){255, 255, 255, 255}, (Color){255, 255, 255, 255});
    /* The quads after the shadows go on with the textures they had before. */
    previous.kind = GRAPHICS_RUN_PICTURE;
    useDraw(batch, previous);
}

void spriteBatchUseVideo(SpriteBatch* batch, const GraphicsVideo* video) {
    useDraw(batch, (GraphicsDraw){.video = video});
}

void spriteBatchUseCoverage(SpriteBatch* batch, const GraphicsTexture* coverage) {
    useDraw(batch, (GraphicsDraw){.coverage = coverage});
}

static GraphicsVertex makeVertex(ScreenPoint corner, float u, float v, Color tint, Color owner) {
    return (GraphicsVertex){
        .x = corner.x,
        .y = corner.y,
        .u = u,
        .v = v,
        .tint = {tint.red, tint.green, tint.blue, tint.alpha},
        .owner = {owner.red, owner.green, owner.blue, owner.alpha},
    };
}

void spriteBatchAddShadedQuad(SpriteBatch* batch, const ScreenPoint corners[4], AtlasRegion region,
                              const Color tints[4], Color owner) {
    if (batch->drawCount == 0 || !roomForQuad(batch)) {
        return;
    }
    GraphicsVertex* vertex = batch->vertices + (size_t)batch->quadCount * CORNERS_PER_QUAD;
    vertex[0] = makeVertex(corners[0], region.left, region.top, tints[0], owner);
    vertex[1] = makeVertex(corners[1], region.right, region.top, tints[1], owner);
    vertex[2] = makeVertex(corners[2], region.right, region.bottom, tints[2], owner);
    vertex[3] = makeVertex(corners[3], region.left, region.bottom, tints[3], owner);
    batch->quadCount++;
    batch->draws[batch->drawCount - 1].quadCount++;
}

void spriteBatchAddQuad(SpriteBatch* batch, const ScreenPoint corners[4], AtlasRegion region,
                        Color tint, Color owner) {
    Color tints[CORNERS_PER_QUAD] = {tint, tint, tint, tint};
    spriteBatchAddShadedQuad(batch, corners, region, tints, owner);
}

void spriteBatchAddRectangle(SpriteBatch* batch, float left, float top, float width, float height,
                             AtlasRegion region, Color tint, Color owner) {
    ScreenPoint corners[CORNERS_PER_QUAD] = {
        {left, top},
        {left + width, top},
        {left + width, top + height},
        {left, top + height},
    };
    spriteBatchAddQuad(batch, corners, region, tint, owner);
}

void spriteBatchAddLine(SpriteBatch* batch, ScreenPoint from, ScreenPoint to, float thickness,
                        AtlasRegion region, Color tint) {
    float deltaX = to.x - from.x;
    float deltaY = to.y - from.y;
    float length = sqrtf(deltaX * deltaX + deltaY * deltaY);
    if (length < SHORTEST_LINE) {
        return;
    }
    /* The line is a thin rectangle along its direction. */
    float sideX = -deltaY / length * thickness / 2.0F;
    float sideY = deltaX / length * thickness / 2.0F;
    ScreenPoint corners[CORNERS_PER_QUAD] = {
        {from.x + sideX, from.y + sideY},
        {to.x + sideX, to.y + sideY},
        {to.x - sideX, to.y - sideY},
        {from.x - sideX, from.y - sideY},
    };
    spriteBatchAddQuad(batch, corners, region, tint, tint);
}

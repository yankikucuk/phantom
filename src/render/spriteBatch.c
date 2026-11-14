#include "render/spriteBatch.h"

#include <math.h>
#include <stdlib.h>

enum {
    CORNERS_PER_QUAD = 4,
};

/* Lines shorter than this many pixels have no direction and are left out. */
static const float SHORTEST_LINE = 0.001F;

bool spriteBatchCreate(SpriteBatch* batch, uint32_t capacity) {
    *batch = (SpriteBatch){0};
    batch->vertices = malloc(sizeof(GraphicsVertex) * CORNERS_PER_QUAD * capacity);
    if (batch->vertices == NULL) {
        return false;
    }
    batch->capacity = capacity;
    return true;
}

void spriteBatchDestroy(SpriteBatch* batch) {
    free(batch->vertices);
    *batch = (SpriteBatch){0};
}

void spriteBatchClear(SpriteBatch* batch) {
    batch->quadCount = 0;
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

void spriteBatchAddQuad(SpriteBatch* batch, const ScreenPoint corners[4], AtlasRegion region,
                        Color tint, Color owner) {
    if (batch->quadCount == batch->capacity) {
        return;
    }
    GraphicsVertex* vertex = batch->vertices + (size_t)batch->quadCount * CORNERS_PER_QUAD;
    vertex[0] = makeVertex(corners[0], region.left, region.top, tint, owner);
    vertex[1] = makeVertex(corners[1], region.right, region.top, tint, owner);
    vertex[2] = makeVertex(corners[2], region.right, region.bottom, tint, owner);
    vertex[3] = makeVertex(corners[3], region.left, region.bottom, tint, owner);
    batch->quadCount++;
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

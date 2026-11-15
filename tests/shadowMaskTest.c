/*
 * Tests the shadow mask of the graphics layer on the graphics card. Two
 * shadows of half strength overlap on a white ground: where they overlap
 * the ground must be darkened once, to half its light, as where only one
 * falls, and not twice, to a quarter, which is what drawing one shadow
 * after the other would give. The shadows must not reach beyond their
 * quads, and a later frame without shadows must not show those of the
 * frame before. This is what lets a turret's shadow turn over its hull's,
 * as docs/decisions/tenthMilestoneArt.md describes.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/spriteBatch.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    SKIPPED = 77,
    SIZE = 64,
    /* The shadows' strength, about half of full darkness. */
    SHADOW_ALPHA = 128,
};

static const Color WHITE = {255, 255, 255, 255};
static const AtlasRegion WHOLE = {0.0F, 0.0F, 1.0F, 1.0F};

/* Uploads a texture of one pixel of the colour, premultiplied as the atlases are. */
static GraphicsTexture* pixelTexture(Platform* platform, uint8_t value, uint8_t alpha) {
    uint8_t pixel[4] = {value, value, value, alpha};
    GraphicsImage image = {pixel, 1, 1};
    GraphicsTexture* texture = graphicsCreateTexture(platform, &image);
    CHECK(texture != NULL);
    return texture;
}

/* Draws the batch over the whole offscreen target and reads the picture back. */
static void drawBatch(Platform* platform, const SpriteBatch* batch, GraphicsImage* picture) {
    GraphicsFrame frame = {
        .viewWidth = SIZE,
        .viewHeight = SIZE,
        .mapWidth = SIZE,
        .mapHeight = SIZE,
        .vertices = batch->vertices,
        .quadCount = batch->quadCount,
        .draws = batch->draws,
        .drawCount = batch->drawCount,
        .lighting = {.ambient = {1.0F, 1.0F, 1.0F}},
    };
    graphicsDrawFrame(platform, &frame);
    CHECK(graphicsReadFrame(platform, picture));
}

static int redAt(const GraphicsImage* picture, int x, int y) {
    return picture->pixels[((size_t)y * (size_t)picture->width + (size_t)x) * 4];
}

int main(void) {
    Platform* platform = platformCreateOffscreen(SIZE, SIZE);
    if (platform == NULL) {
        fprintf(stderr, "shadowMaskTest: no graphics card is available, so the test is skipped\n");
        return SKIPPED;
    }
    GraphicsTexture* ground = pixelTexture(platform, 255, 255);
    GraphicsTexture* shadow = pixelTexture(platform, 0, SHADOW_ALPHA);
    GraphicsTexture* noMask = pixelTexture(platform, 0, 255);
    SpriteBatch batch;
    CHECK(spriteBatchCreate(&batch, 16));

    /* A white ground, two overlapping shadows, and a white square drawn after them. */
    spriteBatchUseTextures(&batch, ground, noMask);
    spriteBatchAddRectangle(&batch, 0.0F, 0.0F, SIZE, SIZE, WHOLE, WHITE, WHITE);
    spriteBatchBeginShadows(&batch);
    spriteBatchUseTextures(&batch, shadow, noMask);
    spriteBatchAddRectangle(&batch, 8.0F, 8.0F, 32.0F, 32.0F, WHOLE, WHITE, WHITE);
    spriteBatchAddRectangle(&batch, 24.0F, 24.0F, 32.0F, 32.0F, WHOLE, WHITE, WHITE);
    spriteBatchEndShadows(&batch, SIZE, SIZE);
    spriteBatchUseTextures(&batch, ground, noMask);
    spriteBatchAddRectangle(&batch, 48.0F, 0.0F, 8.0F, 8.0F, WHOLE, WHITE, WHITE);
    GraphicsImage picture;
    drawBatch(platform, &batch, &picture);
    int open = redAt(&picture, 2, 60);
    int single = redAt(&picture, 12, 12);
    int overlap = redAt(&picture, 30, 30);
    int covered = redAt(&picture, 51, 3);
    printf("shadowMaskTest: open %d, one shadow %d, two shadows %d\n", open, single, overlap);
    CHECK(open > 250 && covered > 250);
    CHECK(single > 110 && single < 145);
    CHECK(abs(overlap - single) <= 2);
    graphicsFreeImage(&picture);

    /* The next frame has no shadows, so nothing of the last frame's mask may show. */
    spriteBatchClear(&batch);
    spriteBatchUseTextures(&batch, ground, noMask);
    spriteBatchAddRectangle(&batch, 0.0F, 0.0F, SIZE, SIZE, WHOLE, WHITE, WHITE);
    drawBatch(platform, &batch, &picture);
    CHECK(redAt(&picture, 30, 30) > 250);
    graphicsFreeImage(&picture);

    spriteBatchDestroy(&batch);
    graphicsDestroyTexture(platform, ground);
    graphicsDestroyTexture(platform, shadow);
    graphicsDestroyTexture(platform, noMask);
    platformDestroy(platform);
    return EXIT_SUCCESS;
}

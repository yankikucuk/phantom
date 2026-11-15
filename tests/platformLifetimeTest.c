/*
 * Tests that platforms may live side by side: destroying one must leave
 * the others drawing. A platform starts SDL's video subsystem, and the
 * last one to go shuts SDL down; shutting it down under a platform that
 * still lives unloads the graphics driver's library on Vulkan and crashes
 * the next frame. The test draws a frame on the second platform after the
 * first is destroyed, reads it back and checks its colour, and then
 * creates a third platform after the others are gone, which must start
 * SDL again.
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
    SIZE = 16,
};

static const Color WHITE = {255, 255, 255, 255};
static const AtlasRegion WHOLE = {0.0F, 0.0F, 1.0F, 1.0F};

/* Draws a white square over the platform's whole target and returns the red of its middle. */
static int drawWhite(Platform* platform) {
    uint8_t white[4] = {255, 255, 255, 255};
    uint8_t opaque[4] = {0, 0, 0, 255};
    GraphicsImage whiteImage = {white, 1, 1};
    GraphicsImage maskImage = {opaque, 1, 1};
    GraphicsTexture* colors = graphicsCreateTexture(platform, &whiteImage);
    GraphicsTexture* masks = graphicsCreateTexture(platform, &maskImage);
    CHECK(colors != NULL && masks != NULL);
    SpriteBatch batch;
    CHECK(spriteBatchCreate(&batch, 4));
    spriteBatchUseTextures(&batch, colors, masks);
    spriteBatchAddRectangle(&batch, 0.0F, 0.0F, SIZE, SIZE, WHOLE, WHITE, WHITE);
    GraphicsFrame frame = {
        .viewWidth = SIZE,
        .viewHeight = SIZE,
        .mapWidth = SIZE,
        .mapHeight = SIZE,
        .vertices = batch.vertices,
        .quadCount = batch.quadCount,
        .draws = batch.draws,
        .drawCount = batch.drawCount,
        .lighting = {.ambient = {1.0F, 1.0F, 1.0F}},
    };
    graphicsDrawFrame(platform, &frame);
    GraphicsImage picture;
    CHECK(graphicsReadFrame(platform, &picture));
    int red = picture.pixels[((size_t)(SIZE / 2) * SIZE + SIZE / 2) * 4];
    graphicsFreeImage(&picture);
    spriteBatchDestroy(&batch);
    graphicsDestroyTexture(platform, colors);
    graphicsDestroyTexture(platform, masks);
    return red;
}

int main(void) {
    Platform* first = platformCreateOffscreen(SIZE, SIZE);
    if (first == NULL) {
        fprintf(stderr, "platformLifetimeTest: no graphics card is available, so it is skipped\n");
        return SKIPPED;
    }
    Platform* second = platformCreateOffscreen(SIZE, SIZE);
    CHECK(second != NULL);
    CHECK(drawWhite(first) > 250);
    platformDestroy(first);
    /* The second platform must still draw once the first is gone. */
    CHECK(drawWhite(second) > 250);
    platformDestroy(second);
    /* With every platform gone SDL has shut down, and a new platform starts it again. */
    Platform* third = platformCreateOffscreen(SIZE, SIZE);
    CHECK(third != NULL);
    CHECK(drawWhite(third) > 250);
    platformDestroy(third);
    puts("platformLifetimeTest: platforms live side by side");
    return EXIT_SUCCESS;
}

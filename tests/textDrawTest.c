/*
 * Draws glyphs from a single-channel coverage atlas through the text
 * shader, and the same coverage as white glyphs with premultiplied alpha in
 * four channels through the sprite shader, which is how text was drawn
 * before the atlas lost its colour channels. Both pictures must agree to
 * within one step of 255 in every channel, over a coloured box, with a
 * tint that has its own alpha and a quad placed between pixels so the
 * filtering between texels counts too. Then real text drawn through the
 * panel renderer must cover pixels in its colour.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/data/content.h"
#include "engine/platform/graphics.h"
#include "engine/render/panelRenderer.h"
#include "engine/render/spriteBatch.h"
#include "testContent.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SKIPPED = 77,
    VIEW_WIDTH = 256,
    VIEW_HEIGHT = 128,
    ATLAS_WIDTH = 64,
    ATLAS_HEIGHT = 32,
    QUAD_CAPACITY = 256,
};

static const Color WHITE = {255, 255, 255, 255};
static const Color BACKGROUND = {40, 90, 160, 255};
static const Color TINT = {230, 180, 60, 200};

/* Fills the coverage with every value from 0 to 255, in a pattern that changes from texel to texel.
 */
static void fillCoverage(uint8_t* values) {
    for (int y = 0; y < ATLAS_HEIGHT; y++) {
        for (int x = 0; x < ATLAS_WIDTH; x++) {
            values[y * ATLAS_WIDTH + x] = (uint8_t)((x * 7 + y * 13) % 256);
        }
    }
}

/* Draws the quads of the batch offscreen and reads the picture back. */
static void drawFrame(Platform* platform, const SpriteBatch* batch, GraphicsImage* image) {
    GraphicsFrame frame = {
        .viewWidth = VIEW_WIDTH,
        .viewHeight = VIEW_HEIGHT,
        .mapWidth = VIEW_WIDTH,
        .mapHeight = VIEW_HEIGHT,
        .vertices = batch->vertices,
        .quadCount = batch->quadCount,
        .draws = batch->draws,
        .drawCount = batch->drawCount,
        .lighting = {.ambient = {1.0F, 1.0F, 1.0F}},
    };
    graphicsDrawFrame(platform, &frame);
    CHECK(graphicsReadFrame(platform, image));
}

/* Starts a batch with the coloured box under the glyphs. */
static void beginBatch(SpriteBatch* batch, const GraphicsTexture* white,
                       const GraphicsTexture* blank) {
    AtlasRegion whole = {0.0F, 0.0F, 1.0F, 1.0F};
    spriteBatchClear(batch);
    spriteBatchUseTextures(batch, white, blank);
    spriteBatchAddRectangle(batch, 0.0F, 0.0F, VIEW_WIDTH, VIEW_HEIGHT, whole, BACKGROUND, WHITE);
}

/* Returns the largest difference of any channel of any pixel of the two pictures. */
static int largestDifference(const GraphicsImage* first, const GraphicsImage* second) {
    int largest = 0;
    size_t count = (size_t)first->width * (size_t)first->height * 4;
    for (size_t byte = 0; byte < count; byte++) {
        int difference = abs((int)first->pixels[byte] - (int)second->pixels[byte]);
        largest = difference > largest ? difference : largest;
    }
    return largest;
}

/* Compares the text shader with the old way of drawing glyphs through the sprite shader. */
static void testSameLook(Platform* platform, SpriteBatch* batch) {
    static uint8_t values[ATLAS_WIDTH * ATLAS_HEIGHT];
    static uint8_t pixels[ATLAS_WIDTH * ATLAS_HEIGHT * 4];
    fillCoverage(values);
    for (size_t texel = 0; texel < sizeof values; texel++) {
        memset(pixels + texel * 4, values[texel], 4);
    }
    GraphicsCoverage coverage = {values, ATLAS_WIDTH, ATLAS_HEIGHT};
    GraphicsImage premultiplied = {pixels, ATLAS_WIDTH, ATLAS_HEIGHT};
    uint8_t whitePixel[4] = {255, 255, 255, 255};
    uint8_t blankPixel[4] = {0, 0, 0, 0};
    GraphicsImage whiteImage = {whitePixel, 1, 1};
    GraphicsImage blankImage = {blankPixel, 1, 1};
    GraphicsTexture* glyphs = graphicsCreateCoverageTexture(platform, &coverage);
    GraphicsTexture* oldGlyphs = graphicsCreateTexture(platform, &premultiplied);
    GraphicsTexture* white = graphicsCreateTexture(platform, &whiteImage);
    GraphicsTexture* blank = graphicsCreateTexture(platform, &blankImage);
    CHECK(glyphs != NULL && oldGlyphs != NULL && white != NULL && blank != NULL);

    /* The quad is magnified and starts between pixels, so the texels are filtered. */
    AtlasRegion region = {0.0F, 0.0F, 1.0F, 1.0F};
    beginBatch(batch, white, blank);
    spriteBatchUseCoverage(batch, glyphs);
    spriteBatchAddRectangle(batch, 10.3F, 7.6F, 150.0F, 70.0F, region, TINT, WHITE);
    GraphicsImage drawn;
    drawFrame(platform, batch, &drawn);

    beginBatch(batch, white, blank);
    spriteBatchUseTextures(batch, oldGlyphs, blank);
    spriteBatchAddRectangle(batch, 10.3F, 7.6F, 150.0F, 70.0F, region, TINT, WHITE);
    GraphicsImage expected;
    drawFrame(platform, batch, &expected);

    CHECK(drawn.width == expected.width && drawn.height == expected.height);
    int difference = largestDifference(&drawn, &expected);
    printf("textDrawTest: the largest difference from the old glyphs is %d of 255\n", difference);
    CHECK(difference <= 1);
    /* The glyphs changed the picture, so the comparison is not of two empty boxes. */
    const uint8_t* middle = drawn.pixels + ((size_t)40 * VIEW_WIDTH + 80) * 4;
    CHECK(middle[0] != BACKGROUND.red || middle[1] != BACKGROUND.green);

    graphicsFreeImage(&drawn);
    graphicsFreeImage(&expected);
    graphicsDestroyTexture(platform, glyphs);
    graphicsDestroyTexture(platform, oldGlyphs);
    graphicsDestroyTexture(platform, white);
    graphicsDestroyTexture(platform, blank);
}

/* Draws a line of text through the panel renderer and finds its colour on the screen. */
static void testPanelText(Platform* platform, SpriteBatch* batch) {
    FontDefinition fonts[FONT_ROLE_COUNT] = {0};
    strcpy(fonts[FONT_ROLE_TEXT].file, "assets/fonts/chakraPetchSemiBold.ttf");
    fonts[FONT_ROLE_TEXT].size = 24;
    fonts[FONT_ROLE_TEXT].smallest = 24;
    PanelRenderer* panels = panelRendererCreate(platform, fonts, testContent(PHANTOM_GAME_FOLDER));
    CHECK(panels != NULL);
    static PanelItem items[1];
    PanelItem* item = &items[0];
    *item = (PanelItem){.kind = PANEL_TEXT,
                        .left = 8.0F,
                        .top = 40.0F,
                        .font = FONT_ROLE_TEXT,
                        .fontSize = 24,
                        .color = {255, 40, 40, 255}};
    strcpy(item->text, "Harvest");
    RenderPanel panel = {items, 1};
    panelRendererPrepare(panels, &panel, 1.0F);
    CHECK(panelRendererCanWrite(panels));
    spriteBatchClear(batch);
    CHECK(panelRendererDrawItem(panels, batch, item));
    CHECK(batch->drawCount == 1 && batch->draws[0].coverage != NULL);
    GraphicsImage drawn;
    drawFrame(platform, batch, &drawn);
    int red = 0;
    for (size_t pixel = 0; pixel < (size_t)VIEW_WIDTH * VIEW_HEIGHT; pixel++) {
        const uint8_t* bytes = drawn.pixels + pixel * 4;
        red += bytes[0] > 200 && bytes[1] < 80 && bytes[2] < 80;
    }
    CHECK(red > 50);
    graphicsFreeImage(&drawn);
    panelRendererDestroy(panels);
}

int main(void) {
    Platform* platform = platformCreateOffscreen(VIEW_WIDTH, VIEW_HEIGHT);
    if (platform == NULL) {
        puts("textDrawTest skipped: no graphics card");
        return SKIPPED;
    }
    SpriteBatch batch;
    CHECK(spriteBatchCreate(&batch, QUAD_CAPACITY));
    testSameLook(platform, &batch);
    testPanelText(platform, &batch);
    spriteBatchDestroy(&batch);
    platformDestroy(platform);
    return EXIT_SUCCESS;
}

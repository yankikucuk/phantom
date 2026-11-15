/*
 * Tests the atlas packer. Random rectangles must land inside their pages,
 * keep the gutter to each other and to the edges, and spill onto further
 * pages when one is full; the same input must give the same layout. A
 * whole packaging run over a few synthetic frames must write the same
 * bytes twice, keep its frames apart, and build the smaller levels by
 * averaging, without Blender.
 */

#include "engine/art/packer.h"
#include "check.h"
#include "engine/core/random.h"
#include "engine/platform/graphics.h"
#include "engine/render/spriteIndex.h"
#include "strategy/art/spritePackage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    RECTANGLE_COUNT = 150,
    GUTTER = 16,
};

static const PackSettings SETTINGS = {
    .pageWidth = 512, .pageHeightLimit = 512, .gutter = GUTTER, .alignment = GUTTER};

/* Tells whether two rectangles, each grown by the gutter on one side, overlap. */
static bool tooClose(const PackPlace* a, uint32_t widthA, uint32_t heightA, const PackPlace* b,
                     uint32_t widthB, uint32_t heightB) {
    if (a->page != b->page) {
        return false;
    }
    bool apartX = a->x + widthA + GUTTER <= b->x || b->x + widthB + GUTTER <= a->x;
    bool apartY = a->y + heightA + GUTTER <= b->y || b->y + heightB + GUTTER <= a->y;
    return !apartX && !apartY;
}

static void testRandomRectangles(void) {
    static uint32_t widths[RECTANGLE_COUNT];
    static uint32_t heights[RECTANGLE_COUNT];
    static PackPlace places[RECTANGLE_COUNT];
    static PackPlace again[RECTANGLE_COUNT];
    Random random;
    randomSeed(&random, 11, 1);
    for (uint32_t index = 0; index < RECTANGLE_COUNT; index++) {
        widths[index] = 16 * (1 + randomBelow(&random, 8));
        heights[index] = 16 * (1 + randomBelow(&random, 6));
    }
    /* A rectangle without area is skipped. */
    widths[7] = 0;
    PackLayout layout;
    CHECK(packRectangles(&SETTINGS, widths, heights, RECTANGLE_COUNT, places, &layout));
    CHECK(layout.pageCount > 1);
    CHECK(places[7].page == 0 && places[7].x == 0 && places[7].y == 0);
    for (uint32_t index = 0; index < RECTANGLE_COUNT; index++) {
        if (widths[index] == 0) {
            continue;
        }
        const PackPlace* place = &places[index];
        CHECK(place->page < layout.pageCount);
        CHECK(place->x >= GUTTER && place->y >= GUTTER);
        CHECK(place->x + widths[index] + GUTTER <= SETTINGS.pageWidth);
        CHECK(place->y + heights[index] + GUTTER <= layout.pageHeights[place->page]);
        CHECK(place->x % GUTTER == 0 && place->y % GUTTER == 0);
        for (uint32_t other = index + 1; other < RECTANGLE_COUNT; other++) {
            if (widths[other] > 0) {
                CHECK(!tooClose(place, widths[index], heights[index], &places[other], widths[other],
                                heights[other]));
            }
        }
    }
    for (uint32_t page = 0; page < layout.pageCount; page++) {
        CHECK(layout.pageHeights[page] % GUTTER == 0);
        CHECK(layout.pageHeights[page] <= SETTINGS.pageHeightLimit);
    }
    PackLayout second;
    CHECK(packRectangles(&SETTINGS, widths, heights, RECTANGLE_COUNT, again, &second));
    CHECK(memcmp(places, again, sizeof places) == 0 &&
          memcmp(&layout, &second, sizeof layout) == 0);

    /* A rectangle wider than a page cannot be placed. */
    uint32_t wide = SETTINGS.pageWidth;
    uint32_t tall = 16;
    CHECK(!packRectangles(&SETTINGS, &wide, &tall, 1, places, &layout));
}

/* Writes one layer of a synthetic frame: a filled square of the given colour on clear pixels. */
static void writeLayer(const char* stem, const char* layer, uint32_t left, uint32_t top,
                       const uint8_t color[4]) {
    GraphicsImage image = {calloc((size_t)64 * 64, 4), 64, 64};
    CHECK(image.pixels != NULL);
    for (uint32_t y = top; y < top + 20; y++) {
        for (uint32_t x = left; x < left + 24; x++) {
            memcpy(image.pixels + ((size_t)y * 64 + x) * 4, color, 4);
        }
    }
    char path[512];
    snprintf(path, sizeof path, "%s%s.png", stem, layer);
    CHECK(graphicsSaveImage(path, &image));
    graphicsFreeImage(&image);
}

/* Writes the frames of a sprite "crate" with two facings in both views. */
static void writeFrames(const char* folder) {
    static const char* const views[] = {"front", "isometric"};
    static const uint8_t color[4] = {120, 60, 30, 255};
    static const uint8_t mask[4] = {255, 255, 255, 255};
    static const uint8_t normal[4] = {128, 128, 255, 255};
    static const uint8_t glow[4] = {0, 0, 0, 255};
    static const uint8_t shadow[4] = {0, 0, 0, 100};
    for (int view = 0; view < 2; view++) {
        char path[512];
        snprintf(path, sizeof path, "%s/crate/%s/box/idle", folder, views[view]);
        CHECK(packageMakeFolders(path));
        snprintf(path, sizeof path, "%s/crate/%s/layout.txt", folder, views[view]);
        FILE* layout = fopen(path, "w");
        CHECK(layout != NULL);
        fprintf(layout, "size 64 64\nanchor 32 32\nbounds 0 -12 -20 12 4\nbounds 1 -9 -18 9 5\n");
        fclose(layout);
        for (uint32_t facing = 0; facing < 2; facing++) {
            char stem[512];
            snprintf(stem, sizeof stem, "%s/crate/%s/box/idle/facing%uFrame0", folder, views[view],
                     facing);
            uint32_t left = 20 + facing * 4;
            writeLayer(stem, "Color", left, 22, color);
            writeLayer(stem, "Mask", left, 22, mask);
            writeLayer(stem, "Normal", left, 22, normal);
            writeLayer(stem, "Emissive", left, 22, glow);
            writeLayer(stem, "Shadow", left + 8, 30, shadow);
        }
    }
}

static Recipe crateRecipe(void) {
    Recipe recipe = {.name = "crate", .model = "crate.py", .facingCount = 2, .partCount = 1};
    recipe.parts[0] = (RecipePart){.name = "box", .animationCount = 1};
    recipe.parts[0].animations[0] = (RecipeAnimation){.name = "idle", .frameCount = 1};
    return recipe;
}

static void packInto(const char* frames, const char* output) {
    Recipe recipe = crateRecipe();
    PackageSettings settings = {
        .framesFolder = frames,
        .outputFolder = output,
        .gameTitle = "the packer test",
        .view = {.projection = VIEW_FRONT, .pitchDegrees = 45, .pixelsPerCell = 32},
        .sprites = {4, 3},
        .pageWidth = 256,
        .pageHeightLimit = 256,
    };
    char error[256];
    bool packed = packageSprites(&settings, &recipe, 1, error, sizeof error);
    if (!packed) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(packed);
}

/* Reads a whole file into memory. The caller frees the bytes. */
static unsigned char* readFile(const char* path, long* length) {
    FILE* file = fopen(path, "rb");
    CHECK(file != NULL);
    fseek(file, 0, SEEK_END);
    *length = ftell(file);
    fseek(file, 0, SEEK_SET);
    unsigned char* bytes = malloc((size_t)*length);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)*length, file) == (size_t)*length);
    fclose(file);
    return bytes;
}

static void checkSameFile(const char* first, const char* second) {
    long firstLength = 0;
    long secondLength = 0;
    unsigned char* a = readFile(first, &firstLength);
    unsigned char* b = readFile(second, &secondLength);
    CHECK(firstLength == secondLength && memcmp(a, b, (size_t)firstLength) == 0);
    free(a);
    free(b);
}

static void testPackageIsDeterministic(void) {
    const char* frames = PHANTOM_TEST_OUTPUT "/packerFrames";
    writeFrames(frames);
    packInto(frames, PHANTOM_TEST_OUTPUT "/packedFirst");
    packInto(frames, PHANTOM_TEST_OUTPUT "/packedSecond");
    static const char* const files[] = {"index.lua", "colorPage1Scale4.png", "maskPage1Scale2.png",
                                        "normalPage1Scale1.png", "emissivePage1Scale4.png"};
    for (size_t file = 0; file < sizeof files / sizeof files[0]; file++) {
        char first[512];
        char second[512];
        snprintf(first, sizeof first, "%s/front/%s", PHANTOM_TEST_OUTPUT "/packedFirst",
                 files[file]);
        snprintf(second, sizeof second, "%s/front/%s", PHANTOM_TEST_OUTPUT "/packedSecond",
                 files[file]);
        checkSameFile(first, second);
    }
}

static void testPackageLayout(void) {
    SpriteIndex index;
    char error[256];
    CHECK(
        spriteIndexLoad(PHANTOM_TEST_OUTPUT "/packedFirst/isometric", &index, error, sizeof error));
    CHECK(index.projection == VIEW_ISOMETRIC && index.imageCount == 4);
    /* The colour square of facing 1 starts at x 24, so trimming keeps x 16 to 48 of the render. */
    const SpriteImage* image = &index.images[1];
    CHECK(image->width == 32 && image->height == 32);
    CHECK(image->anchorX == 32 - 16 && image->anchorY == 32 - 16);
    for (uint32_t first = 0; first < 4; first++) {
        for (uint32_t second = first + 1; second < 4; second++) {
            const SpriteImage* a = &index.images[first];
            const SpriteImage* b = &index.images[second];
            PackPlace placeA = {a->page, a->x, a->y};
            PackPlace placeB = {b->page, b->x, b->y};
            CHECK(!tooClose(&placeA, a->width, a->height, &placeB, b->width, b->height));
        }
    }
    /* A uniform square stays the same colour at the smallest level, inside the frame. */
    GraphicsImage small;
    CHECK(graphicsLoadImage(PHANTOM_TEST_OUTPUT "/packedFirst/isometric/colorPage1Scale1.png",
                            &small));
    const SpriteImage* frame = &index.images[0];
    uint32_t x = (frame->x + frame->anchorX) / 4;
    uint32_t y = (frame->y + frame->anchorY) / 4;
    const uint8_t* pixel = small.pixels + ((size_t)y * (size_t)small.width + x) * 4;
    CHECK(pixel[0] == 120 && pixel[1] == 60 && pixel[2] == 30 && pixel[3] == 255);
    graphicsFreeImage(&small);
    spriteIndexRelease(&index);
}

/* Writes one layer of a synthetic frame of the given size, covered entirely. */
static void writeCoveredLayer(const char* stem, const char* layer, int size) {
    GraphicsImage image = {calloc((size_t)size * (size_t)size, 4), size, size};
    CHECK(image.pixels != NULL);
    memset(image.pixels, 255, (size_t)size * (size_t)size * 4);
    char path[512];
    snprintf(path, sizeof path, "%s%s.png", stem, layer);
    CHECK(graphicsSaveImage(path, &image));
    graphicsFreeImage(&image);
}

/*
 * Writes the front view of a crate with one facing, whose layout has the
 * given size and whose mask has its own, and expects the package to be
 * refused with the reason rather than read past a layer's pixels.
 */
static void expectRefused(const char* folder, int size, int maskSize, const char* reason) {
    char path[512];
    snprintf(path, sizeof path, "%s/crate/front/box/idle", folder);
    CHECK(packageMakeFolders(path));
    snprintf(path, sizeof path, "%s/crate/front/layout.txt", folder);
    FILE* layout = fopen(path, "w");
    CHECK(layout != NULL);
    fprintf(layout, "size %d %d\nanchor 0 0\nbounds 0 0 0 1 1\n", size, size);
    fclose(layout);
    char stem[512];
    snprintf(stem, sizeof stem, "%s/crate/front/box/idle/facing0Frame0", folder);
    writeCoveredLayer(stem, "Color", size);
    writeCoveredLayer(stem, "Mask", maskSize);
    writeCoveredLayer(stem, "Normal", size);
    writeCoveredLayer(stem, "Emissive", size);
    writeCoveredLayer(stem, "Shadow", size);
    Recipe recipe = {.name = "crate", .model = "crate.py", .facingCount = 1, .partCount = 1};
    recipe.parts[0] = (RecipePart){.name = "box", .animationCount = 1};
    recipe.parts[0].animations[0] = (RecipeAnimation){.name = "idle", .frameCount = 1};
    char output[512];
    snprintf(output, sizeof output, "%s/out", folder);
    PackageSettings settings = {
        .framesFolder = folder,
        .outputFolder = output,
        .gameTitle = "the packer test",
        .view = {.projection = VIEW_FRONT, .pitchDegrees = 45, .pixelsPerCell = 32},
        .sprites = {4, 3},
        .pageWidth = 256,
        .pageHeightLimit = 256,
        .views = PACKAGE_FRONT_VIEW,
    };
    char error[256] = "";
    bool packed = packageSprites(&settings, &recipe, 1, error, sizeof error);
    if (packed || strstr(error, reason) == NULL) {
        fprintf(stderr, "expected \"%s\", got \"%s\"\n", reason, packed ? "packed" : error);
    }
    CHECK(!packed && strstr(error, reason) != NULL);
}

/*
 * A render whose size is not a multiple of the alignment would have its
 * trimmed frame rounded past its pixels, and a layer of another size than
 * the colour layer would be read past its own; both are refused.
 */
static void testMalformedFrames(void) {
    expectRefused(PHANTOM_TEST_OUTPUT "/packerUnaligned", 30, 30, "not aligned");
    expectRefused(PHANTOM_TEST_OUTPUT "/packerUneven", 64, 32, "size");
}

int main(void) {
    testRandomRectangles();
    testPackageIsDeterministic();
    testPackageLayout();
    testMalformedFrames();
    return EXIT_SUCCESS;
}

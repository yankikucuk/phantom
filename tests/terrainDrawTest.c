/*
 * Draws terrain on the graphics card, checks how it is shaded and
 * measures it.
 *
 * The look is checked with a plain grey material from the fixtures. Flat
 * ground of a material without a normal map keeps exactly the colour of
 * its texture. A round hill is shaded smoothly: along a row of the screen
 * across its flank the brightness never jumps by more than a few steps
 * from one pixel to the next, as it did at the edges of the triangles when
 * every triangle was lit evenly. A normal map whose surface leans toward
 * the bottom of its image, which lies north on the ground, makes flat
 * ground brighter under the light from the north-west, and one that leans
 * toward the top of its image makes it darker.
 *
 * The timing runs on the test game's highland set on a generated map of 1024 by 1024
 * cells, the largest a map may be, with rolling hills and the three
 * materials: it draws a view of 1920 by 1080 pixels many times and the
 * whole map, culling nothing, a few times, and prints the average time of
 * a frame of each, as the graphics card finished them.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/camera.h"
#include "engine/render/groundRenderer.h"
#include "strategy/data/definitionsLoader.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    SKIPPED = 77,
    LARGE_EDGE = 1024,
    SMALL_EDGE = 24,
    /* The brightness of the plain material, and the largest step between neighbouring pixels. */
    PLAIN_GREY = 160,
    SMOOTH_STEP = 3,
    VIEW_WIDTH = 1920,
    VIEW_HEIGHT = 1080,
    VIEW_FRAMES = 600,
    WHOLE_FRAMES = 60,
};

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* A generated map: its terrain classes and the heights of its corners. */
typedef struct GeneratedMap {
    uint32_t edge;
    uint8_t* classes;
    Fixed* heights;
} GeneratedMap;

/* Returns the height of rolling hills at a corner, in world units, from 0 to about 3. */
static float hillHeight(uint32_t column, uint32_t row) {
    float x = (float)column;
    float y = (float)row;
    return 1.5F + 0.9F * sinf(x / 9.0F) * cosf(y / 7.0F) + 0.6F * sinf((x + y) / 23.0F);
}

/* Generates hills with stones on their higher slopes and dark rock on their tops. */
static GeneratedMap generateMap(uint32_t edge) {
    GeneratedMap map = {edge, malloc((size_t)edge * edge),
                        malloc(sizeof(Fixed) * (edge + 1) * (edge + 1))};
    CHECK(map.classes != NULL && map.heights != NULL);
    for (uint32_t row = 0; row <= edge; row++) {
        for (uint32_t column = 0; column <= edge; column++) {
            map.heights[row * (edge + 1) + column] =
                (Fixed)lroundf(hillHeight(column, row) * (float)FIXED_ONE);
        }
    }
    for (uint32_t row = 0; row < edge; row++) {
        for (uint32_t column = 0; column < edge; column++) {
            float height = hillHeight(column, row);
            map.classes[row * edge + column] = height > 2.6F ? 2 : height > 2.0F ? 1 : 0;
        }
    }
    return map;
}

static void releaseMap(GeneratedMap* map) {
    free(map->classes);
    free(map->heights);
}

/* Builds the frame that draws only the terrain through the camera, culled to its view or not. */
static GraphicsFrame terrainFrame(const GroundRenderer* ground, const Camera* camera, uint32_t edge,
                                  bool culled) {
    GraphicsFrame frame = {
        .viewWidth = camera->viewWidth,
        .viewHeight = camera->viewHeight,
        .mapWidth = camera->viewWidth,
        .mapHeight = camera->viewHeight,
        .terrain = groundRendererTerrain(ground),
        .lighting = {.ambient = {1.0F, 1.0F, 1.0F}},
    };
    if (culled) {
        frame.terrainView = groundRendererVisibleCells(camera, edge, edge, 3.0F);
    }
    cameraWorldToClip(camera, frame.worldToClip);
    return frame;
}

/*
 * Draws the frame the given number of times and reads the last picture
 * back, which waits until the graphics card finished every frame, and
 * returns the milliseconds of one frame.
 */
static double timeFrames(Platform* platform, const GraphicsFrame* frame, int count) {
    GraphicsImage picture;
    graphicsDrawFrame(platform, frame);
    CHECK(graphicsReadFrame(platform, &picture));
    graphicsFreeImage(&picture);
    double start = secondsNow();
    for (int number = 0; number < count; number++) {
        graphicsDrawFrame(platform, frame);
    }
    CHECK(graphicsReadFrame(platform, &picture));
    graphicsFreeImage(&picture);
    return (secondsNow() - start) * 1000.0 / count;
}

/* Draws the frame once more and saves it beside the test's other output, to look at. */
static void savePicture(Platform* platform, const GraphicsFrame* frame, const char* path) {
    GraphicsImage picture;
    graphicsDrawFrame(platform, frame);
    CHECK(graphicsReadFrame(platform, &picture));
    CHECK(graphicsSaveImage(path, &picture));
    graphicsFreeImage(&picture);
}

/* A terrain set of one material, the plain grey, with the normal map of the name or none. */
static TerrainSet plainSet(const char* normalMap) {
    TerrainSet set = {.name = "plain", .materialCount = 1};
    TerrainMaterial* material = &set.materials[0];
    strcpy(material->name, "plain");
    strcpy(material->texture, "plain.png");
    strcpy(material->normalMap, normalMap);
    material->scale = FIXED_ONE;
    return set;
}

/* Draws the terrain of the map through the camera and reads the picture back. */
static void drawGround(Platform* platform, const Camera* camera, const GeneratedMap* map,
                       const TerrainSet* set, GraphicsImage* picture) {
    TerrainCells cells = {map->edge, map->edge, map->classes, 4, NULL, 0};
    GroundRenderer* ground = groundRendererCreate(
        platform, &cells, map->heights, set, testContent(PHANTOM_FIXTURE_FOLDER "/terrainLook"));
    CHECK(ground != NULL);
    GraphicsFrame frame = terrainFrame(ground, camera, map->edge, false);
    graphicsDrawFrame(platform, &frame);
    CHECK(graphicsReadFrame(platform, picture));
    groundRendererDestroy(ground);
}

/* Returns the red channel of the pixel at a world point on the ground. */
static int redAt(const GraphicsImage* picture, const Camera* camera, float x, float y, float z) {
    ScreenPoint point = cameraToScreen(camera, x, y, z);
    return picture
        ->pixels[((size_t)(int)point.y * (size_t)picture->width + (size_t)(int)point.x) * 4];
}

/* Returns the largest change of the red channel between neighbouring pixels of a screen row. */
static int largestStep(const GraphicsImage* picture, int row, int first, int last) {
    int largest = 0;
    for (int column = first; column < last; column++) {
        const uint8_t* pixel =
            picture->pixels + ((size_t)row * (size_t)picture->width + column) * 4;
        int step = abs((int)pixel[4] - (int)pixel[0]);
        largest = step > largest ? step : largest;
    }
    return largest;
}

/* Raises a round hill, two units high, in the middle of a flat map. */
static void raiseHill(GeneratedMap* map) {
    float middle = (float)map->edge / 2.0F;
    for (uint32_t row = 0; row <= map->edge; row++) {
        for (uint32_t column = 0; column <= map->edge; column++) {
            float apartX = (float)column - middle;
            float apartY = (float)row - middle;
            float height = 2.0F * expf(-(apartX * apartX + apartY * apartY) / 18.0F);
            map->heights[row * (map->edge + 1) + column] =
                (Fixed)lroundf(height * (float)FIXED_ONE);
        }
    }
}

static void testLook(const GameDefinitions* definitions) {
    Camera camera;
    cameraCreate(&camera, &definitions->view, SMALL_EDGE, SMALL_EDGE);
    float width = 0.0F;
    float height = 0.0F;
    cameraMapExtent(&camera, &width, &height);
    cameraSetViewSize(&camera, width, height);
    Platform* platform = platformCreateOffscreen((int)width, (int)height);
    CHECK(platform != NULL);
    GeneratedMap map = {SMALL_EDGE, calloc((size_t)SMALL_EDGE * SMALL_EDGE, 1),
                        calloc((size_t)(SMALL_EDGE + 1) * (SMALL_EDGE + 1), sizeof(Fixed))};
    CHECK(map.classes != NULL && map.heights != NULL);

    TerrainSet plain = plainSet("");
    TerrainSet towardBottom = plainSet("leanBottom.png");
    TerrainSet towardTop = plainSet("leanTop.png");
    GraphicsImage flat;
    GraphicsImage brighter;
    GraphicsImage darker;
    drawGround(platform, &camera, &map, &plain, &flat);
    drawGround(platform, &camera, &map, &towardBottom, &brighter);
    drawGround(platform, &camera, &map, &towardTop, &darker);
    int flatRed = redAt(&flat, &camera, 6.5F, 6.5F, 0.0F);
    CHECK(flatRed == PLAIN_GREY);
    CHECK(redAt(&brighter, &camera, 6.5F, 6.5F, 0.0F) > flatRed + flatRed / 10);
    CHECK(redAt(&darker, &camera, 6.5F, 6.5F, 0.0F) < flatRed - flatRed / 10);

    /* The hill's western flank, across the screen at the height of the hill's middle. */
    raiseHill(&map);
    GraphicsImage hill;
    drawGround(platform, &camera, &map, &plain, &hill);
    float middle = (float)SMALL_EDGE / 2.0F;
    ScreenPoint from = cameraToScreen(&camera, middle - 5.0F, middle, 0.0F);
    ScreenPoint to = cameraToScreen(&camera, middle - 0.5F, middle, 2.0F);
    int step = largestStep(&hill, (int)to.y, (int)from.x, (int)to.x);
    printf("terrainDrawTest: the largest step across the hill is %d of 255\n", step);
    CHECK(step <= SMOOTH_STEP);
    /* The flank toward the light is brighter than flat ground. */
    CHECK(redAt(&hill, &camera, middle - 2.0F, middle + 2.0F, 1.2F) > PLAIN_GREY);

    graphicsFreeImage(&flat);
    graphicsFreeImage(&brighter);
    graphicsFreeImage(&darker);
    graphicsFreeImage(&hill);
    releaseMap(&map);
    platformDestroy(platform);
}

static void measureLargeMap(Platform* platform, const GameDefinitions* definitions,
                            const TerrainSet* set) {
    GeneratedMap map = generateMap(LARGE_EDGE);
    TerrainCells cells = {LARGE_EDGE, LARGE_EDGE, map.classes, 2, NULL, 0};
    double start = secondsNow();
    GroundRenderer* ground =
        groundRendererCreate(platform, &cells, map.heights, set, testContent(PHANTOM_GAME_FOLDER));
    double upload = (secondsNow() - start) * 1000.0;
    CHECK(ground != NULL);
    Camera camera;
    cameraCreate(&camera, &definitions->view, LARGE_EDGE, LARGE_EDGE);
    cameraSetViewSize(&camera, VIEW_WIDTH, VIEW_HEIGHT);
    GraphicsFrame view = terrainFrame(ground, &camera, LARGE_EDGE, true);
    GraphicsFrame whole = terrainFrame(ground, &camera, LARGE_EDGE, false);
    double viewTime = timeFrames(platform, &view, VIEW_FRAMES);
    savePicture(platform, &view, PHANTOM_TEST_OUTPUT "/terrainLarge.png");
    double wholeTime = timeFrames(platform, &whole, WHOLE_FRAMES);
    printf("terrainDrawTest: 1024 by 1024 cells, upload %.0f ms, a view of 1920 by 1080 %.3f ms "
           "per frame, the whole map %.3f ms per frame\n",
           upload, viewTime, wholeTime);
    groundRendererDestroy(ground);
    releaseMap(&map);
}

int main(void) {
    GameDefinitions* definitions = malloc(sizeof *definitions);
    char error[512];
    CHECK(definitions != NULL &&
          definitionsLoad(PHANTOM_GAME_FOLDER, definitions, error, sizeof error));
    TerrainSet set;
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), "highland", definitions, &set,
                                    error, sizeof error));
    /*
     * Only one platform may live at a time, because destroying one shuts
     * SDL down under any other (on Vulkan the driver's library is unloaded).
     * The first platform only finds out whether there is a graphics card.
     */
    Platform* platform = platformCreateOffscreen(VIEW_WIDTH, VIEW_HEIGHT);
    if (platform == NULL) {
        puts("terrainDrawTest skipped: no graphics card");
        free(definitions);
        return SKIPPED;
    }
    platformDestroy(platform);
    testLook(definitions);
    platform = platformCreateOffscreen(VIEW_WIDTH, VIEW_HEIGHT);
    CHECK(platform != NULL);
    measureLargeMap(platform, definitions, &set);
    platformDestroy(platform);
    free(definitions);
    return EXIT_SUCCESS;
}

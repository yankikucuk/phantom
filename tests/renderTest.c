/*
 * Draws the test map offscreen on the graphics card and reads the frame
 * back, in both views. The background must surround the map, the terrain
 * must show its materials, with dark rock in the middle of a cliff, and
 * the entities must appear in their owner's colour through the mask of
 * their atlas, at the place where the camera puts them, whether they are
 * drawn from sprites or as placeholders. The minimap of the sidebar must
 * show the ground, the entities in their owner's colour and the camera's
 * frame, and under the fog of war it must hide what was never seen and dim
 * what is out of sight. The fog over the map must fade over about a cell
 * from the middle of the last cell in sight to the middle of the first
 * cell never seen. A tank's shell that lands where the local player sees
 * must leave a crater that darkens the ground, and one that lands out of
 * sight none.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/camera.h"
#include "engine/render/groundRenderer.h"
#include "engine/terrain/terrainSet.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"
#include "strategy/render/renderer.h"
#include "strategy/simulation/world.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SKIPPED = 77,
    MARGIN = 32,
    /* The minimap is drawn at two pixels per cell, in the frame's top-left corner. */
    MINIMAP_LEFT = 4,
    MINIMAP_TOP = 4,
    MINIMAP_PIXELS_PER_CELL = 2,
    /* The soft fog test sees the cells west of this column, on a row of open ground. */
    SOFT_FOG_BORDER = 24,
};

static const float SOFT_FOG_ROW = 10.5F;
/* A shell lands here, on open ground, in the crater test. */
static const float CRATER_X = 2.5F;
static const float CRATER_Y = 26.5F;

typedef struct Pixel {
    int red;
    int green;
    int blue;
} Pixel;

static float toFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static Pixel pixelAt(const GraphicsImage* image, ScreenPoint point) {
    const uint8_t* bytes =
        image->pixels + ((size_t)(int)point.y * (size_t)image->width + (size_t)(int)point.x) * 4;
    return (Pixel){bytes[0], bytes[1], bytes[2]};
}

/* Sets up a camera that shows the whole map with a margin, as a frame dump does. */
static void createCamera(Camera* camera, const Match* match, ViewProjection projection, int* width,
                         int* height) {
    ViewDefinition view = match->definitions.view;
    view.projection = projection;
    cameraCreate(camera, &view, (float)match->map.width, (float)match->map.height);
    float mapWidth = 0.0F;
    float mapHeight = 0.0F;
    cameraMapExtent(camera, &mapWidth, &mapHeight);
    *width = (int)mapWidth + 2 * MARGIN;
    *height = (int)mapHeight + 2 * MARGIN;
    cameraSetViewSize(camera, (float)*width, (float)*height);
}

/*
 * Draws the match's first tick in the view, with the panel and the view of
 * the fog when they are given, and returns the frame, or false without a GPU.
 */
static bool drawFrame(const Match* match, ViewProjection projection, const RenderPanel* panel,
                      const VisibilityView* visibility, Camera* camera, GraphicsImage* image) {
    int width = 0;
    int height = 0;
    createCamera(camera, match, projection, &width, &height);
    Platform* platform = platformCreateOffscreen(width, height);
    if (platform == NULL) {
        return false;
    }
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    ViewDefinition view = match->definitions.view;
    view.projection = projection;
    Renderer* renderer = rendererCreate(platform, &match->definitions, &view, &match->map, &set,
                                        testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &match->map, &snapshot, &snapshot, 1.0F, &overlay, panel,
        visibility,          NULL,        -1};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, image));
    CHECK(image->width == width && image->height == height);
    rendererDestroy(renderer);
    platformDestroy(platform);
    return true;
}

static int brightness(Pixel pixel) {
    return pixel.red + pixel.green + pixel.blue;
}

/* Tells whether the pixel shows the blue player rather than ground. */
static bool isBlue(Pixel pixel) {
    return pixel.blue > pixel.red + 80 && pixel.blue > pixel.green + 30;
}

/* Tells whether the pixel shows the red player rather than ground. */
static bool isRed(Pixel pixel) {
    return pixel.red > pixel.blue + 80 && pixel.red > pixel.green + 80;
}

/*
 * Tells whether a pixel within half a cell of the unit, and up to a cell
 * above it on the screen, clearly shows the blue or the red player.
 */
static bool showsColour(const GraphicsImage* image, const Camera* camera, const MapUnit* unit,
                        bool blue) {
    ScreenPoint centre = cameraToScreen(camera, toFloat(unit->x), toFloat(unit->y), 0.0F);
    int reach = (int)(camera->pixelsPerCell / 2.0F);
    for (int y = -2 * reach; y <= reach; y++) {
        for (int x = -reach; x <= reach; x++) {
            Pixel pixel = pixelAt(image, (ScreenPoint){centre.x + (float)x, centre.y + (float)y});
            if (blue ? isBlue(pixel) : isRed(pixel)) {
                return true;
            }
        }
    }
    return false;
}

static void checkFrame(const Match* match, const Camera* camera, const GraphicsImage* image) {
    /* The corner of the image lies outside the map in both views and shows the background. */
    Pixel corner = pixelAt(image, (ScreenPoint){2.0F, 2.0F});
    CHECK(corner.red == 18 && corner.green == 20 && corner.blue == 24);

    /* The middle of a cliff is dark rock, and open ground is much brighter. */
    Pixel cliff = pixelAt(image, cameraToScreen(camera, 23.5F, 26.0F, 0.0F));
    Pixel ground = pixelAt(image, cameraToScreen(camera, 2.5F, 26.5F, 0.0F));
    int cliffBrightness = cliff.red + cliff.green + cliff.blue;
    int groundBrightness = ground.red + ground.green + ground.blue;
    CHECK(cliffBrightness < 150 && groundBrightness > 2 * cliffBrightness);

    /*
     * The blue outpost and a red rifleman are sprites, and a blue scout is a
     * placeholder. Each shows its owner's colour near its position.
     */
    CHECK(showsColour(image, camera, &match->map.units[0], true));
    CHECK(showsColour(image, camera, &match->map.units[9], true));
    const MapUnit* rifleman = &match->map.units[15];
    CHECK(rifleman->player == 1);
    CHECK(showsColour(image, camera, rifleman, false));
}

/* Returns the place on the minimap item of a world place, as the renderer puts it. */
static ScreenPoint onMinimap(const PanelItem* item, const GameMap* map, float x, float y) {
    return (ScreenPoint){item->left + x / (float)map->width * item->width,
                         item->top + (1.0F - y / (float)map->height) * item->height};
}

/*
 * Draws the minimap in the front view, first without the fog, then with
 * nothing explored, then with everything explored but nothing in sight.
 * Returns false without a graphics card.
 */
static bool checkMinimap(const Match* match) {
    const GameMap* map = &match->map;
    PanelItem item = {.kind = PANEL_MINIMAP,
                      .left = MINIMAP_LEFT,
                      .top = MINIMAP_TOP,
                      .width = (float)(map->width * MINIMAP_PIXELS_PER_CELL),
                      .height = (float)(map->height * MINIMAP_PIXELS_PER_CELL)};
    RenderPanel panel = {&item, 1};
    Camera camera;
    GraphicsImage image;
    if (!drawFrame(match, VIEW_FRONT, &panel, NULL, &camera, &image)) {
        return false;
    }
    /* The cliff's dark rock and the open ground keep their look on the minimap. */
    Pixel cliff = pixelAt(&image, onMinimap(&item, map, 23.5F, 26.0F));
    Pixel ground = pixelAt(&image, onMinimap(&item, map, 2.5F, 26.5F));
    CHECK(brightness(cliff) < 150 && brightness(ground) > 2 * brightness(cliff));
    /* The blue outpost and the red rifleman are squares in their owner's colour. */
    const MapUnit* outpost = &map->units[0];
    const MapUnit* rifleman = &map->units[15];
    CHECK(isBlue(pixelAt(&image, onMinimap(&item, map, toFloat(outpost->x), toFloat(outpost->y)))));
    CHECK(
        isRed(pixelAt(&image, onMinimap(&item, map, toFloat(rifleman->x), toFloat(rifleman->y)))));
    /*
     * The camera shows the whole map with a margin, so its frame, held to
     * the map's edges, runs along the minimap's top edge in white.
     */
    Pixel frame = pixelAt(&image, (ScreenPoint){item.left + item.width / 2.0F, item.top});
    CHECK(frame.red > 200 && frame.green > 200 && frame.blue > 200);
    graphicsFreeImage(&image);

    /* With nothing explored, the ground is black, own units show and enemies are hidden. */
    size_t cellCount = (size_t)map->width * map->height;
    uint8_t* cells = calloc(cellCount, 1);
    CHECK(cells != NULL);
    VisibilityView fog = {cells, map->width, map->height};
    CHECK(drawFrame(match, VIEW_FRONT, &panel, &fog, &camera, &image));
    CHECK(brightness(pixelAt(&image, onMinimap(&item, map, 2.5F, 26.5F))) == 0);
    CHECK(isBlue(pixelAt(&image, onMinimap(&item, map, toFloat(outpost->x), toFloat(outpost->y)))));
    CHECK(
        !isRed(pixelAt(&image, onMinimap(&item, map, toFloat(rifleman->x), toFloat(rifleman->y)))));
    graphicsFreeImage(&image);

    /* Ground explored but out of sight is drawn at about half its brightness. */
    for (size_t cell = 0; cell < cellCount; cell++) {
        cells[cell] = VISIBILITY_EXPLORED;
    }
    CHECK(drawFrame(match, VIEW_FRONT, &panel, &fog, &camera, &image));
    int dimmed = brightness(pixelAt(&image, onMinimap(&item, map, 2.5F, 26.5F)));
    CHECK(dimmed > brightness(ground) / 2 - 12 && dimmed < brightness(ground) / 2 + 12);
    graphicsFreeImage(&image);
    free(cells);
    return true;
}

/*
 * Draws the same tick twice with one renderer, as a replay does when its
 * viewer changes while the game stands: first through the eyes of a player
 * who has explored nothing, then seeing everything. The minimap must show
 * the second viewer's ground, not keep the first one's black picture.
 */
static void checkMinimapViewer(const Match* match) {
    const GameMap* map = &match->map;
    PanelItem item = {.kind = PANEL_MINIMAP,
                      .left = MINIMAP_LEFT,
                      .top = MINIMAP_TOP,
                      .width = (float)(map->width * MINIMAP_PIXELS_PER_CELL),
                      .height = (float)(map->height * MINIMAP_PIXELS_PER_CELL)};
    RenderPanel panel = {&item, 1};
    int width = 0;
    int height = 0;
    Camera camera;
    createCamera(&camera, match, VIEW_FRONT, &width, &height);
    Platform* platform = platformCreateOffscreen(width, height);
    CHECK(platform != NULL);
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    Renderer* renderer = rendererCreate(platform, &match->definitions, &match->definitions.view,
                                        &match->map, &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    uint8_t* cells = calloc((size_t)map->width * map->height, 1);
    CHECK(cells != NULL);
    VisibilityView fog = {cells, map->width, map->height};
    RenderOverlay overlay = {.localPlayer = 1};
    RenderScene scene = {&match->definitions,
                         &match->map,
                         &snapshot,
                         &snapshot,
                         1.0F,
                         &overlay,
                         &panel,
                         &fog,
                         NULL,
                         1};
    ScreenPoint open = onMinimap(&item, map, 2.5F, 26.5F);
    GraphicsImage image;
    renderFrame(renderer, &camera, &scene);
    CHECK(graphicsReadFrame(platform, &image));
    CHECK(brightness(pixelAt(&image, open)) == 0);
    graphicsFreeImage(&image);
    scene.visibility = NULL;
    scene.craterViewer = -1;
    renderFrame(renderer, &camera, &scene);
    CHECK(graphicsReadFrame(platform, &image));
    CHECK(brightness(pixelAt(&image, open)) > 0);
    graphicsFreeImage(&image);
    free(cells);
    rendererDestroy(renderer);
    platformDestroy(platform);
}

/*
 * Draws the middle of a map of the largest size whose cells hold ore in
 * every other block of sixteen, about 131 000 fields, as the largest map
 * test plays, with a box of the panel in a corner. The fields out of view
 * must not fill the frame's quads, so the box, drawn after them, shows.
 */
static void checkManyFields(const Match* match) {
    enum { EDGE = 512, BLOCK = 16 };
    static GameMap map;
    map = (GameMap){0};
    CHECK(mapCreateEmpty(&map, EDGE, EDGE));
    snprintf(map.terrainSet, sizeof map.terrainSet, "%s", match->map.terrainSet);
    map.playerCount = 1;
    map.weightsPerCell = 2;
    for (uint32_t y = 0; y < EDGE; y++) {
        for (uint32_t x = 0; x < EDGE; x++) {
            map.resourceAmounts[y * EDGE + x] = (x / BLOCK + y / BLOCK) % 2 == 0 ? 400 : 0;
        }
    }
    CHECK(mapListFields(&map));
    static WorldSnapshot snapshot;
    snapshot = (WorldSnapshot){.tick = 1, .resourceCount = map.fieldCount};
    for (uint32_t field = 0; field < map.fieldCount; field++) {
        snapshot.resourceAmounts[field] = 400;
    }
    Platform* platform = platformCreateOffscreen(640, 360);
    CHECK(platform != NULL);
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    Renderer* renderer = rendererCreate(platform, &match->definitions, &match->definitions.view,
                                        &map, &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    Camera camera;
    cameraCreate(&camera, &match->definitions.view, (float)EDGE, (float)EDGE);
    cameraSetViewSize(&camera, 640.0F, 360.0F);
    cameraCentreOn(&camera, (float)EDGE / 2.0F, (float)EDGE / 2.0F);
    PanelItem box = {.kind = PANEL_BOX,
                     .left = 600.0F,
                     .top = 4.0F,
                     .width = 32.0F,
                     .height = 32.0F,
                     .color = {250, 20, 20, 255}};
    RenderPanel panel = {&box, 1};
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &map, &snapshot, &snapshot, 1.0F, &overlay, &panel, NULL, NULL, -1};
    renderFrame(renderer, &camera, &scene);
    GraphicsImage image;
    CHECK(graphicsReadFrame(platform, &image));
    CHECK(isRed(pixelAt(&image, (ScreenPoint){616.0F, 20.0F})));
    graphicsFreeImage(&image);
    rendererDestroy(renderer);
    platformDestroy(platform);
    mapRelease(&map);
}

/*
 * Sees the western half of the map and nothing of the eastern half, and
 * compares a row of open ground with the same row without the fog: the
 * ground keeps its brightness up to the middle of the last cell in sight,
 * darkens evenly to the middle of the next cell and is black beyond.
 */
static void checkSoftFog(const Match* match) {
    const GameMap* map = &match->map;
    Camera camera;
    GraphicsImage clear;
    CHECK(drawFrame(match, VIEW_FRONT, NULL, NULL, &camera, &clear));
    size_t cellCount = (size_t)map->width * map->height;
    uint8_t* cells = calloc(cellCount, 1);
    CHECK(cells != NULL);
    for (uint32_t y = 0; y < map->height; y++) {
        for (uint32_t x = 0; x < SOFT_FOG_BORDER; x++) {
            cells[(size_t)y * map->width + x] = VISIBILITY_SEEN | VISIBILITY_EXPLORED;
        }
    }
    VisibilityView fog = {cells, map->width, map->height};
    GraphicsImage fogged;
    CHECK(drawFrame(match, VIEW_FRONT, NULL, &fog, &camera, &fogged));
    /* Across the border, the share of the ground's brightness that remains. */
    const float offsets[] = {-0.5F, -0.25F, 0.0F, 0.25F, 0.5F, 1.5F};
    const float shares[] = {1.0F, 0.75F, 0.5F, 0.25F, 0.0F, 0.0F};
    for (size_t index = 0; index < sizeof offsets / sizeof offsets[0]; index++) {
        ScreenPoint point =
            cameraToScreen(&camera, (float)SOFT_FOG_BORDER + offsets[index], SOFT_FOG_ROW, 0.0F);
        int ground = brightness(pixelAt(&clear, point));
        int shown = brightness(pixelAt(&fogged, point));
        CHECK(ground > 150);
        float share = (float)shown / (float)ground;
        if (fabsf(share - shares[index]) > 0.08F) {
            fprintf(stderr, "renderTest: the fog leaves %.2f of the ground at %.2f, not %.2f\n",
                    (double)share, (double)offsets[index], (double)shares[index]);
        }
        CHECK(fabsf(share - shares[index]) <= 0.08F);
    }
    graphicsFreeImage(&clear);
    graphicsFreeImage(&fogged);
    free(cells);
}

/*
 * Draws a frame whose crater log holds the crater of a tank's shell on
 * open ground, which the first player, the viewer, saw land or not, and
 * returns the frame. Returns false without a graphics card.
 */
static bool drawAfterLanding(const Match* match, bool seen, Camera* camera, GraphicsImage* image) {
    int width = 0;
    int height = 0;
    createCamera(camera, match, VIEW_FRONT, &width, &height);
    Platform* platform = platformCreateOffscreen(width, height);
    if (platform == NULL) {
        return false;
    }
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    Renderer* renderer = rendererCreate(platform, &match->definitions, &match->definitions.view,
                                        &match->map, &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    int32_t tank = definitionsFindEntityType(&match->definitions, "tank");
    CHECK(tank >= 0);
    /* The log holds one crater, which player 1 saw land unless the test says it did not. */
    static CraterLog craters;
    craters = (CraterLog){.count = 1, .next = 1};
    craters.craters[0] = (Crater){
        .x = (Fixed)(CRATER_X * FIXED_ONE),
        .y = (Fixed)(CRATER_Y * FIXED_ONE),
        .shooterType = (uint16_t)tank,
        .seenBy = seen ? 1U : 2U,
    };
    static WorldSnapshot after;
    worldPublish(&match->world, &after);
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &match->map, &after, &after, 1.0F, &overlay, NULL, NULL, &craters, 0};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, image));
    rendererDestroy(renderer);
    platformDestroy(platform);
    return true;
}

static void checkCraters(const Match* match) {
    Camera camera;
    GraphicsImage clear;
    GraphicsImage seen;
    GraphicsImage unseen;
    CHECK(drawFrame(match, VIEW_FRONT, NULL, NULL, &camera, &clear));
    CHECK(drawAfterLanding(match, true, &camera, &seen));
    CHECK(drawAfterLanding(match, false, &camera, &unseen));
    ScreenPoint middle = cameraToScreen(&camera, CRATER_X, CRATER_Y, 0.0F);
    int ground = brightness(pixelAt(&clear, middle));
    CHECK(brightness(pixelAt(&seen, middle)) * 10 < ground * 8);
    CHECK(brightness(pixelAt(&unseen, middle)) == ground);
    graphicsFreeImage(&clear);
    graphicsFreeImage(&seen);
    graphicsFreeImage(&unseen);
}

/*
 * Draws the match's tick in the front view under the ambient light, in
 * percent, and with a shot's flash at the place when one is given.
 */
static void drawLit(Match* match, const uint16_t ambient[3], const WorldPosition* flash,
                    Camera* camera, GraphicsImage* image) {
    int width = 0;
    int height = 0;
    createCamera(camera, match, VIEW_FRONT, &width, &height);
    Platform* platform = platformCreateOffscreen(width, height);
    CHECK(platform != NULL);
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    GameDefinitions* definitions = &match->definitions;
    uint16_t before[3] = {definitions->view.ambientPercent[0], definitions->view.ambientPercent[1],
                          definitions->view.ambientPercent[2]};
    for (int channel = 0; channel < 3; channel++) {
        definitions->view.ambientPercent[channel] = ambient[channel];
    }
    Renderer* renderer = rendererCreate(platform, definitions, &definitions->view, &match->map,
                                        &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    snapshot.eventCount = 0;
    if (flash != NULL) {
        snapshot.events[snapshot.eventCount++] =
            (WorldEvent){.kind = WORLD_EVENT_SHOT, .position = *flash};
    }
    RenderOverlay overlay = {0};
    RenderScene scene = {definitions, &match->map, &snapshot, &snapshot, 0.0F,
                         &overlay,    NULL,        NULL,      NULL,      -1};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, image));
    rendererDestroy(renderer);
    platformDestroy(platform);
    for (int channel = 0; channel < 3; channel++) {
        definitions->view.ambientPercent[channel] = before[channel];
    }
}

/* Sums the brightness of a square of pixels around the point. */
static long brightnessAround(const GraphicsImage* image, ScreenPoint point, int half) {
    long sum = 0;
    for (int y = -half; y < half; y++) {
        for (int x = -half; x < half; x++) {
            sum +=
                brightness(pixelAt(image, (ScreenPoint){point.x + (float)x, point.y + (float)y}));
        }
    }
    return sum;
}

/*
 * At dusk, an ambient light of forty percent, the ground and the blue
 * outpost's sprite are about that much darker than by day, and the flash
 * of a shot lights the outpost up again around it.
 */
static void checkLighting(Match* match) {
    static const uint16_t day[3] = {100, 100, 100};
    static const uint16_t dusk[3] = {40, 40, 40};
    Camera camera;
    GraphicsImage byDay;
    GraphicsImage atDusk;
    GraphicsImage flashed;
    const MapUnit* outpost = &match->map.units[0];
    WorldPosition place = {outpost->x, outpost->y, 0};
    drawLit(match, day, NULL, &camera, &byDay);
    drawLit(match, dusk, NULL, &camera, &atDusk);
    drawLit(match, dusk, &place, &camera, &flashed);
    ScreenPoint ground = cameraToScreen(&camera, 2.5F, 26.5F, 0.0F);
    long groundDay = brightnessAround(&byDay, ground, 4);
    long groundDusk = brightnessAround(&atDusk, ground, 4);
    CHECK(groundDusk * 10 > groundDay * 3 && groundDusk * 10 < groundDay * 5);
    ScreenPoint sprite = cameraToScreen(&camera, toFloat(outpost->x), toFloat(outpost->y), 0.5F);
    long spriteDay = brightnessAround(&byDay, sprite, 6);
    long spriteDusk = brightnessAround(&atDusk, sprite, 6);
    long spriteFlashed = brightnessAround(&flashed, sprite, 6);
    CHECK(spriteDusk * 10 < spriteDay * 6);
    CHECK(spriteFlashed > spriteDusk + spriteDusk / 5);
    CHECK(graphicsSaveImage(PHANTOM_TEST_OUTPUT "/lightingDay.png", &byDay));
    CHECK(graphicsSaveImage(PHANTOM_TEST_OUTPUT "/lightingDusk.png", &atDusk));
    CHECK(graphicsSaveImage(PHANTOM_TEST_OUTPUT "/lightingFlash.png", &flashed));
    graphicsFreeImage(&byDay);
    graphicsFreeImage(&atDusk);
    graphicsFreeImage(&flashed);
}

/*
 * A ridge raised across the map casts a shadow on the open ground east of
 * it, away from the sun, which is darker there than without the ridge.
 */
static void checkTerrainShadows(Match* match) {
    static const uint16_t day[3] = {100, 100, 100};
    Camera camera;
    GraphicsImage flat;
    GraphicsImage ridged;
    drawLit(match, day, NULL, &camera, &flat);
    GameMap* map = &match->map;
    size_t corners = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    Fixed* saved = malloc(corners * sizeof(Fixed));
    CHECK(saved != NULL);
    memcpy(saved, map->cornerHeights, corners * sizeof(Fixed));
    for (uint32_t row = 0; row <= map->height; row++) {
        map->cornerHeights[row * (map->width + 1) + 6] = 3 * FIXED_ONE;
    }
    drawLit(match, day, NULL, &camera, &ridged);
    memcpy(map->cornerHeights, saved, corners * sizeof(Fixed));
    free(saved);
    ScreenPoint shaded = cameraToScreen(&camera, 7.2F, 20.0F, 0.0F);
    CHECK(brightnessAround(&ridged, shaded, 3) * 10 < brightnessAround(&flat, shaded, 3) * 8);
    CHECK(graphicsSaveImage(PHANTOM_TEST_OUTPUT "/terrainShadow.png", &ridged));
    graphicsFreeImage(&flat);
    graphicsFreeImage(&ridged);
}

/*
 * A view much smaller than the map, near its corner, draws only the
 * terrain's chunks that it meets, and still shows ground, not the
 * background, up to all four of its corners, in both views.
 */
static void checkCulledTerrain(Match* match) {
    ViewProjection views[] = {VIEW_FRONT, VIEW_ISOMETRIC};
    for (size_t number = 0; number < 2; number++) {
        Camera camera;
        ViewDefinition view = match->definitions.view;
        view.projection = views[number];
        cameraCreate(&camera, &view, (float)match->map.width, (float)match->map.height);
        cameraSetViewSize(&camera, 320.0F, 200.0F);
        /* Near the south-western corner the view meets the first chunk alone. */
        cameraCentreOn(&camera, 10.0F, 10.0F);
        CHECK(groundRendererVisibleCells(&camera, match->map.width, match->map.height, 0.0F).left +
                  groundRendererVisibleCells(&camera, match->map.width, match->map.height, 0.0F)
                      .width <=
              32);
        Platform* platform = platformCreateOffscreen(320, 200);
        CHECK(platform != NULL);
        TerrainSet set;
        char error[256];
        CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                        &match->definitions, &set, error, sizeof error));
        Renderer* renderer = rendererCreate(platform, &match->definitions, &view, &match->map, &set,
                                            testContent(PHANTOM_GAME_FOLDER));
        CHECK(renderer != NULL);
        static WorldSnapshot snapshot;
        worldPublish(&match->world, &snapshot);
        RenderOverlay overlay = {0};
        RenderScene scene = {&match->definitions,
                             &match->map,
                             &snapshot,
                             &snapshot,
                             1.0F,
                             &overlay,
                             NULL,
                             NULL,
                             NULL,
                             -1};
        renderFrame(renderer, &camera, &scene);
        GraphicsImage image;
        CHECK(graphicsReadFrame(platform, &image));
        ScreenPoint corners[4] = {{1.0F, 1.0F}, {318.0F, 1.0F}, {1.0F, 198.0F}, {318.0F, 198.0F}};
        for (int corner = 0; corner < 4; corner++) {
            Pixel pixel = pixelAt(&image, corners[corner]);
            CHECK(!(pixel.red == 18 && pixel.green == 20 && pixel.blue == 24));
        }
        graphicsFreeImage(&image);
        rendererDestroy(renderer);
        platformDestroy(platform);
    }
}

/*
 * A saved game's thumbnail shows the whole map within the largest edge,
 * keeping its proportions, with the blue player's entities as blue dots.
 */
static void checkThumbnail(Match* match) {
    int width = 0;
    int height = 0;
    Camera camera;
    createCamera(&camera, match, VIEW_FRONT, &width, &height);
    Platform* thumbnailPlatform = platformCreateOffscreen(64, 64);
    CHECK(thumbnailPlatform != NULL);
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    Renderer* renderer =
        rendererCreate(thumbnailPlatform, &match->definitions, &match->definitions.view,
                       &match->map, &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    RenderOverlay overlay = {0};
    RenderScene scene = {&match->definitions,
                         &match->map,
                         &snapshot,
                         &snapshot,
                         1.0F,
                         &overlay,
                         NULL,
                         NULL,
                         NULL,
                         -1};
    GraphicsImage thumbnail;
    CHECK(rendererThumbnail(renderer, &scene, 192, &thumbnail));
    CHECK(thumbnail.width <= 192 && thumbnail.height <= 192);
    CHECK(thumbnail.width == 192 || thumbnail.height == 192);
    float mapAspect = (float)match->map.width / (float)match->map.height;
    float aspect = (float)thumbnail.width / (float)thumbnail.height;
    CHECK(fabsf(aspect - mapAspect) < 0.05F);
    bool blue = false;
    for (int pixel = 0; pixel < thumbnail.width * thumbnail.height; pixel++) {
        const uint8_t* color = thumbnail.pixels + (size_t)pixel * 4;
        blue |= isBlue((Pixel){color[0], color[1], color[2]});
    }
    CHECK(blue);
    CHECK(graphicsSaveImage(PHANTOM_TEST_OUTPUT "/thumbnail.png", &thumbnail));
    graphicsFreeImage(&thumbnail);
    rendererDestroy(renderer);
    platformDestroy(thumbnailPlatform);
}

int main(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 1};
    CHECK(matchStart(match, &settings));
    ViewProjection views[] = {VIEW_FRONT, VIEW_ISOMETRIC};
    for (size_t index = 0; index < sizeof views / sizeof views[0]; index++) {
        Camera camera;
        GraphicsImage image;
        if (!drawFrame(match, views[index], NULL, NULL, &camera, &image)) {
            fprintf(stderr, "renderTest: no graphics card is available, so the test is skipped\n");
            matchEnd(match);
            free(match);
            return SKIPPED;
        }
        checkFrame(match, &camera, &image);
        graphicsFreeImage(&image);
    }
    CHECK(checkMinimap(match));
    checkMinimapViewer(match);
    checkManyFields(match);
    checkSoftFog(match);
    checkCraters(match);
    checkLighting(match);
    checkTerrainShadows(match);
    checkCulledTerrain(match);
    checkThumbnail(match);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

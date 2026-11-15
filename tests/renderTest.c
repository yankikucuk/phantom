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
#include "engine/terrain/terrainSet.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"
#include "strategy/render/renderer.h"
#include "strategy/simulation/world.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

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
    CHECK(definitionsLoadTerrainSet(PHANTOM_GAME_FOLDER, match->map.terrainSet, &match->definitions,
                                    &set, error, sizeof error));
    ViewDefinition view = match->definitions.view;
    view.projection = projection;
    Renderer* renderer = rendererCreate(platform, &match->definitions, &view, &match->map, &set,
                                        PHANTOM_GAME_FOLDER);
    CHECK(renderer != NULL);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &match->map, &snapshot, &snapshot, 1.0F, &overlay, panel, visibility};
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
 * Draws the first tick after the renderer took the events of a tick in
 * which a tank's shell landed on open ground, seen by the local player or
 * not, and returns the frame. Returns false without a graphics card.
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
    CHECK(definitionsLoadTerrainSet(PHANTOM_GAME_FOLDER, match->map.terrainSet, &match->definitions,
                                    &set, error, sizeof error));
    Renderer* renderer = rendererCreate(platform, &match->definitions, &match->definitions.view,
                                        &match->map, &set, PHANTOM_GAME_FOLDER);
    CHECK(renderer != NULL);
    int32_t tank = definitionsFindEntityType(&match->definitions, "tank");
    CHECK(tank >= 0);
    static WorldSnapshot landing;
    worldPublish(&match->world, &landing);
    landing.eventCount = 1;
    landing.events[0] = (WorldEvent){
        .kind = WORLD_EVENT_IMPACT,
        .entityType = (uint16_t)tank,
        .position = {(Fixed)(CRATER_X * FIXED_ONE), (Fixed)(CRATER_Y * FIXED_ONE), 0},
    };
    size_t cellCount = (size_t)match->map.width * match->map.height;
    uint8_t* cells = calloc(cellCount, 1);
    CHECK(cells != NULL);
    VisibilityView unseen = {cells, match->map.width, match->map.height};
    rendererTakeEvents(renderer, &landing, seen ? NULL : &unseen);
    free(cells);
    static WorldSnapshot after;
    worldPublish(&match->world, &after);
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &match->map, &after, &after, 1.0F, &overlay, NULL, NULL};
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
    checkSoftFog(match);
    checkCraters(match);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

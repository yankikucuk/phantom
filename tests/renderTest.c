/*
 * Draws the test map offscreen on the graphics card and reads the frame
 * back, in both views. The background must surround the map, the terrain
 * must show its materials, with dark rock in the middle of a cliff, and
 * the entities must appear in their owner's colour through the mask of
 * their atlas, at the place where the camera puts them, whether they are
 * drawn from sprites or as placeholders.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "data/terrainSet.h"
#include "match/match.h"
#include "platform/graphics.h"
#include "render/camera.h"
#include "render/renderer.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    SKIPPED = 77,
    MARGIN = 32,
};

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

/* Draws the match's first tick in the view and returns the frame, or false without a GPU. */
static bool drawFrame(const Match* match, ViewProjection projection, Camera* camera,
                      GraphicsImage* image) {
    int width = 0;
    int height = 0;
    createCamera(camera, match, projection, &width, &height);
    Platform* platform = platformCreateOffscreen(width, height);
    if (platform == NULL) {
        return false;
    }
    TerrainSet set;
    char error[256];
    CHECK(terrainSetLoad(PHANTOM_GAME_FOLDER, match->map.terrainSet, &match->definitions, &set,
                         error, sizeof error));
    ViewDefinition view = match->definitions.view;
    view.projection = projection;
    Renderer* renderer = rendererCreate(platform, &match->definitions, &view, &match->map, &set,
                                        PHANTOM_GAME_FOLDER);
    CHECK(renderer != NULL);
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &match->map, &snapshot, &snapshot, 1.0F, &overlay, NULL, NULL};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, image));
    CHECK(image->width == width && image->height == height);
    rendererDestroy(renderer);
    platformDestroy(platform);
    return true;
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
            bool shows = blue ? pixel.blue > pixel.red + 80 && pixel.blue > pixel.green + 30
                              : pixel.red > pixel.blue + 80 && pixel.red > pixel.green + 80;
            if (shows) {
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

int main(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 1};
    CHECK(matchStart(match, &settings));
    ViewProjection views[] = {VIEW_FRONT, VIEW_ISOMETRIC};
    for (size_t index = 0; index < sizeof views / sizeof views[0]; index++) {
        Camera camera;
        GraphicsImage image;
        if (!drawFrame(match, views[index], &camera, &image)) {
            fprintf(stderr, "renderTest: no graphics card is available, so the test is skipped\n");
            matchEnd(match);
            free(match);
            return SKIPPED;
        }
        checkFrame(match, &camera, &image);
        graphicsFreeImage(&image);
    }
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

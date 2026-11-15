/*
 * Draws the skirmish map with the committed sprites on the graphics card,
 * in both views, and saves each frame as a PNG file in the test output.
 * The tanks face north and south while their turrets turn toward each
 * other. The test finds pixels in the packed frames themselves and checks
 * the drawn frame there: a pixel of a tank that takes the owner's colour
 * must show that player's colour, and a pixel of the outpost's shadow that
 * the outpost does not cover must darken the ground that a frame without
 * entities shows. A tank's shell in flight must be drawn from the shell
 * sprite at its height, not as the dot of projectiles without one.
 *
 * The tank's turret turns about a pivot ahead of the hull's middle, so the
 * turret's owner-coloured pixels must show the owner's colour where the
 * pivot of the hull's facing puts them. shadowMaskTest checks that
 * overlapping shadows darken the ground once.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/camera.h"
#include "engine/render/spriteIndex.h"
#include "engine/terrain/terrainSet.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"
#include "strategy/render/renderer.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SKIPPED = 77,
    MARGIN = 32,
    /*
     * After a second and a half the turrets have turned, and the first shots
     * were fired long enough ago that no shot line crosses the tanks.
     */
    TICKS = 45,
};

typedef struct Pixel {
    int red;
    int green;
    int blue;
} Pixel;

/* The packed sprites of one view at the smallest scale, which a frame dump draws. */
typedef struct Sheet {
    SpriteIndex index;
    GraphicsImage colors[SPRITE_INDEX_MAX_PAGES];
    GraphicsImage masks[SPRITE_INDEX_MAX_PAGES];
    uint32_t ratio;
} Sheet;

/* Returns a pixel of an image, measured at the largest scale, from the image's page of a layer. */
static const uint8_t* sheetPixel(const GraphicsImage pages[], const Sheet* sheet,
                                 const SpriteImage* image, uint32_t x, uint32_t y) {
    const GraphicsImage* page = &pages[image->page];
    uint32_t pageX = (image->x + x) / sheet->ratio;
    uint32_t pageY = (image->y + y) / sheet->ratio;
    return page->pixels + ((size_t)pageY * (size_t)page->width + pageX) * 4;
}

static void loadSheet(const char* view, Sheet* sheet) {
    char folder[512];
    char error[256];
    snprintf(folder, sizeof folder, "%s/sprites/%s", PHANTOM_GAME_FOLDER, view);
    CHECK(spriteIndexLoad(folder, &sheet->index, error, sizeof error));
    uint32_t smallest = sheet->index.scales[sheet->index.scaleCount - 1];
    for (uint32_t page = 0; page < sheet->index.pageCount; page++) {
        char name[64];
        char path[600];
        spritePageFileName("color", page, smallest, name, sizeof name);
        snprintf(path, sizeof path, "%s/%s", folder, name);
        CHECK(graphicsLoadImage(path, &sheet->colors[page]));
        spritePageFileName("mask", page, smallest, name, sizeof name);
        snprintf(path, sizeof path, "%s/%s", folder, name);
        CHECK(graphicsLoadImage(path, &sheet->masks[page]));
    }
    sheet->ratio = sheet->index.scales[0] / smallest;
}

static void releaseSheet(Sheet* sheet) {
    for (uint32_t page = 0; page < sheet->index.pageCount; page++) {
        graphicsFreeImage(&sheet->colors[page]);
        graphicsFreeImage(&sheet->masks[page]);
    }
    spriteIndexRelease(&sheet->index);
}

static Pixel framePixel(const GraphicsImage* frame, float x, float y) {
    const uint8_t* bytes =
        frame->pixels + ((size_t)lroundf(y) * (size_t)frame->width + (size_t)lroundf(x)) * 4;
    return (Pixel){bytes[0], bytes[1], bytes[2]};
}

static int brightness(Pixel pixel) {
    return pixel.red + pixel.green + pixel.blue;
}

/* Returns the first image of a part's first animation in the facing closest to the angle. */
static const SpriteImage* imageOf(const SpriteIndex* index, const char* name, uint32_t partNumber,
                                  Angle angle, bool shadow) {
    int32_t number = spriteIndexFind(index, name);
    CHECK(number >= 0);
    const Sprite* sprite = &index->sprites[number];
    const SpritePart* part = &index->parts[sprite->firstPart + partNumber];
    const SpriteAnimation* animation = &index->animations[part->firstAnimation];
    uint32_t facing = spriteFacingIndex(angle, sprite->facingCount);
    uint32_t first = shadow ? animation->firstShadow : animation->firstImage;
    return &index->images[first + facing * animation->frameCount];
}

/* Draws the snapshot into a new image, or returns false when there is no graphics card. */
static bool drawFrame(const Match* match, const WorldSnapshot* snapshot, const Camera* camera,
                      ViewDefinition view, GraphicsImage* frame) {
    Platform* platform = platformCreateOffscreen((int)camera->viewWidth, (int)camera->viewHeight);
    if (platform == NULL) {
        return false;
    }
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    Renderer* renderer = rendererCreate(platform, &match->definitions, &view, &match->map, &set,
                                        testContent(PHANTOM_GAME_FOLDER));
    CHECK(renderer != NULL);
    RenderOverlay overlay = {0};
    RenderScene scene = {
        &match->definitions, &match->map, snapshot, snapshot, 1.0F, &overlay, NULL, NULL, NULL, -1};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, frame));
    rendererDestroy(renderer);
    platformDestroy(platform);
    return true;
}

static ScreenPoint anchorOf(const Camera* camera, const EntityView* entity) {
    ScreenPoint point = cameraToScreen(camera, (float)entity->position.x / FIXED_ONE,
                                       (float)entity->position.y / FIXED_ONE, 0.0F);
    return (ScreenPoint){roundf(point.x), roundf(point.y)};
}

/* A pixel of the tank that takes the owner's colour must show the player's colour. */
static void checkOwnerColour(const GraphicsImage* frame, const Sheet* sheet, const Camera* camera,
                             const EntityView* tank, bool blue) {
    const SpriteImage* image = imageOf(&sheet->index, "tank", 0, tank->facing, false);
    ScreenPoint anchor = anchorOf(camera, tank);
    uint32_t checked = 0;
    for (uint32_t y = 0; y < image->height && checked < 8; y += sheet->ratio) {
        for (uint32_t x = 0; x < image->width && checked < 8; x += sheet->ratio) {
            const uint8_t* color = sheetPixel(sheet->colors, sheet, image, x, y);
            const uint8_t* mask = sheetPixel(sheet->masks, sheet, image, x, y);
            if (color[3] < 255 || mask[0] < 250 || color[0] < 120) {
                continue;
            }
            float left = anchor.x + ((float)x - (float)image->anchorX) / (float)sheet->ratio;
            float top = anchor.y + ((float)y - (float)image->anchorY) / (float)sheet->ratio;
            /* The turret may cover the hull, so a pixel is only checked when it shows a player's
             * colour. */
            Pixel pixel = framePixel(frame, left, top);
            bool owned = blue ? pixel.blue > pixel.red + 60 : pixel.red > pixel.blue + 60;
            bool other = blue ? pixel.red > pixel.blue + 60 : pixel.blue > pixel.red + 60;
            CHECK(!other);
            checked += owned;
        }
    }
    CHECK(checked == 8);
}

/* A strong pixel of the outpost's shadow that its body leaves uncovered must darken the ground. */
static void checkShadow(const GraphicsImage* frame, const GraphicsImage* ground, const Sheet* sheet,
                        const Camera* camera, const EntityView* outpost) {
    const SpriteImage* shadow = imageOf(&sheet->index, "outpost", 0, 0, true);
    const SpriteImage* body = imageOf(&sheet->index, "outpost", 0, 0, false);
    ScreenPoint anchor = anchorOf(camera, outpost);
    uint32_t checked = 0;
    for (uint32_t y = 0; y < shadow->height; y += sheet->ratio) {
        for (uint32_t x = 0; x < shadow->width; x += sheet->ratio) {
            if (sheetPixel(sheet->colors, sheet, shadow, x, y)[3] < 110) {
                continue;
            }
            int32_t bodyX = (int32_t)x - shadow->anchorX + body->anchorX;
            int32_t bodyY = (int32_t)y - shadow->anchorY + body->anchorY;
            bool insideBody = bodyX >= 0 && bodyY >= 0 && (uint32_t)bodyX < body->width &&
                              (uint32_t)bodyY < body->height;
            if (insideBody &&
                sheetPixel(sheet->colors, sheet, body, (uint32_t)bodyX, (uint32_t)bodyY)[3] > 0) {
                continue;
            }
            float left = anchor.x + ((float)x - (float)shadow->anchorX) / (float)sheet->ratio;
            float top = anchor.y + ((float)y - (float)shadow->anchorY) / (float)sheet->ratio;
            int shaded = brightness(framePixel(frame, left, top));
            int open = brightness(framePixel(ground, left, top));
            CHECK(shaded * 10 < open * 8);
            checked++;
        }
    }
    CHECK(checked >= 4);
}

/*
 * Draws a snapshot that holds nothing but one of the tank's shells high
 * over the middle of the map, and checks that the pixels of the shell's
 * image change the ground there, while the dot of a projectile without a
 * sprite appears nowhere near.
 */
static void checkShell(const Match* match, const Sheet* sheet, const Camera* camera,
                       ViewDefinition view, const GraphicsImage* ground) {
    int32_t tank = definitionsFindEntityType(&match->definitions, "tank");
    CHECK(tank >= 0 &&
          strcmp(match->definitions.entityTypes[tank].weapon.projectile.sprite, "shell") == 0);
    static WorldSnapshot flight;
    flight = (WorldSnapshot){.tick = TICKS, .projectileCount = 1};
    float x = (float)match->map.width / 2.0F;
    float y = (float)match->map.height / 2.0F;
    float z = 1.5F;
    flight.projectiles[0] = (ProjectileView){
        .serial = 1,
        .position = {(Fixed)(x * FIXED_ONE), (Fixed)(y * FIXED_ONE), (Fixed)(z * FIXED_ONE)},
        .owner = 0,
        .shooterType = (uint16_t)tank,
    };
    GraphicsImage frame;
    CHECK(drawFrame(match, &flight, camera, view, &frame));
    const SpriteImage* image = imageOf(&sheet->index, "shell", 0, 0, false);
    ScreenPoint head = cameraToScreen(camera, x, y, z);
    ScreenPoint anchor = {roundf(head.x), roundf(head.y)};
    uint32_t changed = 0;
    for (uint32_t row = 0; row < image->height; row += sheet->ratio) {
        for (uint32_t column = 0; column < image->width; column += sheet->ratio) {
            if (sheetPixel(sheet->colors, sheet, image, column, row)[3] < 200) {
                continue;
            }
            float left = anchor.x + ((float)column - (float)image->anchorX) / (float)sheet->ratio;
            float top = anchor.y + ((float)row - (float)image->anchorY) / (float)sheet->ratio;
            Pixel drawn = framePixel(&frame, left, top);
            Pixel open = framePixel(ground, left, top);
            changed += abs(brightness(drawn) - brightness(open)) > 30;
        }
    }
    CHECK(changed >= 4);
    for (int offsetY = -3; offsetY <= 3; offsetY++) {
        for (int offsetX = -3; offsetX <= 3; offsetX++) {
            Pixel pixel = framePixel(&frame, head.x + (float)offsetX, head.y + (float)offsetY);
            bool dot = pixel.red > 240 && pixel.green > 200 && pixel.green < 228 &&
                       pixel.blue > 105 && pixel.blue < 135;
            CHECK(!dot);
        }
    }
    graphicsFreeImage(&frame);
}

/* Returns the anchor of a tank's turret: the tank's anchor moved to the pivot of its facing. */
static ScreenPoint turretAnchorOf(const Sheet* sheet, const Camera* camera,
                                  const EntityView* tank) {
    int32_t number = spriteIndexFind(&sheet->index, "tank");
    CHECK(number >= 0);
    const Sprite* sprite = &sheet->index.sprites[number];
    const SpritePart* turret = &sheet->index.parts[sprite->firstPart + 1];
    SpritePivot pivot = spritePartPivot(&sheet->index, sprite, turret, tank->facing);
    ScreenPoint anchor = anchorOf(camera, tank);
    return (ScreenPoint){roundf(anchor.x + (float)pivot.x / (float)sheet->ratio),
                         roundf(anchor.y + (float)pivot.y / (float)sheet->ratio)};
}

/*
 * Nearly every bright owner-coloured pixel of the turret must show the
 * player's colour at its place around the turret's anchor. Drawn at the
 * hull's anchor instead, a part of them falls on the hull's steel.
 */
static void checkTurret(const GraphicsImage* frame, const Sheet* sheet, const Camera* camera,
                        const EntityView* tank, bool blue) {
    const SpriteImage* image = imageOf(&sheet->index, "tank", 1, tank->turretFacing, false);
    ScreenPoint anchor = turretAnchorOf(sheet, camera, tank);
    uint32_t total = 0;
    uint32_t owned = 0;
    for (uint32_t y = 0; y < image->height; y += sheet->ratio) {
        for (uint32_t x = 0; x < image->width; x += sheet->ratio) {
            const uint8_t* color = sheetPixel(sheet->colors, sheet, image, x, y);
            const uint8_t* mask = sheetPixel(sheet->masks, sheet, image, x, y);
            if (color[3] < 255 || mask[0] < 250 || color[0] < 120) {
                continue;
            }
            float left = anchor.x + ((float)x - (float)image->anchorX) / (float)sheet->ratio;
            float top = anchor.y + ((float)y - (float)image->anchorY) / (float)sheet->ratio;
            Pixel pixel = framePixel(frame, left, top);
            total++;
            owned += blue ? pixel.blue > pixel.red + 60 : pixel.red > pixel.blue + 60;
        }
    }
    CHECK(total >= 8 && owned * 20 >= total * 19);
}

static Angle turnBetween(Angle first, Angle second) {
    int32_t difference = angleDifference(first, second);
    return (Angle)(difference < 0 ? -difference : difference);
}

/* Draws one view, saves it, and checks owner colours, turrets and the shadow. */
static bool checkView(const Match* match, const WorldSnapshot* snapshot, ViewProjection projection,
                      const char* name) {
    ViewDefinition view = match->definitions.view;
    view.projection = projection;
    Camera camera;
    cameraCreate(&camera, &view, (float)match->map.width, (float)match->map.height);
    float width = 0.0F;
    float height = 0.0F;
    cameraMapExtent(&camera, &width, &height);
    cameraSetViewSize(&camera, ceilf(width) + 2 * MARGIN, ceilf(height) + 2 * MARGIN);
    GraphicsImage frame;
    GraphicsImage ground;
    static WorldSnapshot empty;
    empty.tick = snapshot->tick;
    if (!drawFrame(match, snapshot, &camera, view, &frame)) {
        return false;
    }
    CHECK(drawFrame(match, &empty, &camera, view, &ground));
    char path[512];
    snprintf(path, sizeof path, "%s/skirmish%s.png", PHANTOM_TEST_OUTPUT, name);
    CHECK(graphicsSaveImage(path, &frame));
    printf("spriteTest: saved %s\n", path);

    Sheet sheet;
    loadSheet(projection == VIEW_FRONT ? "front" : "isometric", &sheet);
    /* The map lists the blue outpost first, then the blue tanks, and later the red tanks. */
    static const uint32_t tankSlots[] = {1, 2, 6, 7};
    const EntityView* entities = snapshot->entities;
    for (size_t number = 0; number < sizeof tankSlots / sizeof tankSlots[0]; number++) {
        const EntityView* tank = &entities[tankSlots[number]];
        CHECK(turnBetween(tank->facing, tank->turretFacing) > ANGLE_QUARTER_TURN / 2);
        checkOwnerColour(&frame, &sheet, &camera, tank, tank->owner == 0);
        checkTurret(&frame, &sheet, &camera, tank, tank->owner == 0);
    }
    checkShadow(&frame, &ground, &sheet, &camera, &entities[0]);
    checkShell(match, &sheet, &camera, view, &ground);
    releaseSheet(&sheet);
    graphicsFreeImage(&frame);
    graphicsFreeImage(&ground);
    return true;
}

int main(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "skirmish", .seed = 1};
    CHECK(matchStart(match, &settings));
    while (match->world.tick < TICKS) {
        matchStep(match);
    }
    static WorldSnapshot snapshot;
    worldPublish(&match->world, &snapshot);
    /* The ten fighters and the refinery and harvester of each side are all alive. */
    CHECK(snapshot.entityCount == 14);
    bool drawn = checkView(match, &snapshot, VIEW_FRONT, "Front") &&
                 checkView(match, &snapshot, VIEW_ISOMETRIC, "Isometric");
    matchEnd(match);
    free(match);
    if (!drawn) {
        fprintf(stderr, "spriteTest: no graphics card is available, so the test is skipped\n");
        return SKIPPED;
    }
    return EXIT_SUCCESS;
}

/*
 * Tests the frame index of the sprites: loading the committed index of the
 * test game in both views, writing an index and reading it back unchanged,
 * rejecting an image that lies outside its page, and mapping facing angles
 * to the nearest rendered facing, including the angles exactly between
 * two facings and those next to a full turn.
 *
 * The tank's turret turns about a pivot ahead of the hull's middle. Its
 * pivots in the committed index must be the recipe's pivot as the camera
 * of each view sees it in every facing, which is where the renderer
 * anchors the turret and its shadow, and an index of the first format,
 * which has no pivots, must still load.
 */

#include "engine/render/spriteIndex.h"
#include "check.h"
#include "strategy/art/recipe.h"
#include "strategy/art/spritePackage.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* The camera of the isometric view is turned by this many degrees about the vertical axis. */
static const double ISOMETRIC_TURN_DEGREES = -45.0;

static const Sprite* findSprite(const SpriteIndex* index, const char* name) {
    int32_t number = spriteIndexFind(index, name);
    CHECK(number >= 0);
    return &index->sprites[number];
}

/*
 * Projects a point on the ground, given in cells and turned by the facing,
 * through the camera that renderSprites.py aims at the view: turned about
 * the vertical axis by the view's turn and tilted down by the pitch. It
 * returns the point in pixels at the largest scale from the anchor.
 */
static void projectGroundPoint(const SpriteIndex* index, double x, double y, double facing,
                               double* across, double* down) {
    const double degrees = 3.14159265358979323846 / 180.0;
    double turn = index->projection == VIEW_ISOMETRIC ? ISOMETRIC_TURN_DEGREES * degrees : 0.0;
    double pitch = (double)index->pitchDegrees * degrees;
    double turnedX = x * cos(facing) - y * sin(facing);
    double turnedY = x * sin(facing) + y * cos(facing);
    double pixelsPerUnit = (double)index->pixelsPerCell * (double)index->scales[0];
    /* The camera's right is (cos turn, sin turn, 0) and its up on the ground is foreshortened. */
    *across = (turnedX * cos(turn) + turnedY * sin(turn)) * pixelsPerUnit;
    *down = -(-turnedX * sin(turn) + turnedY * cos(turn)) * sin(pitch) * pixelsPerUnit;
}

/*
 * The turret's pivot in every facing must be the recipe's pivot projected
 * through the view's camera, to the pixel, and the renderer's lookup must
 * choose the pivot of the facing that the hull shows.
 */
static void checkPivots(const SpriteIndex* index, const Sprite* tank, const SpritePart* turret,
                        ViewProjection projection) {
    Recipe recipe;
    char error[256];
    CHECK(recipeLoad(PHANTOM_GAME_FOLDER, "tank", &recipe, error, sizeof error));
    double pivotX = (double)recipe.parts[1].pivotX / FIXED_ONE;
    double pivotY = (double)recipe.parts[1].pivotY / FIXED_ONE;
    CHECK(pivotX > 0.1 && pivotY == 0.0);
    for (uint32_t facing = 0; facing < tank->facingCount; facing++) {
        double angle = 2.0 * 3.14159265358979323846 * facing / tank->facingCount;
        double across = 0.0;
        double down = 0.0;
        projectGroundPoint(index, pivotX, pivotY, angle, &across, &down);
        Angle hull = (Angle)(facing * (2U * ANGLE_HALF_TURN / tank->facingCount));
        SpritePivot pivot = spritePartPivot(index, tank, turret, hull);
        CHECK(fabs((double)pivot.x - across) <= 1.0 && fabs((double)pivot.y - down) <= 1.0);
    }
    /* Facing east the pivot lies ahead along the camera's right in the front view only. */
    SpritePivot east = spritePartPivot(index, tank, turret, 0);
    if (projection == VIEW_FRONT) {
        CHECK(east.x > 10 && east.y == 0);
    } else {
        CHECK(east.x > 5 && east.y < -2);
    }
    /* A part without pivots stays on the sprite's anchor. */
    SpritePivot hull = spritePartPivot(index, tank, &index->parts[tank->firstPart], 0);
    CHECK(hull.x == 0 && hull.y == 0);
}

static void checkCommittedView(const char* view, ViewProjection projection) {
    char folder[512];
    char error[256];
    snprintf(folder, sizeof folder, "%s/sprites/%s", PHANTOM_GAME_FOLDER, view);
    SpriteIndex index;
    bool loaded = spriteIndexLoad(folder, &index, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    CHECK(index.projection == projection);
    CHECK(index.pitchDegrees == 45 && index.pixelsPerCell == 32);
    CHECK(index.scaleCount == 3 && index.scales[0] == 4 && index.scales[2] == 1);

    const Sprite* tank = findSprite(&index, "tank");
    CHECK(tank->facingCount == 32 && tank->partCount == 2);
    const SpritePart* hull = &index.parts[tank->firstPart];
    const SpritePart* turret = &index.parts[tank->firstPart + 1];
    CHECK(strcmp(hull->name, "hull") == 0 && !hull->turns);
    CHECK(strcmp(turret->name, "turret") == 0 && turret->turns);
    CHECK(index.animations[hull->firstAnimation].hasShadows);
    CHECK(index.animations[turret->firstAnimation].hasShadows);
    CHECK(!hull->hasPivots && turret->hasPivots);
    checkPivots(&index, tank, turret, projection);

    const Sprite* rifleman = findSprite(&index, "rifleman");
    CHECK(rifleman->facingCount == 16 && rifleman->partCount == 1);
    const SpritePart* body = &index.parts[rifleman->firstPart];
    CHECK(body->animationCount == 2);
    const SpriteAnimation* move = &index.animations[body->firstAnimation + 1];
    CHECK(strcmp(move->name, "move") == 0 && move->frameCount == 8 && move->framesPerSecond > 0);

    /* Every visible frame keeps its anchor and rectangle aligned for the smallest level. */
    for (uint32_t number = 0; number < index.imageCount; number++) {
        const SpriteImage* image = &index.images[number];
        CHECK(image->x % 16 == 0 && image->y % 16 == 0);
        CHECK(image->width % 16 == 0 && image->height % 16 == 0);
        CHECK(image->anchorX % 16 == 0 && image->anchorY % 16 == 0);
    }
    const Sprite* outpost = findSprite(&index, "outpost");
    CHECK(outpost->facingCount == 1);
    const SpriteBounds* box = &index.bounds[outpost->firstBounds];
    CHECK(box->left < 0 && box->right > 0 && box->top < 0 && box->bottom > 0);
    spriteIndexRelease(&index);
}

/* Builds a small index of one sprite with two facings and one turning part with pivots. */
static void buildIndex(SpriteIndex* index, Sprite* sprite, SpritePart* part,
                       SpriteAnimation* animation, SpriteImage images[4], SpriteBounds bounds[2],
                       SpritePivot pivots[2]) {
    *index = (SpriteIndex){
        .projection = VIEW_ISOMETRIC,
        .pitchDegrees = 30,
        .pixelsPerCell = 24,
        .scaleCount = 2,
        .scales = {2, 1},
        .pageCount = 1,
        .pageWidths = {256},
        .pageHeights = {128},
        .spriteCount = 1,
        .sprites = sprite,
        .partCount = 1,
        .parts = part,
        .animationCount = 1,
        .animations = animation,
        .imageCount = 4,
        .images = images,
        .boundsCount = 2,
        .bounds = bounds,
        .pivotCount = 2,
        .pivots = pivots,
    };
    *sprite = (Sprite){.name = "crate", .facingCount = 2, .partCount = 1};
    *part = (SpritePart){.name = "box", .turns = true, .animationCount = 1, .hasPivots = true};
    *animation =
        (SpriteAnimation){.name = "idle", .frameCount = 1, .hasShadows = true, .firstShadow = 2};
    for (uint32_t number = 0; number < 4; number++) {
        images[number] = (SpriteImage){0, 8 + 40 * number, 8, 32, 24, 16, -4 + (int32_t)number};
    }
    bounds[0] = (SpriteBounds){-10, -20, 10, 4};
    bounds[1] = (SpriteBounds){-12, -18, 12, 6};
    pivots[0] = (SpritePivot){12, 0};
    pivots[1] = (SpritePivot){-7, -5};
}

static void testWriteAndRead(void) {
    SpriteIndex written;
    Sprite sprite;
    SpritePart part;
    SpriteAnimation animation;
    SpriteImage images[4];
    SpriteBounds bounds[2];
    SpritePivot pivots[2];
    buildIndex(&written, &sprite, &part, &animation, images, bounds, pivots);
    const char* folder = PHANTOM_TEST_OUTPUT "/spriteIndex";
    CHECK(packageMakeFolders(folder));
    CHECK(spriteIndexWrite(folder, &written, "Test Game"));

    SpriteIndex read;
    char error[256];
    CHECK(spriteIndexLoad(folder, &read, error, sizeof error));
    CHECK(read.projection == VIEW_ISOMETRIC && read.pitchDegrees == 30);
    CHECK(read.pixelsPerCell == 24 && read.scaleCount == 2 && read.scales[1] == 1);
    CHECK(read.pageCount == 1 && read.pageWidths[0] == 256 && read.pageHeights[0] == 128);
    CHECK(read.spriteCount == 1 && strcmp(read.sprites[0].name, "crate") == 0);
    CHECK(read.parts[0].turns && strcmp(read.parts[0].name, "box") == 0);
    CHECK(read.animations[0].hasShadows && read.animations[0].firstShadow == 2);
    CHECK(read.imageCount == 4 && read.boundsCount == 2);
    CHECK(memcmp(read.images, images, sizeof images) == 0);
    CHECK(memcmp(read.bounds, bounds, sizeof bounds) == 0);
    CHECK(read.parts[0].hasPivots && read.pivotCount == 2);
    CHECK(memcmp(read.pivots, pivots, sizeof pivots) == 0);
    spriteIndexRelease(&read);

    /* An image that reaches past the right edge of its page is refused. */
    images[3].x = 240;
    CHECK(spriteIndexWrite(folder, &written, "Test Game"));
    CHECK(!spriteIndexLoad(folder, &read, error, sizeof error));
    CHECK(strstr(error, "outside its page") != NULL);
}

/* Writes a file of the given text. */
static void writeText(const char* path, const char* text) {
    FILE* file = fopen(path, "w");
    CHECK(file != NULL);
    fputs(text, file);
    fclose(file);
}

/*
 * An index of format 1 has no pivots, and only its first part has
 * shadows, which it must list. Such an index still loads, and its turning
 * part stays on the sprite's anchor.
 */
static void testFirstFormat(void) {
    const char* folder = PHANTOM_TEST_OUTPUT "/spriteIndexFirst";
    CHECK(packageMakeFolders(folder));
    writeText(PHANTOM_TEST_OUTPUT "/spriteIndexFirst/index.lua",
              "spriteIndex = { format = 1, view = \"front\", pitch = 45, pixelsPerCell = 32,\n"
              "  scales = { 1 }, pages = { { width = 64, height = 64 } },\n"
              "  sprites = { { name = \"tank\", facings = 1, bounds = { { -4, -4, 4, 4 } },\n"
              "    parts = {\n"
              "      { name = \"hull\", animations = { { name = \"idle\", frames = 1,\n"
              "        framesPerSecond = 0, images = { { 1, 0, 0, 16, 16, 8, 8 } },\n"
              "        shadows = { { 1, 16, 0, 16, 16, 8, 8 } } } } },\n"
              "      { name = \"turret\", turns = true, animations = { { name = \"idle\",\n"
              "        frames = 1, framesPerSecond = 0,\n"
              "        images = { { 1, 32, 0, 16, 16, 8, 8 } } } } } } } } }\n");
    SpriteIndex index;
    char error[256];
    bool loaded = spriteIndexLoad(folder, &index, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded && index.spriteCount == 1 && index.pivotCount == 0);
    const SpritePart* turret = &index.parts[1];
    CHECK(index.animations[0].hasShadows && !index.animations[1].hasShadows);
    SpritePivot pivot = spritePartPivot(&index, &index.sprites[0], turret, 0);
    CHECK(!turret->hasPivots && pivot.x == 0 && pivot.y == 0);
    spriteIndexRelease(&index);
}

static void testFacingIndex(void) {
    /* With 32 facings, each facing covers 2048 steps centred on its own angle. */
    CHECK(spriteFacingIndex(0, 32) == 0);
    CHECK(spriteFacingIndex(1023, 32) == 0);
    CHECK(spriteFacingIndex(1024, 32) == 1);
    CHECK(spriteFacingIndex(2048, 32) == 1);
    CHECK(spriteFacingIndex(ANGLE_QUARTER_TURN, 32) == 8);
    CHECK(spriteFacingIndex(ANGLE_HALF_TURN, 32) == 16);
    CHECK(spriteFacingIndex(64511, 32) == 31);
    CHECK(spriteFacingIndex(64512, 32) == 0);
    CHECK(spriteFacingIndex(65535, 32) == 0);
    /* With 16 facings the borders lie twice as far apart. */
    CHECK(spriteFacingIndex(2047, 16) == 0);
    CHECK(spriteFacingIndex(2048, 16) == 1);
    CHECK(spriteFacingIndex(63487, 16) == 15);
    CHECK(spriteFacingIndex(63488, 16) == 0);
    /* A single facing serves every angle. */
    CHECK(spriteFacingIndex(0, 1) == 0 && spriteFacingIndex(40000, 1) == 0);
}

int main(void) {
    checkCommittedView("front", VIEW_FRONT);
    checkCommittedView("isometric", VIEW_ISOMETRIC);
    testWriteAndRead();
    testFirstFormat();
    testFacingIndex();
    return EXIT_SUCCESS;
}

/*
 * Tests the camera in the front and the isometric view: picking the ground
 * under a screen point finds the world point that the camera drew there,
 * points outside the map are refused, the grid appears as squares or as
 * diamonds, scrolling slides the picture by the asked distance, zooming
 * keeps the ground under its anchor and scales the picture, and the
 * matrix for the graphics card agrees with the camera's own projection.
 */

#include "engine/render/camera.h"
#include "check.h"
#include "engine/render/groundRenderer.h"

#include <math.h>

static const float TOLERANCE = 0.001F;

static bool near(float first, float second) {
    return fabsf(first - second) < TOLERANCE * fmaxf(1.0F, fabsf(first));
}

static Camera makeCamera(ViewProjection projection) {
    ViewDefinition view = {.projection = projection, .pitchDegrees = 45, .pixelsPerCell = 32};
    Camera camera;
    cameraCreate(&camera, &view, 48.0F, 32.0F);
    cameraSetViewSize(&camera, 800.0F, 600.0F);
    return camera;
}

/* Every point of the map drawn on the screen is picked back at the same world point. */
static void testPickingFindsDrawnPoints(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    cameraScroll(&camera, 37.0F, -21.0F);
    for (int row = 0; row < 21; row++) {
        for (int column = 0; column < 27; column++) {
            float x = 0.25F + 1.75F * (float)column;
            float y = 0.25F + 1.5F * (float)row;
            float pickedX = 0.0F;
            float pickedY = 0.0F;
            CHECK(
                cameraPickGround(&camera, cameraToScreen(&camera, x, y, 0.0F), &pickedX, &pickedY));
            CHECK(near(pickedX, x) && near(pickedY, y));
        }
    }
}

/* The middle of the view shows the centre, and points beyond the map's edges are refused. */
static void testPickingRefusesOutside(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    float x = 0.0F;
    float y = 0.0F;
    CHECK(cameraPickGround(&camera, (ScreenPoint){400.0F, 300.0F}, &x, &y));
    CHECK(near(x, camera.centreX) && near(y, camera.centreY));
    ScreenPoint beyondWest = cameraToScreen(&camera, -0.5F, 10.0F, 0.0F);
    ScreenPoint beyondNorth = cameraToScreen(&camera, 10.0F, 32.5F, 0.0F);
    CHECK(!cameraPickGround(&camera, beyondWest, &x, &y));
    CHECK(!cameraPickGround(&camera, beyondNorth, &x, &y));
}

static void testFrontViewShowsSquares(void) {
    Camera camera = makeCamera(VIEW_FRONT);
    ScreenPoint southWest = cameraToScreen(&camera, 10.0F, 10.0F, 0.0F);
    ScreenPoint southEast = cameraToScreen(&camera, 11.0F, 10.0F, 0.0F);
    ScreenPoint northWest = cameraToScreen(&camera, 10.0F, 11.0F, 0.0F);
    CHECK(near(southEast.x - southWest.x, 32.0F) && near(southEast.y, southWest.y));
    CHECK(near(northWest.y - southWest.y, -32.0F) && near(northWest.x, southWest.x));
}

/* A cell is a diamond: its northern and southern corners line up, and so do the others. */
static void testIsometricViewShowsDiamonds(void) {
    Camera camera = makeCamera(VIEW_ISOMETRIC);
    ScreenPoint south = cameraToScreen(&camera, 10.0F, 10.0F, 0.0F);
    ScreenPoint east = cameraToScreen(&camera, 11.0F, 10.0F, 0.0F);
    ScreenPoint north = cameraToScreen(&camera, 11.0F, 11.0F, 0.0F);
    ScreenPoint west = cameraToScreen(&camera, 10.0F, 11.0F, 0.0F);
    CHECK(near(south.x, north.x) && near(east.y, west.y));
    CHECK(north.y < east.y && east.y < south.y && west.x < south.x && south.x < east.x);
    /* At a pitch of 45 degrees, a diamond is the square root of two times as wide as tall. */
    float width = east.x - west.x;
    float height = south.y - north.y;
    CHECK(near(width, 32.0F * sqrtf(2.0F)) && near(width / height, sqrtf(2.0F)));
}

/* Scrolling moves the picture so that the world point under the middle moves by the distance. */
static void testScrolling(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    ScreenPoint before = cameraToScreen(&camera, 20.0F, 15.0F, 0.0F);
    cameraScroll(&camera, 24.0F, -16.0F);
    ScreenPoint after = cameraToScreen(&camera, 20.0F, 15.0F, 0.0F);
    CHECK(near(after.x - before.x, -24.0F) && near(after.y - before.y, 16.0F));
}

/* The matrix puts every point, raised or not, where cameraToScreen does. */
static void testMatrixAgrees(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    cameraScroll(&camera, -55.0F, 12.0F);
    float matrix[16];
    cameraWorldToClip(&camera, matrix);
    float points[3][3] = {{3.0F, 7.0F, 0.0F}, {40.0F, 2.5F, 1.5F}, {24.0F, 31.0F, -0.5F}};
    for (int index = 0; index < 3; index++) {
        float x = points[index][0];
        float y = points[index][1];
        float z = points[index][2];
        float clipX = matrix[0] * x + matrix[4] * y + matrix[8] * z + matrix[12];
        float clipY = matrix[1] * x + matrix[5] * y + matrix[9] * z + matrix[13];
        ScreenPoint screen = cameraToScreen(&camera, x, y, z);
        CHECK(near((clipX + 1.0F) * 400.0F, screen.x));
        CHECK(near((1.0F - clipY) * 300.0F, screen.y));
    }
}

/* Zooming in keeps the point under the anchor there and doubles the distances on the screen. */
static void testZoom(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    ScreenPoint anchor = {300.0F, 260.0F};
    float beforeX = 0.0F;
    float beforeY = 0.0F;
    CHECK(cameraPickGround(&camera, anchor, &beforeX, &beforeY));
    ScreenPoint first = cameraToScreen(&camera, 10.0F, 10.0F, 1.0F);
    ScreenPoint second = cameraToScreen(&camera, 12.0F, 11.0F, 1.0F);
    cameraZoom(&camera, 64.0F, anchor);
    CHECK(near(camera.pixelsPerCell, 64.0F));
    float afterX = 0.0F;
    float afterY = 0.0F;
    CHECK(cameraPickGround(&camera, anchor, &afterX, &afterY));
    CHECK(near(afterX, beforeX) && near(afterY, beforeY));
    ScreenPoint firstAfter = cameraToScreen(&camera, 10.0F, 10.0F, 1.0F);
    ScreenPoint secondAfter = cameraToScreen(&camera, 12.0F, 11.0F, 1.0F);
    CHECK(near(secondAfter.x - firstAfter.x, 2.0F * (second.x - first.x)));
    CHECK(near(secondAfter.y - firstAfter.y, 2.0F * (second.y - first.y)));
}

/* A ridge along x that rises a unit for every two cells east, up to eight units. */
static float ridgeHeight(const void* ground, float x, float y) {
    (void)ground;
    (void)y;
    return fminf(x / 2.0F, 8.0F);
}

/* A point drawn on a slope is picked back near where it lies, not where flat ground would put it.
 */
static void testPickingOnTerrain(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    for (int index = 0; index < 20; index++) {
        float x = 3.0F + 2.0F * (float)index;
        float y = 6.0F + (float)index;
        ScreenPoint drawn = cameraToScreen(&camera, x, y, ridgeHeight(NULL, x, y));
        float pickedX = 0.0F;
        float pickedY = 0.0F;
        CHECK(cameraPickTerrain(&camera, drawn, ridgeHeight, NULL, &pickedX, &pickedY));
        CHECK(fabsf(pickedX - x) < 0.05F && fabsf(pickedY - y) < 0.05F);
    }
}

/*
 * The cells that a view of 800 by 600 pixels may show are fewer than the
 * map's, hold every point that the view shows, and grow southward for
 * high ground that rises into the view from below.
 */
static void testVisibleCells(ViewProjection projection) {
    Camera camera = makeCamera(projection);
    cameraSetViewSize(&camera, 400.0F, 300.0F);
    cameraCentreOn(&camera, 24.0F, 16.0F);
    GraphicsCellRegion flat = groundRendererVisibleCells(&camera, 48, 32, 0.0F);
    CHECK(flat.width < 48 && flat.height < 32 && flat.width > 0 && flat.height > 0);
    for (int row = 0; row <= 10; row++) {
        for (int column = 0; column <= 10; column++) {
            ScreenPoint point = {40.0F * (float)column, 30.0F * (float)row};
            float worldX = 0.0F;
            float worldY = 0.0F;
            if (cameraPickGround(&camera, point, &worldX, &worldY)) {
                CHECK(worldX >= (float)flat.left && worldX <= (float)(flat.left + flat.width));
                CHECK(worldY >= (float)flat.bottom && worldY <= (float)(flat.bottom + flat.height));
            }
        }
    }
    GraphicsCellRegion hilly = groundRendererVisibleCells(&camera, 48, 32, 4.0F);
    CHECK(hilly.width * hilly.height > flat.width * flat.height);
}

int main(void) {
    ViewProjection views[] = {VIEW_FRONT, VIEW_ISOMETRIC};
    for (int index = 0; index < 2; index++) {
        testPickingFindsDrawnPoints(views[index]);
        testPickingRefusesOutside(views[index]);
        testScrolling(views[index]);
        testMatrixAgrees(views[index]);
        testZoom(views[index]);
        testPickingOnTerrain(views[index]);
    }
    testFrontViewShowsSquares();
    testIsometricViewShowsDiamonds();
    testVisibleCells(VIEW_FRONT);
    testVisibleCells(VIEW_ISOMETRIC);
    return EXIT_SUCCESS;
}

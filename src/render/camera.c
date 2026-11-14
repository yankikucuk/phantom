#include "render/camera.h"

#include <math.h>

static const float DEGREES_TO_RADIANS = 3.14159265F / 180.0F;

/*
 * Keeps one axis of the centre where the view stays over the map. A map
 * that is smaller than the view along the axis is centred instead.
 */
static float clampCentre(float centre, float viewCells, float mapCells) {
    if (viewCells >= mapCells) {
        return mapCells / 2.0F;
    }
    float half = viewCells / 2.0F;
    return fminf(fmaxf(centre, half), mapCells - half);
}

static void keepOverMap(Camera* camera) {
    camera->centreX =
        clampCentre(camera->centreX, camera->viewWidth / camera->pixelsPerCell, camera->mapWidth);
    camera->centreY =
        clampCentre(camera->centreY, camera->viewHeight / camera->pixelsPerCell, camera->mapHeight);
}

void cameraCreate(Camera* camera, const ViewDefinition* view, float mapWidth, float mapHeight) {
    *camera = (Camera){
        .projection = view->projection,
        .centreX = mapWidth / 2.0F,
        .centreY = mapHeight / 2.0F,
        .pixelsPerCell = (float)view->pixelsPerCell,
        .pixelsPerHeight =
            (float)view->pixelsPerCell * cosf((float)view->pitchDegrees * DEGREES_TO_RADIANS),
        .mapWidth = mapWidth,
        .mapHeight = mapHeight,
    };
}

void cameraSetViewSize(Camera* camera, float width, float height) {
    camera->viewWidth = width;
    camera->viewHeight = height;
    keepOverMap(camera);
}

void cameraScroll(Camera* camera, float deltaX, float deltaY) {
    camera->centreX += deltaX;
    camera->centreY += deltaY;
    keepOverMap(camera);
}

ScreenPoint cameraToScreen(const Camera* camera, float x, float y, float z) {
    /* Only the front view exists, and world y grows upward while screen y grows downward. */
    return (ScreenPoint){
        camera->viewWidth / 2.0F + (x - camera->centreX) * camera->pixelsPerCell,
        camera->viewHeight / 2.0F - (y - camera->centreY) * camera->pixelsPerCell -
            z * camera->pixelsPerHeight,
    };
}

bool cameraPickGround(const Camera* camera, ScreenPoint point, float* x, float* y) {
    *x = camera->centreX + (point.x - camera->viewWidth / 2.0F) / camera->pixelsPerCell;
    *y = camera->centreY - (point.y - camera->viewHeight / 2.0F) / camera->pixelsPerCell;
    return *x >= 0.0F && *y >= 0.0F && *x < camera->mapWidth && *y < camera->mapHeight;
}

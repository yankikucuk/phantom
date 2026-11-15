#include "engine/render/camera.h"

#include <math.h>

static const float DEGREES_TO_RADIANS = 3.14159265F / 180.0F;
static const float HALF_SQUARE_ROOT_OF_TWO = 0.70710678F;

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

/*
 * The front view keeps its edges over the map. The isometric view shows
 * the map as a diamond, so it only keeps its centre over the map.
 */
static void keepOverMap(Camera* camera) {
    if (camera->projection == VIEW_FRONT) {
        camera->centreX = clampCentre(camera->centreX, camera->viewWidth / camera->pixelsPerCell,
                                      camera->mapWidth);
        camera->centreY = clampCentre(camera->centreY, camera->viewHeight / camera->pixelsPerCell,
                                      camera->mapHeight);
        return;
    }
    camera->centreX = fminf(fmaxf(camera->centreX, 0.0F), camera->mapWidth);
    camera->centreY = fminf(fmaxf(camera->centreY, 0.0F), camera->mapHeight);
}

void cameraCreate(Camera* camera, const ViewDefinition* view, float mapWidth, float mapHeight) {
    float pitch = (float)view->pitchDegrees * DEGREES_TO_RADIANS;
    float cell = (float)view->pixelsPerCell;
    *camera = (Camera){
        .projection = view->projection,
        .centreX = mapWidth / 2.0F,
        .centreY = mapHeight / 2.0F,
        .pixelsPerCell = cell,
        .pixelsPerHeight = cell * cosf(pitch),
        .mapWidth = mapWidth,
        .mapHeight = mapHeight,
    };
    if (view->projection == VIEW_FRONT) {
        /* World y grows northward while screen y grows downward. */
        camera->eastX = cell;
        camera->northY = -cell;
        return;
    }
    float across = cell * HALF_SQUARE_ROOT_OF_TWO;
    float up = across * sinf(pitch);
    camera->eastX = across;
    camera->eastY = -up;
    camera->northX = -across;
    camera->northY = -up;
}

void cameraZoom(Camera* camera, float pixelsPerCell, ScreenPoint anchor) {
    if (pixelsPerCell <= 0.0F) {
        return;
    }
    float anchorX = 0.0F;
    float anchorY = 0.0F;
    (void)cameraPickGround(camera, anchor, &anchorX, &anchorY);
    float ratio = pixelsPerCell / camera->pixelsPerCell;
    camera->pixelsPerCell = pixelsPerCell;
    camera->pixelsPerHeight *= ratio;
    camera->eastX *= ratio;
    camera->eastY *= ratio;
    camera->northX *= ratio;
    camera->northY *= ratio;
    /* The ground under the anchor is moved back under it, so the zoom closes in on that point. */
    ScreenPoint moved = cameraToScreen(camera, anchorX, anchorY, 0.0F);
    cameraScroll(camera, moved.x - anchor.x, moved.y - anchor.y);
}

void cameraSetViewSize(Camera* camera, float width, float height) {
    camera->viewWidth = width;
    camera->viewHeight = height;
    keepOverMap(camera);
}

/* Solves for the world offset that moves a point by the given screen offset at equal height. */
static void screenOffsetToWorld(const Camera* camera, float screenX, float screenY, float* x,
                                float* y) {
    float determinant = camera->eastX * camera->northY - camera->northX * camera->eastY;
    *x = (screenX * camera->northY - screenY * camera->northX) / determinant;
    *y = (screenY * camera->eastX - screenX * camera->eastY) / determinant;
}

void cameraScroll(Camera* camera, float screenX, float screenY) {
    float deltaX = 0.0F;
    float deltaY = 0.0F;
    screenOffsetToWorld(camera, screenX, screenY, &deltaX, &deltaY);
    camera->centreX += deltaX;
    camera->centreY += deltaY;
    keepOverMap(camera);
}

void cameraCentreOn(Camera* camera, float x, float y) {
    camera->centreX = x;
    camera->centreY = y;
    keepOverMap(camera);
}

ScreenPoint cameraToScreen(const Camera* camera, float x, float y, float z) {
    float deltaX = x - camera->centreX;
    float deltaY = y - camera->centreY;
    return (ScreenPoint){
        camera->viewWidth / 2.0F + camera->eastX * deltaX + camera->northX * deltaY,
        camera->viewHeight / 2.0F + camera->eastY * deltaX + camera->northY * deltaY -
            z * camera->pixelsPerHeight,
    };
}

bool cameraPickGround(const Camera* camera, ScreenPoint point, float* x, float* y) {
    float deltaX = 0.0F;
    float deltaY = 0.0F;
    screenOffsetToWorld(camera, point.x - camera->viewWidth / 2.0F,
                        point.y - camera->viewHeight / 2.0F, &deltaX, &deltaY);
    *x = camera->centreX + deltaX;
    *y = camera->centreY + deltaY;
    return *x >= 0.0F && *y >= 0.0F && *x < camera->mapWidth && *y < camera->mapHeight;
}

bool cameraPickTerrain(const Camera* camera, ScreenPoint point, CameraGroundHeight height,
                       const void* ground, float* x, float* y) {
    const int steps = 8;
    bool inside = cameraPickGround(camera, point, x, y);
    for (int step = 0; step < steps; step++) {
        /* A point at height z appears higher by z times the lift, so the flat pick looks lower. */
        float lift = height(ground, *x, *y) * camera->pixelsPerHeight;
        float nextX = 0.0F;
        float nextY = 0.0F;
        inside = cameraPickGround(camera, (ScreenPoint){point.x, point.y + lift}, &nextX, &nextY);
        /* Halfway steps keep the search from swinging across a steep slope. */
        *x = (*x + nextX) / 2.0F;
        *y = (*y + nextY) / 2.0F;
    }
    return inside && *x >= 0.0F && *y >= 0.0F && *x < camera->mapWidth && *y < camera->mapHeight;
}

void cameraWorldToClip(const Camera* camera, float matrix[16]) {
    /*
     * Clip space runs from -1 to 1, right and up, so a screen position s
     * becomes 2 s / width - 1 across and 1 - 2 s / height upward. Depth is
     * not used, because the frame is drawn back to front.
     */
    float scaleX = 2.0F / camera->viewWidth;
    float scaleY = -2.0F / camera->viewHeight;
    for (int index = 0; index < 16; index++) {
        matrix[index] = 0.0F;
    }
    matrix[0] = scaleX * camera->eastX;
    matrix[1] = scaleY * camera->eastY;
    matrix[4] = scaleX * camera->northX;
    matrix[5] = scaleY * camera->northY;
    matrix[9] = -scaleY * camera->pixelsPerHeight;
    matrix[12] = -scaleX * (camera->eastX * camera->centreX + camera->northX * camera->centreY);
    matrix[13] = -scaleY * (camera->eastY * camera->centreX + camera->northY * camera->centreY);
    matrix[15] = 1.0F;
}

void cameraMapExtent(const Camera* camera, float* width, float* height) {
    float corners[4][2] = {
        {0.0F, 0.0F},
        {camera->mapWidth, 0.0F},
        {0.0F, camera->mapHeight},
        {camera->mapWidth, camera->mapHeight},
    };
    float left = INFINITY;
    float right = -INFINITY;
    float top = INFINITY;
    float bottom = -INFINITY;
    for (int corner = 0; corner < 4; corner++) {
        ScreenPoint point = cameraToScreen(camera, corners[corner][0], corners[corner][1], 0.0F);
        left = fminf(left, point.x);
        right = fmaxf(right, point.x);
        top = fminf(top, point.y);
        bottom = fmaxf(bottom, point.y);
    }
    *width = right - left;
    *height = bottom - top;
}

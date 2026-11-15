#pragma once

#include "engine/data/view.h"
#include "engine/render/spriteBatch.h"

#include <stdbool.h>

/*
 * The camera turns world positions into screen positions and back, as
 * designForThreeDimensions.md asks. Everything that draws or picks goes
 * through it, so the renderer and the interface work the same way in both
 * views of spritesAndViews.md.
 *
 * In the front view the camera faces north and looks down at the pitch of
 * the game's view. The ground grid appears as squares and north is up on
 * the screen. In the isometric view the camera faces north-east, so east
 * points up and to the right on the screen and north up and to the left,
 * and the grid appears as diamonds. There the ground is foreshortened as
 * an orthographic camera at the pitch sees it: a cell is the sine of the
 * pitch times as tall as it is wide along its diagonal, which makes cells
 * twice as wide as tall at a pitch of 30 degrees.
 *
 * In both views height lifts a point up the screen by the cosine of the
 * pitch. The camera uses floating point, because it only serves drawing
 * and input and never the simulation.
 */
typedef struct Camera {
    ViewProjection projection;
    /* The centre is the world point shown in the middle of the view. */
    float centreX;
    float centreY;
    /* A cell's edge is this many pixels long on the screen, before any foreshortening. */
    float pixelsPerCell;
    /* One world unit of height lifts a point by this screen distance. */
    float pixelsPerHeight;
    /* One world unit east moves a point by (eastX, eastY) pixels on the screen. */
    float eastX;
    float eastY;
    /* One world unit north moves a point by (northX, northY) pixels on the screen. */
    float northX;
    float northY;
    float viewWidth;
    float viewHeight;
    float mapWidth;
    float mapHeight;
} Camera;

/* Sets up a camera for the view of a game and a map, looking at the map's middle. */
void cameraCreate(Camera* camera, const ViewDefinition* view, float mapWidth, float mapHeight);

/*
 * Changes how many pixels a cell's edge takes on the screen, keeping the
 * ground under the anchor, such as the mouse, where it was as far as the
 * map's edges allow. The pitch and the projection stay.
 */
void cameraZoom(Camera* camera, float pixelsPerCell, ScreenPoint anchor);

/* Tells the camera the size of the view, which keeps the centre over the map. */
void cameraSetViewSize(Camera* camera, float width, float height);

/*
 * Solves for the world offset that moves a point by the given screen
 * offset in pixels at equal height, which turns a direction on the screen
 * into one on the ground in either view.
 */
void cameraScreenOffsetToWorld(const Camera* camera, float screenX, float screenY, float* x,
                               float* y);

/*
 * Moves the view by the given distance in screen pixels, so that the
 * picture slides the same way in both views, and keeps it over the map.
 */
void cameraScroll(Camera* camera, float screenX, float screenY);

/* Puts the world point in the middle of the view, as far as the map's edges allow. */
void cameraCentreOn(Camera* camera, float x, float y);

/* Returns where a world position appears on the screen. */
ScreenPoint cameraToScreen(const Camera* camera, float x, float y, float z);

/*
 * Casts the ray under a screen point against the ground and writes the
 * world position it hits. The terrain is flat for now, so the ray meets
 * the plane at height zero. It returns false when the point lies outside
 * the map.
 */
bool cameraPickGround(const Camera* camera, ScreenPoint point, float* x, float* y);

/* Returns the height of the ground at a world place, for picking against the terrain. */
typedef float (*CameraGroundHeight)(const void* ground, float x, float y);

/*
 * Casts the ray under a screen point against the terrain whose heights
 * the function gives, and writes the world position it hits. The ray is
 * followed by a few steps from the flat answer, each lifting the point to
 * the height found at the last one, which settles on hills and slopes as
 * steep as the views ever show. It returns false when the point found lies
 * outside the map.
 */
bool cameraPickTerrain(const Camera* camera, ScreenPoint point, CameraGroundHeight height,
                       const void* ground, float* x, float* y);

/*
 * Writes the matrix that takes world positions to the clip space of the
 * graphics card, with its sixteen numbers stored column by column. It
 * places every point exactly where cameraToScreen does.
 */
void cameraWorldToClip(const Camera* camera, float matrix[16]);

/* Writes the size in pixels of the smallest screen rectangle that shows the whole map. */
void cameraMapExtent(const Camera* camera, float* width, float* height);

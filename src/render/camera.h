#pragma once

#include "render/canvas.h"
#include "simulation/definitions.h"

#include <stdbool.h>

/*
 * The camera turns world positions into screen positions and back, as
 * designForThreeDimensions.md asks. Everything that draws or picks goes
 * through it, so the isometric view of spritesAndViews.md can be added as
 * another projection without touching the renderer or the interface.
 *
 * In the front view the camera faces north and looks down at the pitch of
 * the game's view. The ground grid appears as squares, north is up on the
 * screen, and height lifts a point up the screen by the cosine of the
 * pitch. The camera uses floating point, because it only serves drawing
 * and input and never the simulation.
 */
typedef struct Camera {
    ViewProjection projection;
    /* The centre is the world point shown in the middle of the view. */
    float centreX;
    float centreY;
    float pixelsPerCell;
    /* One world unit of height lifts a point by this screen distance. */
    float pixelsPerHeight;
    float viewWidth;
    float viewHeight;
    float mapWidth;
    float mapHeight;
} Camera;

/* Sets up a camera for the view of a game and a map, looking at the map's middle. */
void cameraCreate(Camera* camera, const ViewDefinition* view, float mapWidth, float mapHeight);

/* Tells the camera the size of the view, which keeps the centre inside the map. */
void cameraSetViewSize(Camera* camera, float width, float height);

/* Moves the view by the given distance in world units and keeps it over the map. */
void cameraScroll(Camera* camera, float deltaX, float deltaY);

/* Returns where a world position appears on the screen. */
ScreenPoint cameraToScreen(const Camera* camera, float x, float y, float z);

/*
 * Casts the ray under a screen point against the ground and writes the
 * world position it hits. The terrain is flat for now, so the ray meets
 * the plane at height zero. It returns false when the point lies outside
 * the map.
 */
bool cameraPickGround(const Camera* camera, ScreenPoint point, float* x, float* y);

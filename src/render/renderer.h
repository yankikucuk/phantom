#pragma once

#include "core/handle.h"
#include "data/mapLoader.h"
#include "data/terrainSet.h"
#include "platform/platform.h"
#include "render/camera.h"
#include "render/spriteBatch.h"
#include "simulation/definitions.h"
#include "simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * What the interface layer wants drawn on top of the world: the selected
 * entities, the box being dragged, and the marker of the last order.
 */
typedef struct RenderOverlay {
    const Handle* selection;
    uint32_t selectionCount;
    bool boxVisible;
    ScreenPoint boxCorner;
    ScreenPoint boxOtherCorner;
    bool markerVisible;
    bool markerIsAttack;
    float markerX;
    float markerY;
    /* The fade runs from 0 when the marker appears to 1 when it is gone. */
    float markerFade;
} RenderOverlay;

/* The scene holds everything that one frame shows. */
typedef struct RenderScene {
    const GameDefinitions* definitions;
    const GameMap* map;
    const WorldSnapshot* previous;
    const WorldSnapshot* current;
    /* The blend runs from 0 at the previous snapshot to 1 at the current one. */
    float blend;
    const RenderOverlay* overlay;
} RenderScene;

/*
 * The renderer draws scenes on the graphics card. It keeps the map's
 * terrain, the sprite sheet of its view, the placeholder atlas and the
 * memory that a frame needs, so drawing a frame allocates nothing.
 */
typedef struct Renderer Renderer;

/*
 * Creates a renderer for one map, seen in the given view. It loads the
 * textures of the terrain set from the game folder, generates the material
 * weights from the map's cells and uploads both, and it loads the sprites
 * that phantomArt packed for the view, if the game has them. It returns
 * NULL and prints the reason when that fails. The caller owns the renderer
 * and releases it with rendererDestroy before the platform.
 */
Renderer* rendererCreate(Platform* platform, const GameDefinitions* definitions,
                         const ViewDefinition* view, const GameMap* map,
                         const TerrainSet* terrainSet, const char* gameFolder);

/* Releases the renderer and everything it uploaded. */
void rendererDestroy(Renderer* renderer);

/*
 * Draws the scene through the camera and presents it. The terrain comes
 * first, then the shadows of all sprites, then the entities from the back
 * of the view to the front, and finally the shots, health bars, the
 * selection and the overlay. An entity whose definition names a sprite is
 * drawn from the frame of its facing, with a turret by its own angle and
 * its owner's colour through the mask; any other entity is drawn as a
 * simple placeholder shape in its owner's colour that shows its facing.
 * The renderer reads only the snapshots, never the simulation itself.
 */
void renderFrame(Renderer* renderer, const Camera* camera, const RenderScene* scene);

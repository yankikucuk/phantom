#pragma once

#include "core/handle.h"
#include "data/mapLoader.h"
#include "platform/platform.h"
#include "render/camera.h"
#include "render/canvas.h"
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
 * Draws the scene through the camera into the canvas and presents it. The
 * terrain classes appear as coloured cells, and the entities as simple
 * shapes in their owner's colour that show their facing, with health bars
 * and the selection. The renderer reads only the snapshots, never the
 * simulation itself.
 */
void renderFrame(Platform* platform, Canvas* canvas, const Camera* camera,
                 const RenderScene* scene);

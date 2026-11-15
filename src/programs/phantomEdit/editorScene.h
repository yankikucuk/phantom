#pragma once

#include "strategy/editor/editorDocument.h"
#include "strategy/render/renderer.h"
#include "strategy/simulation/world.h"

#include <stdint.h>

/*
 * Shows a map open in the editor through the game's own renderer, so it
 * looks as it will in a game. The editor runs no simulation: the units of
 * the map's description become the entities of a snapshot, standing on
 * the terrain at full health, and its resource cells become the snapshot's
 * fields, in the order of the map's field list as the renderer expects.
 */

enum {
    /* The frames of the named areas, the area being drawn and the brush. */
    EDITOR_SCENE_MAX_FRAMES = MAP_MAX_AREAS + 2,
};

/* Fills the snapshot with the map's units and fields. */
void editorSceneSnapshot(const EditorDocument* document, WorldSnapshot* snapshot);

/* Returns the height of the ground at a place, from the map's corner heights. */
Fixed editorSceneHeightAt(const GameMap* map, Fixed x, Fixed y);

/*
 * Writes a frame for every named area of the map, in the given colour,
 * into the array, and returns how many it wrote; the area with the
 * highlighted name, when it is not NULL, takes the second colour.
 */
uint32_t editorSceneAreaFrames(const GameMap* map, const char* highlighted, Color color,
                               Color highlightColor, RenderGroundFrame* frames);

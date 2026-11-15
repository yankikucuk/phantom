#pragma once

#include "strategy/interface/interfaceView.h"
#include "strategy/render/renderer.h"

#include <stdint.h>

/*
 * The preview of a building that the local player places. It follows the
 * rules that the simulation checks in worldCanPlace, but from what the
 * interface can see: the map, the definitions and the latest snapshot.
 * The simulation remains the judge, so a preview that is out of date for
 * a moment only changes a colour, never the game.
 */

/*
 * Writes the first cell of the footprint of a building of the type whose
 * centre lies nearest to the ground point, on whole cells.
 */
void placementCorner(const EntityDefinition* type, float x, float y, int32_t* cornerX,
                     int32_t* cornerY);

/*
 * Fills the preview of a building of the type for the player, with the
 * first cell of its footprint at the corner: which cells are on the map,
 * buildable, free of buildings, units and resources, and whether the
 * footprint lies within the placement distance of a building of the
 * player.
 */
void placementPreview(const InterfaceView* view, uint8_t player, uint16_t entityType,
                      int32_t cornerX, int32_t cornerY, RenderPlacement* preview);

/* Tells whether every cell of the preview is free and the footprint is near enough. */
bool placementFits(const RenderPlacement* preview);

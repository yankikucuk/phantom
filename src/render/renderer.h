#pragma once

#include "platform/platform.h"
#include "simulation/world.h"

/*
 * Draws the world as seen between two ticks. The blend factor runs from 0,
 * which shows the previous snapshot, to 1, which shows the current one, so
 * motion stays smooth at any refresh rate. The renderer reads only the
 * snapshots and never changes the simulation.
 */
void renderFrame(Platform* platform, const WorldSnapshot* previous, const WorldSnapshot* current,
                 float blend);

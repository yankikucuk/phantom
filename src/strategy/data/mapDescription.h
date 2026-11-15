#pragma once

#include "engine/data/loader.h"
#include "strategy/data/mapLoader.h"

#include <stdbool.h>

/*
 * The description of a map in its map.lua, shared by the two forms of a
 * map: the folder, whose map.lua also holds the cell layers as text rows,
 * and the package, whose cells lie in terrain.bin. Only the files of
 * src/data that read maps include this header.
 */

/*
 * Reads the description from the table map, which is open in the loader:
 * the title, the size, the terrain set and its weights per cell, the
 * players, the units and the areas. It creates the map's empty cell arrays
 * at the map's size. It returns false and writes the reason when a value
 * is missing or malformed.
 */
bool mapReadDescription(Loader* loader, const GameDefinitions* definitions, GameMap* map);

#pragma once

#include "strategy/data/mapLoader.h"

#include <stdbool.h>
#include <stddef.h>

/*
 * The package of a map or a mission, a zip file with the extension .phx,
 * as fileFormats.md decides, which the map editor writes and the engine
 * loads. It holds:
 *
 *   map.lua      the description: title, size, terrain set, players, units
 *                and named areas, in the same Lua form as a map folder's
 *                map.lua but without the cell layers
 *   terrain.bin  the cells: terrain classes, resources, corner heights and
 *                painted material weights, as mapPackage.c describes
 *   mission.lua  the mission's script, when the map is a mission
 *
 * The zip compresses every file, and its entries carry no file times, so
 * the same map always gives the same package.
 */

/* Tells whether a package exists at the path. */
bool mapPackageExists(const char* path);

/*
 * Loads a map from its package, resolving the names of terrain classes,
 * resources and entity types against the definitions. It returns false and
 * writes the reason into the error buffer when the package is missing,
 * damaged or names what the definitions lack; nothing needs to be released
 * then.
 */
bool mapPackageLoad(const char* path, const GameDefinitions* definitions, GameMap* map, char* error,
                    size_t errorCapacity);

/*
 * Writes a map into a package, with the mission's script when the text is
 * not NULL. The package is written under a temporary name and then renamed,
 * so a failed write keeps the old package. It returns false and writes the
 * reason into the error buffer when that fails.
 */
bool mapPackageWrite(const char* path, const GameMap* map, const GameDefinitions* definitions,
                     const char* missionText, char* error, size_t errorCapacity);

/*
 * Reads a file of a package, such as mission.lua, and returns its text,
 * which the caller frees, or NULL when the package has no such file.
 */
char* mapPackageReadFile(const char* path, const char* fileName);

/*
 * Writes the description of a map as the text of a map.lua, which the
 * caller frees, or returns NULL when memory runs out. Decimals are written
 * with enough digits that reading them back gives the same fixed-point
 * values and angles.
 */
char* mapPackageDescribe(const GameMap* map, const GameDefinitions* definitions);

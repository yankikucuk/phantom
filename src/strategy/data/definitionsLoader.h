#pragma once

#include "engine/terrain/terrainSet.h"
#include "strategy/data/mods.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Loads the definitions of the game in the given folder. The folder holds
 * game.lua, which names the definition files to run, and the loader runs
 * them in one sandboxed state before it converts their tables into the C
 * structures. It returns false and writes the reason into the error buffer
 * when a file is missing or a value is malformed.
 */
bool definitionsLoad(const char* gameFolder, GameDefinitions* definitions, char* error,
                     size_t errorCapacity);

/*
 * Loads the definitions like definitionsLoad, reads the tables of the
 * game's own components, as gameComponents.h describes, and runs the
 * definition files of the mods after the game's, in their order and in
 * the same state, so they may change the game's tables. The code and the
 * mods may be NULL, and must outlive the definitions and every world made
 * from them; maps are then found in the mods too (mods.h).
 */
bool definitionsLoadForGame(const char* gameFolder, const SimulationCode* code, const ModSet* mods,
                            GameDefinitions* definitions, char* error, size_t errorCapacity);

/*
 * Returns a hash of the converted definitions. Replays store it, so a
 * replay is never played against different definitions.
 */
uint64_t definitionsHash(const GameDefinitions* definitions);

/* Returns the index of the entity type with the given name, or -1. */
int32_t definitionsFindEntityType(const GameDefinitions* definitions, const char* name);

/* Returns the index of the terrain class with the given name, or -1. */
int32_t definitionsFindTerrainClass(const GameDefinitions* definitions, const char* name);

/* Lists the names of the game's terrain classes for the engine's terrain sets. */
TerrainClassNames definitionsTerrainClassNames(const GameDefinitions* definitions);

/*
 * Loads the terrain set of the name from the content folders, matching its
 * materials to the game's terrain classes, as terrainSetLoad does.
 */
bool definitionsLoadTerrainSet(const ContentFolders* content, const char* name,
                               const GameDefinitions* definitions, TerrainSet* set, char* error,
                               size_t errorCapacity);

/*
 * Tells whether a name starts with a small letter and holds only letters
 * and digits. Names of sprites and of their parts and animations become
 * parts of file names, so they must be plain names.
 */
bool definitionsIsPlainName(const char* name);

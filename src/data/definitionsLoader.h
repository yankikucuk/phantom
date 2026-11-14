#pragma once

#include "simulation/definitions.h"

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
 * Returns a hash of the converted definitions. Replays store it, so a
 * replay is never played against different definitions.
 */
uint64_t definitionsHash(const GameDefinitions* definitions);

/* Returns the index of the entity type with the given name, or -1. */
int32_t definitionsFindEntityType(const GameDefinitions* definitions, const char* name);

/* Returns the index of the terrain class with the given name, or -1. */
int32_t definitionsFindTerrainClass(const GameDefinitions* definitions, const char* name);

/*
 * Reads the name of a camera view, "front" or "isometric", as game.lua and
 * the command line write it. It returns false for any other name.
 */
bool definitionsParseProjection(const char* name, ViewProjection* projection);

/*
 * Tells whether a name starts with a small letter and holds only letters
 * and digits. Names of sprites and of their parts and animations become
 * parts of file names, so they must be plain names.
 */
bool definitionsIsPlainName(const char* name);

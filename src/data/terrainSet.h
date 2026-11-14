#pragma once

#include "core/fixedPoint.h"
#include "simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A terrain set, as terrain.md describes: the materials that the terrain
 * of a map is painted with, their textures, and the terrain class that
 * each material stands for. Terrain sets are written in Lua in the game's
 * terrain folder, and each map names the set it uses. Only the renderer
 * reads them, so the simulation never depends on how terrain looks.
 */

enum {
    TERRAIN_SET_MAX_MATERIALS = 8,
    TERRAIN_SET_PATH_CAPACITY = 128,
};

typedef struct TerrainMaterial {
    char name[DEFINITIONS_NAME_CAPACITY];
    /* The texture is a PNG file, named relative to the game folder. */
    char texture[TERRAIN_SET_PATH_CAPACITY];
    uint8_t terrainClass;
    /* One repeat of the texture covers this many cells along each edge. */
    Fixed scale;
} TerrainMaterial;

typedef struct TerrainSet {
    char name[DEFINITIONS_NAME_CAPACITY];
    /* How far noise moves the borders between materials, from 0 to 1. */
    Fixed borderNoise;
    uint32_t materialCount;
    TerrainMaterial materials[TERRAIN_SET_MAX_MATERIALS];
} TerrainSet;

/*
 * Loads the terrain set with the given name from terrain/<name>.lua in the
 * game folder. Every terrain class of the definitions needs a material,
 * and the first material of a class is the one that stands for it. It
 * returns false and writes the reason into the error buffer when the file
 * is missing or malformed.
 */
bool terrainSetLoad(const char* gameFolder, const char* name, const GameDefinitions* definitions,
                    TerrainSet* set, char* error, size_t errorCapacity);

/* Returns the material that stands for a terrain class. The set has one for every class. */
uint32_t terrainSetMaterialOf(const TerrainSet* set, uint8_t terrainClass);

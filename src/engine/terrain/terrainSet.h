#pragma once

#include "engine/core/fixedPoint.h"
#include "engine/data/content.h"
#include "engine/data/names.h"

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
    TERRAIN_SET_MAX_DECALS = 16,
    /* A game names at most this many terrain classes for its materials to stand for. */
    TERRAIN_SET_MAX_CLASSES = 16,
};

/*
 * The names of the terrain classes that a game's logic knows, in the
 * order of their numbers. The terrain set only matches its materials'
 * class names against them; what a class means is the game's business.
 */
typedef struct TerrainClassNames {
    uint32_t count;
    const char* names[TERRAIN_SET_MAX_CLASSES];
} TerrainClassNames;

/*
 * A kind of decal that maps of the set may lay on the ground, such as a
 * road, tracks or a crater, as terrain.md describes. Its texture is a PNG
 * with alpha, stretched over a rectangle of the given size in cells, the
 * length along the decal's angle and the width across it.
 */
typedef struct TerrainDecal {
    char name[DEFINITIONS_NAME_CAPACITY];
    char texture[TERRAIN_SET_PATH_CAPACITY];
    Fixed width;
    Fixed length;
} TerrainDecal;

typedef struct TerrainMaterial {
    char name[DEFINITIONS_NAME_CAPACITY];
    /* The texture is a PNG file, named relative to the game folder. */
    char texture[TERRAIN_SET_PATH_CAPACITY];
    /*
     * The normal map, a PNG file of the texture's size in the OpenGL
     * convention (red toward the image's right, green toward its top), or
     * empty for a material that has none. It is optional, so terrain sets
     * written before normal maps load as they did.
     */
    char normalMap[TERRAIN_SET_PATH_CAPACITY];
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
    uint32_t decalCount;
    TerrainDecal decals[TERRAIN_SET_MAX_DECALS];
} TerrainSet;

/*
 * Loads the terrain set with the given name from terrain/<name>.lua in the
 * content folders, the last that holds it (content.h), numbering each material's class by its place
 * among the class names. Every class of the names needs a material, and the first material of a
 * class is the one that stands for it. It returns false and writes the reason into the error buffer
 * when the file is missing or malformed.
 */
bool terrainSetLoad(const ContentFolders* content, const char* name,
                    const TerrainClassNames* classes, TerrainSet* set, char* error,
                    size_t errorCapacity);

/* Returns the decal of the name, or -1 when the set has none of that name. */
int32_t terrainSetFindDecal(const TerrainSet* set, const char* name);

/* Returns the material that stands for a terrain class. The set has one for every class. */
uint32_t terrainSetMaterialOf(const TerrainSet* set, uint8_t terrainClass);

#pragma once

#include "engine/core/angle.h"
#include "engine/core/fixedPoint.h"
#include "engine/terrain/terrainWeights.h"
#include "strategy/simulation/definitions.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A map of a game folder, loaded either from the package maps/<name>.phx,
 * which the map editor writes, or, during development, from the folder
 * maps/<name>/ with a map.lua whose cell and resource layers are written as
 * text rows. Both give the title, the players, the terrain set and the
 * resolution of its material weights, the units on the map at the start,
 * the named areas that missions use, and the cells with their terrain
 * classes, resources and heights. A package also holds the material
 * weights that the editor painted; mapPackage.c describes it.
 */

enum {
    /*
     * A map has at most this many cells along each edge, the largest map
     * that the simulation takes (WORLD_MAX_EDGE); tenthMilestoneSimulation.md
     * records what such a map costs.
     */
    MAP_MAX_EDGE = WORLD_MAX_EDGE,
    MAP_MAX_PLAYERS = 8,
    MAP_MAX_START_UNITS = 512,
    MAP_NAME_CAPACITY = 64,
    /* The name of a map's mission has at most 31 bytes, like the names in missions. */
    MAP_MISSION_CAPACITY = 32,
    /* Every cell of a map may hold resources, and a cell at most this many units. */
    MAP_MAX_RESOURCE_CELLS = WORLD_MAX_RESOURCE_CELLS,
    MAP_MAX_CELL_RESOURCES = 65535,
    /* A map names at most this many areas for its mission. */
    MAP_MAX_AREAS = 64,
    /* A map lays at most this many decals and props, of at most this many kinds each. */
    MAP_MAX_DECALS = 1024,
    MAP_MAX_PROPS = 1024,
    MAP_MAX_LOOK_KINDS = 32,
    /* A map lays at most this many roads, with at most this many points in all of them. */
    MAP_MAX_ROADS = 128,
    MAP_MAX_ROAD_POINTS = 2048,
};

/*
 * Something that only changes how a map looks: a decal on the ground, such
 * as a piece of road or a crater, or a prop, a decorative object such as a
 * rock or a wreck, as terrain.md describes. Its kind numbers the map's own
 * list of decal or prop names, which the renderer matches to the decals of
 * the terrain set or the props of the game. The angle turns a decal's
 * length, or a prop's front, away from east, and the scale multiplies its
 * size. Decals are drawn in the order of the map's list, later ones over
 * earlier ones; props are sorted with the units by depth.
 */
typedef struct MapLook {
    uint8_t kind;
    Angle angle;
    Fixed x;
    Fixed y;
    Fixed scale;
} MapLook;

/* A point on the ground of a map, in world units. */
typedef struct MapPoint {
    Fixed x;
    Fixed y;
} MapPoint;

/*
 * A road: a decal of the terrain set, such as a road or tracks, laid along
 * a smooth curve through the points that the author dragged it through
 * (engine/terrain/roadCurve.h). Its texture repeats along the curve every
 * decal's length times the scale and spans the decal's width times the
 * scale across it. The kind numbers the map's list of road kinds, which
 * the renderer matches to the decals of the terrain set. The points of all
 * roads lie one after another in the map's list of road points; a road's
 * are the count from the first, at least two. Only the renderer reads
 * roads; they change nothing in the game.
 */
typedef struct MapRoad {
    uint8_t kind;
    Fixed scale;
    uint32_t firstPoint;
    uint32_t pointCount;
} MapRoad;

/* A named rectangle of cells, which a mission finds by its name. */
typedef struct MapArea {
    char name[MAP_NAME_CAPACITY];
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} MapArea;

/* A player slot describes one player of the map, and only the renderer uses its colour. */
typedef struct MapPlayer {
    char name[MAP_NAME_CAPACITY];
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} MapPlayer;

/* A map unit exists when the game starts. Players count from zero here. */
typedef struct MapUnit {
    uint8_t player;
    uint16_t entityType;
    Fixed x;
    Fixed y;
    Angle facing;
} MapUnit;

/*
 * A loaded map. The terrain array holds the terrain class of every cell,
 * row by row from the southern edge, so the cell (x, y) is at index
 * y * width + x. The corner heights hold the height of every corner of
 * every cell in world units, (width + 1) * (height + 1) of them in the
 * same order, and they are all zero until maps can describe heights. The
 * resource arrays hold, in the order of the cells, the resource type of
 * every cell and how many units of it the cell holds at the start, where
 * zero means that the cell holds none. The list of field cells names the
 * cells that hold resources, in rising order, which is also the order in
 * which the world numbers its fields. The map owns all of its arrays and
 * mapRelease frees them.
 */
typedef struct GameMap {
    char title[MAP_NAME_CAPACITY];
    /*
     * The name of the mission written in C that plays on the map, which the
     * game gives the engine, or empty. A map without one may still hold a
     * mission script, mission.lua, which a mod brings.
     */
    char mission[MAP_MISSION_CAPACITY];
    uint32_t width;
    uint32_t height;
    uint8_t* terrain;
    Fixed* cornerHeights;
    uint8_t* resourceTypes;
    uint16_t* resourceAmounts;
    uint32_t fieldCount;
    uint32_t* fieldCells;
    /* The terrain set gives the materials that the renderer paints the cells with. */
    char terrainSet[DEFINITIONS_NAME_CAPACITY];
    /* Each cell has this many material weights along each edge, either two or four. */
    uint32_t weightsPerCell;
    uint32_t playerCount;
    MapPlayer players[MAP_MAX_PLAYERS];
    uint32_t unitCount;
    MapUnit units[MAP_MAX_START_UNITS];
    uint32_t areaCount;
    MapArea areas[MAP_MAX_AREAS];
    /* Only the renderer reads the decals and props; the simulation never sees them. */
    uint32_t decalKindCount;
    char decalKinds[MAP_MAX_LOOK_KINDS][DEFINITIONS_NAME_CAPACITY];
    uint32_t decalCount;
    MapLook decals[MAP_MAX_DECALS];
    uint32_t propKindCount;
    char propKinds[MAP_MAX_LOOK_KINDS][DEFINITIONS_NAME_CAPACITY];
    uint32_t propCount;
    MapLook props[MAP_MAX_PROPS];
    /* The roads, drawn in their order under the decals, and the points they run through. */
    uint32_t roadKindCount;
    char roadKinds[MAP_MAX_LOOK_KINDS][DEFINITIONS_NAME_CAPACITY];
    uint32_t roadCount;
    MapRoad roads[MAP_MAX_ROADS];
    uint32_t roadPointCount;
    MapPoint roadPoints[MAP_MAX_ROAD_POINTS];
    /*
     * The painted material weights, laid out as terrainWeights.h describes
     * with weightLayers layers of four materials, or NULL when the map has
     * none and the weights are generated from the cells.
     */
    uint8_t* weights;
    uint32_t weightLayers;
} GameMap;

/*
 * Loads the map with the given name from the game folder, resolving the
 * names of terrain classes and entity types against the definitions. It
 * returns false and writes the reason into the error buffer when the file
 * is missing or malformed, and nothing needs to be released then.
 */
bool mapLoad(const char* gameFolder, const char* mapName, const GameDefinitions* definitions,
             GameMap* map, char* error, size_t errorCapacity);

/*
 * Loads a map from its folder, which holds a map.lua with the cell layers,
 * even when a package of the map lies beside it, as the converter of
 * phantomEdit needs. It fails as mapLoad does.
 */
bool mapLoadFolder(const char* folder, const GameDefinitions* definitions, GameMap* map,
                   char* error, size_t errorCapacity);

/*
 * Creates an empty map of the given size, every cell of terrain class zero
 * and without resources, units or areas, as the map editor starts a new
 * map. It returns false when memory runs out.
 */
bool mapCreateEmpty(GameMap* map, uint32_t width, uint32_t height);

/* Rebuilds the list of field cells from the resource amounts, after the cells changed. */
bool mapListFields(GameMap* map);

/*
 * Reads a text file of the map, such as its mission.lua, from its package
 * or its folder. It returns the text, which the caller frees, or NULL when
 * the map has no such file.
 */
char* mapReadFile(const char* gameFolder, const char* mapName, const char* fileName);

/* Reads a text file of a map's folder, or returns NULL when there is none. */
char* mapReadFolderFile(const char* folder, const char* fileName);

/*
 * Returns the number of a decal or prop kind in the map's list of the
 * names, adding the name when the list lacks it, or -1 when the list is
 * full.
 */
int32_t mapKindOf(char (*kinds)[DEFINITIONS_NAME_CAPACITY], uint32_t* kindCount, const char* name);

/* Frees the arrays of a loaded map. */
void mapRelease(GameMap* map);

/* Describes the map's cells to the engine's terrain, which knows nothing else of maps. */
TerrainCells mapTerrainCells(const GameMap* map);

/*
 * Returns the number of the field in a cell, which is its position in the
 * list of field cells, or -1 when the cell held no resources at the start.
 */
int32_t mapFieldOfCell(const GameMap* map, uint32_t cell);

/* Returns a hash of everything in the map that can change how the game plays. */
uint64_t mapHash(const GameMap* map);

#pragma once

#include "core/angle.h"
#include "core/fixedPoint.h"
#include "simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A map as it is loaded from maps/<name>/map.lua inside a game folder. The
 * file gives the title, the players, the terrain set and the resolution of
 * its material weights, the cell layer, the resources in the cells and the
 * units on the map at the start. The cell layer and the heights will move into terrain.bin, as the
 * terrain decision describes, once the map editor exists.
 */

enum {
    MAP_MAX_EDGE = 1024,
    MAP_MAX_PLAYERS = 8,
    MAP_MAX_START_UNITS = 512,
    MAP_NAME_CAPACITY = 64,
    /* A map holds resources in at most this many cells, and a cell at most this many units. */
    MAP_MAX_RESOURCE_CELLS = 16384,
    MAP_MAX_CELL_RESOURCES = 65535,
};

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
} GameMap;

/*
 * Loads the map with the given name from the game folder, resolving the
 * names of terrain classes and entity types against the definitions. It
 * returns false and writes the reason into the error buffer when the file
 * is missing or malformed, and nothing needs to be released then.
 */
bool mapLoad(const char* gameFolder, const char* mapName, const GameDefinitions* definitions,
             GameMap* map, char* error, size_t errorCapacity);

/* Frees the arrays of a loaded map. */
void mapRelease(GameMap* map);

/*
 * Returns the number of the field in a cell, which is its position in the
 * list of field cells, or -1 when the cell held no resources at the start.
 */
int32_t mapFieldOfCell(const GameMap* map, uint32_t cell);

/* Returns a hash of everything in the map that can change how the game plays. */
uint64_t mapHash(const GameMap* map);

#pragma once

#include "strategy/data/mapLoader.h"
#include "strategy/data/mods.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The maps that a game can play, for its menus: every map in the game's
 * maps folder, as a folder with a map.lua or a .phx package, and every map
 * that a mod brings. A map of a mod replaces the game's of the same name.
 */

enum {
    MAP_LIST_CAPACITY = 128,
};

typedef struct MapListEntry {
    char name[MAP_NAME_CAPACITY];
    char title[MAP_NAME_CAPACITY];
    uint32_t playerCount;
    /* A mission names its mission in map.lua or holds a mission.lua. */
    bool mission;
} MapListEntry;

typedef struct MapList {
    uint32_t count;
    MapListEntry entries[MAP_LIST_CAPACITY];
} MapList;

/*
 * Lists the maps of the game folder and of the definitions' mods, sorted
 * by name, reading each to learn its title, its players and whether it is
 * a mission. A map that cannot be read is left out with a warning.
 */
void mapListGather(const char* gameFolder, const GameDefinitions* definitions, MapList* list);

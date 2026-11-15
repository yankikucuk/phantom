#include "strategy/data/mapList.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Tells whether the list holds a map of the name. */
static bool listed(const MapList* list, const char* name) {
    for (uint32_t number = 0; number < list->count; number++) {
        if (strcmp(list->entries[number].name, name) == 0) {
            return true;
        }
    }
    return false;
}

static bool isPlainName(const char* name) {
    if (name[0] == '\0' || strlen(name) >= MAP_NAME_CAPACITY) {
        return false;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return false;
        }
    }
    return true;
}

/* Reads the map of the name and adds it to the list, unless it is listed or cannot be read. */
static void addMap(const char* gameFolder, const GameDefinitions* definitions, MapList* list,
                   const char* name) {
    if (!isPlainName(name) || listed(list, name) || list->count == MAP_LIST_CAPACITY) {
        return;
    }
    char error[512];
    GameMap* map = malloc(sizeof *map);
    if (map == NULL || !mapLoad(gameFolder, name, definitions, map, error, sizeof error)) {
        if (map != NULL) {
            fprintf(stderr, "phantom: the map %s is left out: %s\n", name, error);
        }
        free(map);
        return;
    }
    MapListEntry* entry = &list->entries[list->count++];
    *entry = (MapListEntry){.playerCount = map->playerCount, .mission = map->mission[0] != '\0'};
    snprintf(entry->name, sizeof entry->name, "%s", name);
    snprintf(entry->title, sizeof entry->title, "%s", map->title);
    mapRelease(map);
    free(map);
    if (!entry->mission) {
        char* script =
            mapReadFile(modsMapSource(definitions->mods, gameFolder, name), name, "mission.lua");
        entry->mission = script != NULL;
        free(script);
    }
}

/* Adds every map of the game's maps folder: its folders and its packages without the ending. */
static void addGameMaps(const char* gameFolder, const GameDefinitions* definitions, MapList* list) {
    char folder[1024];
    snprintf(folder, sizeof folder, "%s/maps", gameFolder);
    DIR* directory = opendir(folder);
    if (directory == NULL) {
        return;
    }
    for (struct dirent* entry = readdir(directory); entry != NULL; entry = readdir(directory)) {
        char name[MAP_NAME_CAPACITY];
        snprintf(name, sizeof name, "%s", entry->d_name);
        size_t length = strlen(name);
        if (length > 4 && strcmp(name + length - 4, ".phx") == 0) {
            name[length - 4] = '\0';
        }
        addMap(gameFolder, definitions, list, name);
    }
    closedir(directory);
}

static int compareEntries(const void* first, const void* second) {
    return strcmp(((const MapListEntry*)first)->name, ((const MapListEntry*)second)->name);
}

void mapListGather(const char* gameFolder, const GameDefinitions* definitions, MapList* list) {
    *list = (MapList){0};
    const ModSet* mods = definitions->mods;
    /* The mods' maps come first, so a mod's map replaces the game's of the name. */
    for (uint32_t number = mods != NULL ? mods->count : 0; number > 0; number--) {
        const Mod* mod = &mods->mods[number - 1];
        for (uint32_t map = 0; map < mod->mapCount; map++) {
            addMap(gameFolder, definitions, list, mod->maps[map]);
        }
    }
    addGameMaps(gameFolder, definitions, list);
    qsort(list->entries, list->count, sizeof list->entries[0], compareEntries);
}

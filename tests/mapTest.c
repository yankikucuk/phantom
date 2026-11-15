/*
 * Loads the test map of the proving ground and checks its size, players,
 * cell layer, resource layer and starting units. A missing map must be reported.
 */

#include "check.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapLoader.h"

#include <stdio.h>
#include <string.h>

static uint8_t cellAt(const GameMap* map, uint32_t x, uint32_t y) {
    return map->terrain[y * map->width + x];
}

static void testCrossing(void) {
    GameDefinitions definitions;
    char error[256];
    CHECK(definitionsLoad(PHANTOM_GAME_FOLDER, &definitions, error, sizeof error));
    GameMap map;
    bool loaded = mapLoad(PHANTOM_GAME_FOLDER, "crossing", &definitions, &map, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    CHECK(strcmp(map.title, "The Crossing") == 0);
    CHECK(map.width == 48 && map.height == 32);
    CHECK(map.playerCount == 2);
    CHECK(strcmp(map.players[1].name, "Red") == 0 && map.players[1].red == 226);

    /* The first row of the file is the northern edge, which is y = 31. */
    uint8_t rock = (uint8_t)definitionsFindTerrainClass(&definitions, "rock");
    uint8_t cliff = (uint8_t)definitionsFindTerrainClass(&definitions, "cliff");
    CHECK(cellAt(&map, 0, 0) == 0);
    CHECK(cellAt(&map, 21, 31) == rock);
    CHECK(cellAt(&map, 22, 26) == cliff);
    CHECK(cellAt(&map, 23, 15) == 0);

    CHECK(map.unitCount == 34);
    CHECK(map.units[28].entityType == definitionsFindEntityType(&definitions, "constructionYard"));

    /* The rich field in the pass holds 600 ore per cell, and the corner fields 300. */
    uint32_t pass = 15 * map.width + 22;
    CHECK(map.resourceTypes[pass] == 0 && map.resourceAmounts[pass] == 600);
    CHECK(map.resourceAmounts[31 * map.width + 6] == 300);
    CHECK(map.resourceAmounts[0] == 0 && map.resourceAmounts[16 * map.width + 4] == 0);
    uint32_t fieldCells = 0;
    for (uint32_t cell = 0; cell < map.width * map.height; cell++) {
        fieldCells += map.resourceAmounts[cell] > 0;
    }
    CHECK(fieldCells == 2 * (7 * 3 + 5 * 5) + 8);
    const MapUnit* outpost = &map.units[0];
    CHECK(outpost->player == 0);
    CHECK(outpost->entityType == definitionsFindEntityType(&definitions, "outpost"));
    CHECK(outpost->x == 4 * FIXED_ONE && outpost->y == 16 * FIXED_ONE);
    const MapUnit* redUnit = &map.units[14];
    CHECK(redUnit->player == 1 && redUnit->facing == ANGLE_HALF_TURN);
    CHECK(map.units[1].x == 9 * FIXED_ONE + FIXED_ONE / 2);

    uint64_t hash = mapHash(&map);
    map.terrain[0] = rock;
    CHECK(mapHash(&map) != hash);
    hash = mapHash(&map);
    map.resourceAmounts[pass]--;
    CHECK(mapHash(&map) != hash);
    mapRelease(&map);
}

static void testMissingMap(void) {
    GameDefinitions definitions;
    GameMap map;
    char error[256];
    CHECK(definitionsLoad(PHANTOM_GAME_FOLDER, &definitions, error, sizeof error));
    CHECK(!mapLoad(PHANTOM_GAME_FOLDER, "nowhere", &definitions, &map, error, sizeof error));
    CHECK(strstr(error, "nowhere") != NULL);
    CHECK(map.terrain == NULL);
}

int main(void) {
    testCrossing();
    testMissingMap();
    return EXIT_SUCCESS;
}

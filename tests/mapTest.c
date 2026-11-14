/*
 * Loads the test map of the proving ground and checks its size, players,
 * cell layer and starting units. A missing map must be reported.
 */

#include "check.h"
#include "data/definitionsLoader.h"
#include "data/mapLoader.h"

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

    CHECK(map.unitCount == 28);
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

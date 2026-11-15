/*
 * Writes the test maps into .phx packages and loads them again. Every part
 * of a map must come back exactly: the description with its players, units
 * and their facings, the areas, the cells with their classes, resources and
 * heights, and painted weights. The same map must give the same package
 * bytes, definitions that list the terrain classes in another order must
 * still find the right class of every cell, the mission's script must be
 * read from the package, and a damaged package must be refused.
 */

#include "strategy/data/mapPackage.h"
#include "check.h"
#include "strategy/data/definitionsLoader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* const PACKAGE = PHANTOM_TEST_OUTPUT "/crossing.phx";
static const char* const AGAIN = PHANTOM_TEST_OUTPUT "/crossingAgain.phx";

static GameDefinitions* loadDefinitions(void) {
    GameDefinitions* definitions = malloc(sizeof *definitions);
    char error[512];
    CHECK(definitions != NULL &&
          definitionsLoad(PHANTOM_GAME_FOLDER, definitions, error, sizeof error));
    return definitions;
}

static void loadPackage(const char* path, const GameDefinitions* definitions, GameMap* map) {
    char error[512];
    bool loaded = mapPackageLoad(path, definitions, map, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
}

static void checkSameMap(const GameMap* first, const GameMap* second) {
    size_t cellCount = (size_t)first->width * first->height;
    size_t cornerCount = ((size_t)first->width + 1) * ((size_t)first->height + 1);
    CHECK(strcmp(first->title, second->title) == 0 && first->width == second->width &&
          first->height == second->height);
    CHECK(strcmp(first->terrainSet, second->terrainSet) == 0);
    CHECK(first->weightsPerCell == second->weightsPerCell);
    CHECK(first->playerCount == second->playerCount &&
          memcmp(first->players, second->players, sizeof(MapPlayer) * first->playerCount) == 0);
    CHECK(first->unitCount == second->unitCount);
    for (uint32_t number = 0; number < first->unitCount; number++) {
        const MapUnit* one = &first->units[number];
        const MapUnit* other = &second->units[number];
        CHECK(one->player == other->player && one->entityType == other->entityType &&
              one->x == other->x && one->y == other->y && one->facing == other->facing);
    }
    CHECK(first->areaCount == second->areaCount &&
          memcmp(first->areas, second->areas, sizeof(MapArea) * first->areaCount) == 0);
    CHECK(memcmp(first->terrain, second->terrain, cellCount) == 0);
    CHECK(memcmp(first->resourceTypes, second->resourceTypes, cellCount) == 0);
    CHECK(memcmp(first->resourceAmounts, second->resourceAmounts, cellCount * 2) == 0);
    CHECK(memcmp(first->cornerHeights, second->cornerHeights, cornerCount * sizeof(Fixed)) == 0);
    CHECK(first->fieldCount == second->fieldCount);
    CHECK(mapHash(first) == mapHash(second));
}

static uint8_t* readFile(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    uint8_t* bytes = malloc((size_t)length);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    fclose(file);
    *size = (size_t)length;
    return bytes;
}

/*
 * The crossing gains an area, odd facings and decimals, heights, painted
 * weights, decals, props and two roads, so the package must carry all of
 * them.
 */
static void decorate(GameMap* map) {
    map->areas[0] = (MapArea){"pass", 20, 10, 8, 12};
    map->areas[1] = (MapArea){"blue \"base\"", 0, 20, 12, 12};
    map->areaCount = 2;
    map->units[0].facing = 12345;
    map->units[1].x += 1;
    map->cornerHeights[5] = FIXED_ONE / 3;
    map->weightLayers = 1;
    size_t size = (size_t)map->width * 4 * map->height * 4 * 4;
    map->weights = malloc(size);
    CHECK(map->weights != NULL);
    for (size_t index = 0; index < size; index++) {
        map->weights[index] = (uint8_t)(index * 7);
    }
    int32_t road = mapKindOf(map->decalKinds, &map->decalKindCount, "road");
    int32_t crater = mapKindOf(map->decalKinds, &map->decalKindCount, "crater");
    CHECK(road == 0 && crater == 1 &&
          mapKindOf(map->decalKinds, &map->decalKindCount, "road") == 0);
    map->decals[0] = (MapLook){(uint8_t)road, 16384, 5 * FIXED_ONE, 7 * FIXED_ONE, FIXED_ONE};
    map->decals[1] = (MapLook){(uint8_t)crater, 3, FIXED_ONE / 3, -1, FIXED_ONE * 3 / 2};
    map->decalCount = 2;
    int32_t rock = mapKindOf(map->propKinds, &map->propKindCount, "rock");
    map->props[0] = (MapLook){(uint8_t)rock, 40000, 30 * FIXED_ONE, 2 * FIXED_ONE, FIXED_ONE / 2};
    map->propCount = 1;
    int32_t tracks = mapKindOf(map->roadKinds, &map->roadKindCount, "tracks");
    int32_t paved = mapKindOf(map->roadKinds, &map->roadKindCount, "road");
    map->roads[0] = (MapRoad){(uint8_t)tracks, FIXED_ONE / 2, 0, 3};
    map->roads[1] = (MapRoad){(uint8_t)paved, FIXED_ONE, 3, 2};
    map->roadCount = 2;
    MapPoint points[] = {{FIXED_ONE, 2 * FIXED_ONE},
                         {10 * FIXED_ONE + 7, 4 * FIXED_ONE},
                         {20 * FIXED_ONE, FIXED_ONE / 3},
                         {0, 0},
                         {48 * FIXED_ONE, 32 * FIXED_ONE}};
    memcpy(map->roadPoints, points, sizeof points);
    map->roadPointCount = 5;
}

/* The roads come back with their kinds' names, scales and points, in their order. */
static void checkSameRoads(const GameMap* first, const GameMap* second) {
    CHECK(second->roadKindCount == 2 && strcmp(second->roadKinds[0], "tracks") == 0 &&
          strcmp(second->roadKinds[1], "road") == 0);
    CHECK(first->roadCount == second->roadCount && first->roadPointCount == second->roadPointCount);
    for (uint32_t number = 0; number < first->roadCount; number++) {
        const MapRoad* one = &first->roads[number];
        const MapRoad* other = &second->roads[number];
        CHECK(one->kind == other->kind && one->scale == other->scale &&
              one->firstPoint == other->firstPoint && one->pointCount == other->pointCount);
    }
    CHECK(memcmp(first->roadPoints, second->roadPoints, sizeof(MapPoint) * first->roadPointCount) ==
          0);
}

/* Compares looks field by field, since the padding inside them holds no value. */
static bool sameLooks(const MapLook* first, const MapLook* second, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        const MapLook* one = &first[number];
        const MapLook* other = &second[number];
        if (one->kind != other->kind || one->angle != other->angle || one->x != other->x ||
            one->y != other->y || one->scale != other->scale) {
            return false;
        }
    }
    return true;
}

/* The decals and props come back with their kinds' names, in their order. */
static void checkSameLooks(const GameMap* first, const GameMap* second) {
    CHECK(first->decalKindCount == second->decalKindCount &&
          memcmp(first->decalKinds, second->decalKinds, sizeof first->decalKinds) == 0);
    CHECK(first->decalCount == second->decalCount &&
          sameLooks(first->decals, second->decals, first->decalCount));
    CHECK(first->propKindCount == second->propKindCount &&
          strcmp(second->propKinds[0], "rock") == 0);
    CHECK(first->propCount == second->propCount &&
          sameLooks(first->props, second->props, first->propCount));
}

static void testRoundTrip(const GameDefinitions* definitions) {
    GameMap original;
    char error[512];
    CHECK(mapLoad(PHANTOM_GAME_FOLDER, "crossing", definitions, &original, error, sizeof error));
    CHECK(original.mission[0] == '\0');
    decorate(&original);
    /* The name of a mission in C travels with the map. */
    snprintf(original.mission, sizeof original.mission, "%s", "outpost");
    CHECK(mapPackageWrite(PACKAGE, &original, definitions, "mission.state.x = 1\n", error,
                          sizeof error));
    GameMap loaded;
    loadPackage(PACKAGE, definitions, &loaded);
    checkSameMap(&original, &loaded);
    checkSameLooks(&original, &loaded);
    checkSameRoads(&original, &loaded);
    CHECK(strcmp(loaded.mission, "outpost") == 0);
    CHECK(loaded.weights != NULL && loaded.weightLayers == 1);
    CHECK(memcmp(loaded.weights, original.weights, (size_t)48 * 4 * 32 * 4 * 4) == 0);
    char* mission = mapPackageReadFile(PACKAGE, "mission.lua");
    CHECK(mission != NULL && strcmp(mission, "mission.state.x = 1\n") == 0);
    free(mission);
    CHECK(mapPackageReadFile(PACKAGE, "missing.lua") == NULL);

    /* The same map gives the same bytes. */
    CHECK(
        mapPackageWrite(AGAIN, &loaded, definitions, "mission.state.x = 1\n", error, sizeof error));
    size_t firstSize = 0;
    size_t secondSize = 0;
    uint8_t* first = readFile(PACKAGE, &firstSize);
    uint8_t* second = readFile(AGAIN, &secondSize);
    CHECK(firstSize == secondSize && memcmp(first, second, firstSize) == 0);

    /* A damaged package is refused. */
    CHECK(secondSize > 100);
    second[50] ^= 0xff;
    FILE* damaged = fopen(AGAIN, "wb");
    CHECK(damaged != NULL && fwrite(second, 1, secondSize, damaged) == secondSize);
    fclose(damaged);
    GameMap refused;
    CHECK(!mapPackageLoad(AGAIN, definitions, &refused, error, sizeof error));
    free(first);
    free(second);
    mapRelease(&loaded);
    mapRelease(&original);
}

/* Definitions that list the classes in another order still find every cell's class by name. */
static void testClassesByName(const GameDefinitions* definitions) {
    GameDefinitions* reordered = malloc(sizeof *reordered);
    CHECK(reordered != NULL);
    *reordered = *definitions;
    reordered->terrainClasses[0] = definitions->terrainClasses[2];
    reordered->terrainClasses[2] = definitions->terrainClasses[0];
    GameMap original;
    GameMap loaded;
    char error[512];
    CHECK(mapPackageLoad(PACKAGE, definitions, &original, error, sizeof error));
    loadPackage(PACKAGE, reordered, &loaded);
    bool matched = true;
    for (size_t cell = 0; cell < (size_t)original.width * original.height; cell++) {
        const char* before = definitions->terrainClasses[original.terrain[cell]].name;
        const char* after = reordered->terrainClasses[loaded.terrain[cell]].name;
        matched &= strcmp(before, after) == 0;
    }
    CHECK(matched);
    mapRelease(&loaded);
    mapRelease(&original);
    free(reordered);
}

/*
 * A package written in the first version of terrain.bin, before roads (the
 * skirmish map as it was converted then), still loads, without roads.
 */
static void testFirstVersion(const GameDefinitions* definitions) {
    GameMap map;
    char error[512];
    CHECK(mapPackageLoad(PHANTOM_FIXTURE_FOLDER "/maps/firstVersion.phx", definitions, &map, error,
                         sizeof error));
    CHECK(map.roadCount == 0 && map.roadPointCount == 0 && map.width > 0);
    mapRelease(&map);
}

int main(void) {
    GameDefinitions* definitions = loadDefinitions();
    CHECK(definitions->terrainClassCount == 3);
    testFirstVersion(definitions);
    testRoundTrip(definitions);
    testClassesByName(definitions);
    free(definitions);
    return EXIT_SUCCESS;
}

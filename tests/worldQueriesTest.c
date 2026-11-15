/*
 * Asks the questions of the computer opponent's C helpers on the test map:
 * where a building fits near the base, which resource field is nearest,
 * how much enemy firepower stands around a cell and how long a route is.
 * Every answer must follow the rules of the simulation and come out the
 * same when it is asked again.
 */

#include "strategy/simulation/worldQueries.h"
#include "check.h"
#include "scriptedGame.h"

#include <stdlib.h>

enum {
    BLUE = 0,
    RED = 1,
};

static Match* startCrossing(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 3};
    CHECK(matchStart(match, &settings));
    return match;
}

static uint16_t typeNamed(const Match* match, const char* name) {
    int32_t type = definitionsFindEntityType(&match->definitions, name);
    CHECK(type >= 0);
    return (uint16_t)type;
}

/* A spot near the red yard fits by the simulation's own check and leaves a free margin. */
static void testPlacement(const Match* match) {
    const World* world = &match->world;
    uint16_t plant = typeNamed(match, "powerPlant");
    int32_t x = 0;
    int32_t y = 0;
    CHECK(worldFindPlacement(world, RED, plant, 42, 5, 14, &x, &y));
    CHECK(worldCanPlace(world, RED, plant, worldFootprintCentre(world, plant, x, y)));
    for (int32_t row = y - 1; row <= y + 2; row++) {
        for (int32_t column = x - 1; column <= x + 2; column++) {
            uint32_t cell = gridCell(&world->grid, column, row);
            CHECK(cell == GRID_OUTSIDE || world->grid.buildingCover[cell] == 0);
        }
    }
    int32_t againX = -1;
    int32_t againY = -1;
    CHECK(worldFindPlacement(world, RED, plant, 42, 5, 14, &againX, &againY));
    CHECK(againX == x && againY == y);
    /* Red has no building near the blue base, so nothing fits there for red. */
    CHECK(!worldFindPlacement(world, RED, plant, 5, 26, 3, &x, &y));
    /* A unit type is no building. */
    CHECK(!worldFindPlacement(world, RED, typeNamed(match, "tank"), 42, 5, 14, &x, &y));
}

/* The nearest field to the south-western corner lies in the field there. */
static void testNearestField(const Match* match) {
    const World* world = &match->world;
    int32_t field = worldNearestField(world, -1, (WorldPosition){0, 0, 0});
    CHECK(field >= 0);
    uint32_t cell = world->resources.cells[field];
    CHECK(cell % world->grid.width <= 6 && cell / world->grid.width <= 6);
    CHECK(worldNearestField(world, 0, (WorldPosition){0, 0, 0}) == field);
    CHECK(worldNearestField(world, 1, (WorldPosition){0, 0, 0}) == -1);
}

/* The red army stands east of the ridge, and nothing of red's stands at the blue yard. */
static void testThreats(const Match* match) {
    const World* world = &match->world;
    ThreatMap map;
    CHECK(threatMapCreate(&map, world));
    EntitySet everything = {0};
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        entitySetAdd(&everything, index);
    }
    threatMapBuild(&map, world, BLUE, &everything);
    CHECK(threatMapAt(&map, 38, 16, 2) > 0);
    CHECK(threatMapAt(&map, 5, 26, 2) == 0);
    EntitySet nothing = {0};
    threatMapBuild(&map, world, BLUE, &nothing);
    CHECK(threatMapAt(&map, 38, 16, 2) == 0);
    threatMapDestroy(&map);
}

/* A rifleman's way across the ridge is at least as long as the straight line, and a cliff has none.
 */
static void testRouteDistance(const Match* match) {
    const World* world = &match->world;
    Arena arena;
    uint32_t cellCount = world->grid.width * world->grid.height;
    CHECK(arenaCreate(&arena, routeFinderMemory(cellCount) + 1024));
    RouteFinder finder;
    CHECK(routeFinderCreate(&finder, &arena, cellCount));
    uint8_t foot =
        world->definitions.entityTypes[typeNamed(match, "rifleman")].movement.movementClass;
    int32_t distance = worldRouteDistance(world, &finder, foot, gridCell(&world->grid, 10, 15),
                                          gridCell(&world->grid, 38, 15), 100000);
    CHECK(distance >= 28 && distance < 80);
    CHECK(worldRouteDistance(world, &finder, foot, gridCell(&world->grid, 10, 15),
                             gridCell(&world->grid, 23, 26), 100000) == -1);
    CHECK(worldRouteDistance(world, &finder, foot, gridCell(&world->grid, 10, 15),
                             gridCell(&world->grid, 38, 15), 5) == -1);
    arenaDestroy(&arena);
}

int main(void) {
    Match* match = startCrossing();
    testPlacement(match);
    testNearestField(match);
    testThreats(match);
    testRouteDistance(match);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

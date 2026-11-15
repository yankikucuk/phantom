/*
 * Measures the route finding on a generated map of 512 by 512 cells with
 * rock fields and cliff ridges, and 2000 units of two movement classes.
 * Eight groups of 64 units, each standing together, are sent to eight
 * distant goals with shared flow fields, and then a thousand scattered
 * units are sent alone to random goals, sixty-four commands per tick. The
 * test runs until every field and every route is finished, at least for
 * 900 ticks, and it prints the time to build the clusters, how many ticks
 * the work took within the route budget, and the average and the longest
 * tick time. Before that, it compares plain A* with the hierarchical
 * planner on the same routes.
 */

#include "check.h"
#include "engine/core/random.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

enum {
    MAP_EDGE = 512,
    UNIT_COUNT = 2000,
    WHEELED_SHARE = 4,
    /* The members of the groups follow the units of the single orders. */
    GROUP_FIRST = 1000,
    SINGLE_ORDERS = 1000,
    GROUP_COUNT = 8,
    GROUP_SIZE = 64,
    TICK_COUNT = 900,
    TICK_LIMIT = 6000,
    COMPARED_ROUTES = 100,
    UNLIMITED = 100000000,
    /* The members of a group stand within this many cells of its centre. */
    GROUP_REACH = 6,
    GROUND = 0,
    ROCK = 1,
    CLIFF = 2,
    FOOT = 0,
    WHEELED = 1,
    /* The units of the wheeled class use this entity type. */
    TEST_WHEELED = 3,
};

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* The test definitions with rock and cliff, and a wheeled class that cannot climb rock. */
static GameDefinitions largeMapDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.terrainClassCount = 3;
    strcpy(definitions.terrainClasses[ROCK].name, "rock");
    strcpy(definitions.terrainClasses[CLIFF].name, "cliff");
    definitions.movementClasses[FOOT].costs[ROCK] = 2 * FIXED_ONE;
    definitions.movementClassCount = 2;
    strcpy(definitions.movementClasses[WHEELED].name, "wheeled");
    definitions.movementClasses[WHEELED].costs[GROUND] = FIXED_ONE;
    definitions.entityTypes[TEST_WHEELED] = definitions.entityTypes[TEST_DUMMY];
    strcpy(definitions.entityTypes[TEST_WHEELED].name, "wheeledDummy");
    definitions.entityTypes[TEST_WHEELED].movement.movementClass = WHEELED;
    definitions.entityTypeCount = 4;
    return definitions;
}

static void paintRectangle(uint8_t* terrain, uint32_t left, uint32_t bottom, uint32_t width,
                           uint32_t height, uint8_t terrainClass) {
    for (uint32_t y = bottom; y < bottom + height && y < MAP_EDGE; y++) {
        for (uint32_t x = left; x < left + width && x < MAP_EDGE; x++) {
            terrain[y * MAP_EDGE + x] = terrainClass;
        }
    }
}

/*
 * Scatters fields of rock and short ridges of cliff, which run north to
 * south or east to west, so that routes must bend around them.
 */
static void generateMap(Random* random, uint8_t* terrain) {
    memset(terrain, GROUND, (size_t)MAP_EDGE * MAP_EDGE);
    for (uint32_t number = 0; number < 900; number++) {
        paintRectangle(terrain, randomBelow(random, MAP_EDGE), randomBelow(random, MAP_EDGE),
                       3 + randomBelow(random, 12), 3 + randomBelow(random, 12), ROCK);
    }
    for (uint32_t number = 0; number < 700; number++) {
        uint32_t length = 6 + randomBelow(random, 30);
        bool northward = randomBelow(random, 2) == 0;
        paintRectangle(terrain, randomBelow(random, MAP_EDGE), randomBelow(random, MAP_EDGE),
                       northward ? 2 : length, northward ? length : 2, CLIFF);
    }
}

static WorldPosition randomPlace(Random* random, const World* world, uint8_t movementClass) {
    for (;;) {
        int32_t x = (int32_t)randomBelow(random, MAP_EDGE);
        int32_t y = (int32_t)randomBelow(random, MAP_EDGE);
        if (gridCost(&world->grid, movementClass, gridCell(&world->grid, x, y)) > 0) {
            WorldPosition position = testPosition(x, y);
            position.x += FIXED_ONE / 2;
            position.y += FIXED_ONE / 2;
            return position;
        }
    }
}

/* Returns a random place near the centre that the movement class can enter. */
static WorldPosition placeNear(Random* random, const World* world, WorldPosition centre) {
    for (;;) {
        int32_t x =
            fixedFloor(centre.x) - GROUP_REACH + (int32_t)randomBelow(random, 2 * GROUP_REACH);
        int32_t y =
            fixedFloor(centre.y) - GROUP_REACH + (int32_t)randomBelow(random, 2 * GROUP_REACH);
        uint32_t cell = gridCell(&world->grid, x, y);
        if (cell != GRID_OUTSIDE && gridCost(&world->grid, FOOT, cell) > 0) {
            WorldPosition position = testPosition(x, y);
            position.x += FIXED_ONE / 2;
            position.y += FIXED_ONE / 2;
            return position;
        }
    }
}

typedef struct Timing {
    double total;
    double longest;
    uint32_t ticks;
} Timing;

static void timedTick(World* world, const Command* commands, uint32_t count, Timing* timing) {
    double start = secondsNow();
    worldTick(world, commands, count);
    double spent = secondsNow() - start;
    timing->total += spent;
    timing->longest = spent > timing->longest ? spent : timing->longest;
    timing->ticks++;
}

/*
 * Counts the single orders whose units have received their first route,
 * among the units ordered so far. A unit that walked to its goal while it
 * waited may arrive in the tick its route comes, so a route shows as the
 * end of the wait rather than as a unit following one.
 */
static uint32_t plannedSingles(const World* world, const Handle* units, uint32_t ordered,
                               bool* planned) {
    uint32_t count = 0;
    for (uint32_t number = 0; number < SINGLE_ORDERS; number++) {
        uint32_t index = handleIndex(units[number]);
        planned[number] |= number < ordered && world->movements[index].state != MOVEMENT_WAITING;
        count += planned[number];
    }
    return count;
}

/* Counts the flow fields that have been ready at least once. */
static uint32_t fieldsEverReady(const World* world, bool* ready) {
    uint32_t count = 0;
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        ready[slot] |= world->flowFields.fields[slot].state == FLOW_FIELD_READY;
        count += ready[slot];
    }
    return count;
}

/* Sends the next scattered units alone to random places, in commands of one unit each. */
static uint32_t orderSingles(World* world, Random* random, const Handle* units, uint32_t first,
                             Command* commands) {
    uint32_t count = 0;
    for (uint32_t number = first;
         number < first + WORLD_MAX_COMMANDS_PER_TICK && number < SINGLE_ORDERS; number++) {
        commands[count] = (Command){
            .tick = world->tick + 1,
            .sequence = GROUP_COUNT + number,
            .type = COMMAND_MOVE,
            .targetPosition = randomPlace(random, world, FOOT),
            .entityCount = 1,
        };
        commands[count].entities[0] = units[number];
        count++;
    }
    return count;
}

/* Sends eight groups of foot soldiers, each in one command, to eight places. */
static uint32_t orderGroups(World* world, Random* random, const Handle* units, Command* commands) {
    for (uint32_t group = 0; group < GROUP_COUNT; group++) {
        commands[group] = (Command){
            .tick = world->tick + 1,
            .sequence = group,
            .type = COMMAND_MOVE,
            .targetPosition = randomPlace(random, world, FOOT),
            .entityCount = GROUP_SIZE,
        };
        for (uint32_t member = 0; member < GROUP_SIZE; member++) {
            commands[group].entities[member] = units[GROUP_FIRST + group * GROUP_SIZE + member];
        }
    }
    return GROUP_COUNT;
}

/*
 * Spawns the units: first the thousand scattered foot soldiers for the
 * single orders, then the groups, each around its own centre, and then the
 * rest, of which every fourth one is wheeled.
 */
static void spawnUnits(World* world, Random* random, Handle* units) {
    WorldPosition centre = {0};
    for (uint32_t number = 0; number < UNIT_COUNT; number++) {
        bool inGroup = number >= GROUP_FIRST && number < GROUP_FIRST + GROUP_COUNT * GROUP_SIZE;
        bool wheeled = !inGroup && number >= GROUP_FIRST && number % WHEELED_SHARE == 0;
        WorldPosition position = {0};
        if (inGroup) {
            if ((number - GROUP_FIRST) % GROUP_SIZE == 0) {
                centre = randomPlace(random, world, FOOT);
            }
            position = placeNear(random, world, centre);
        } else {
            position = randomPlace(random, world, wheeled ? WHEELED : FOOT);
        }
        units[number] = worldSpawn(world, wheeled ? TEST_WHEELED : TEST_DUMMY, 0, position, 0);
        CHECK(!handleIsNone(units[number]));
    }
}

/*
 * Plans the same random routes with plain A* over the whole grid and with
 * the hierarchical planner, and prints how many nodes each took from its
 * open lists and how long each took.
 */
static void compareWithPlainSearch(World* world, Random* random) {
    RouteContext context = {&world->grid, &world->clusters, &world->routeFinder};
    uint64_t plainNodes = 0;
    uint64_t plannedNodes = 0;
    double plainSeconds = 0.0;
    double plannedSeconds = 0.0;
    for (uint32_t route = 0; route < COMPARED_ROUTES; route++) {
        WorldPosition from = randomPlace(random, world, FOOT);
        WorldPosition to = randomPlace(random, world, FOOT);
        uint32_t start = gridCellAt(&world->grid, from.x, from.y);
        uint32_t goal = gridCellAt(&world->grid, to.x, to.y);
        uint32_t budget = UNLIMITED;
        double begin = secondsNow();
        routeSearchBegin(&world->routeFinder, &world->grid, FOOT, start, goal);
        CHECK(routeSearchContinue(&world->routeFinder, &world->grid, &budget));
        plainSeconds += secondsNow() - begin;
        plainNodes += UNLIMITED - budget;
        bool plainReaches = routeSearchEnd(&world->routeFinder) == goal;

        budget = UNLIMITED;
        begin = secondsNow();
        routePlannerBegin(&world->planner, &context, FOOT, start, goal, WORLD_MAX_WAYPOINTS,
                          &budget);
        CHECK(routePlannerContinue(&world->planner, &context, &budget));
        plannedSeconds += secondsNow() - begin;
        plannedNodes += UNLIMITED - budget;
        CHECK((routePlannerEnd(&world->planner) == goal) == plainReaches);
    }
    printf("%d routes: plain A* %.0f nodes and %.3f ms each, hierarchical %.0f nodes and %.3f "
           "ms each\n",
           COMPARED_ROUTES, (double)plainNodes / COMPARED_ROUTES,
           plainSeconds / COMPARED_ROUTES * 1000.0, (double)plannedNodes / COMPARED_ROUTES,
           plannedSeconds / COMPARED_ROUTES * 1000.0);
}

int main(void) {
    static uint8_t terrain[MAP_EDGE * MAP_EDGE];
    static World world;
    static Handle units[UNIT_COUNT];
    static Command commands[WORLD_MAX_COMMANDS_PER_TICK];
    Random random;
    randomSeed(&random, 512, 9);
    generateMap(&random, terrain);
    GameDefinitions definitions = largeMapDefinitions();
    double start = secondsNow();
    CHECK(worldCreate(&world, &definitions, MAP_EDGE, MAP_EDGE, terrain, 1, 3));
    double creation = secondsNow() - start;
    spawnUnits(&world, &random, units);
    compareWithPlainSearch(&world, &random);

    static bool planned[SINGLE_ORDERS];
    bool ready[FLOW_FIELD_COUNT] = {0};
    Timing timing = {0};
    uint32_t ordered = 0;
    uint32_t singlesPlanned = 0;
    uint32_t fieldsReady = 0;
    while (timing.ticks < TICK_LIMIT &&
           (timing.ticks < TICK_COUNT || singlesPlanned == 0 || fieldsReady == 0)) {
        uint32_t count = 0;
        if (timing.ticks == 0) {
            count = orderGroups(&world, &random, units, commands);
        } else if (ordered < SINGLE_ORDERS) {
            count = orderSingles(&world, &random, units, ordered, commands);
            ordered += count;
        }
        timedTick(&world, commands, count, &timing);
        if (singlesPlanned == 0 &&
            plannedSingles(&world, units, ordered, planned) == SINGLE_ORDERS) {
            singlesPlanned = world.tick;
        }
        if (fieldsReady == 0 && fieldsEverReady(&world, ready) == GROUP_COUNT) {
            fieldsReady = world.tick;
        }
    }
    printf("%ux%u cells, %u clusters, %u units; clusters built in %.1f ms; world memory %.1f MB\n",
           MAP_EDGE, MAP_EDGE, world.clusters.count, UNIT_COUNT, creation * 1000.0,
           (double)world.arena.used / (1024.0 * 1024.0));
    printf("%u single routes planned by tick %u; %u flow fields of %u units ready by tick %u\n",
           SINGLE_ORDERS, singlesPlanned, GROUP_COUNT, GROUP_SIZE, fieldsReady);
    printf("tick time over %u ticks: average %.3f ms, longest %.3f ms\n", timing.ticks,
           timing.total / timing.ticks * 1000.0, timing.longest * 1000.0);
    CHECK(singlesPlanned > 0 && fieldsReady > 0);
    worldDestroy(&world);
    return EXIT_SUCCESS;
}

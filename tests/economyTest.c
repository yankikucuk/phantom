/*
 * Tests the economy on an open field: a harvester drives to the nearest
 * field, gathers until it is full, returns to its owner's refinery and
 * unloads, which credits the owner, and it goes on until the field is
 * empty. It also takes the nearest of several fields, follows the harvest
 * ability to another field, stops when it is moved, and goes to the
 * nearest refinery of its own player only. Harvesters spread over the
 * cells of a field, and a resource that regrows fills its fields again.
 */

#include "check.h"
#include "economyDefinitions.h"
#include "strategy/simulation/world.h"
#include "strategy/simulation/worldQueries.h"

enum {
    FIELD_EDGE = 32,
};

static uint8_t resourceTypes[FIELD_EDGE * FIELD_EDGE];
static uint16_t resourceAmounts[FIELD_EDGE * FIELD_EDGE];

static void createField(World* world, uint32_t playerCount) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    GameDefinitions definitions = testEconomyDefinitions();
    CHECK(worldCreate(world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, playerCount, 5));
}

/* Places ore in the given cells of the field; every other cell holds none. */
static void placeOre(World* world, const int32_t (*cells)[2], uint32_t count, uint16_t amount) {
    for (uint32_t cell = 0; cell < FIELD_EDGE * FIELD_EDGE; cell++) {
        resourceAmounts[cell] = 0;
    }
    for (uint32_t number = 0; number < count; number++) {
        resourceAmounts[cells[number][1] * FIELD_EDGE + cells[number][0]] = amount;
    }
    CHECK(worldSetResources(world, resourceTypes, resourceAmounts));
}

static const Harvester* harvesterOf(const World* world, Handle entity) {
    CHECK(worldEntity(world, entity) != NULL);
    return &world->harvesters[handleIndex(entity)];
}

static void tickUntil(World* world, uint32_t tick) {
    while (world->tick < tick) {
        worldTick(world, NULL, 0);
    }
}

/* Runs ticks until the harvester reaches the state, and returns the tick, or fails after a limit.
 */
static uint32_t tickUntilState(World* world, Handle harvester, HarvesterState state) {
    for (uint32_t step = 0; step < 3000; step++) {
        if (harvesterOf(world, harvester)->state == state) {
            return world->tick;
        }
        worldTick(world, NULL, 0);
    }
    CHECK(false);
    return 0;
}

/*
 * One field of 250 ore lies twelve cells from the refinery. Each trip
 * brings 100 ore, so after three trips the owner has 250 more ore, the
 * field is empty and the harvester waits with nothing left to do.
 */
static void testHarvestCycle(void) {
    World world;
    createField(&world, 1);
    const int32_t cells[][2] = {{20, 10}};
    placeOre(&world, cells, 1, 250);
    worldSpawn(&world, TEST_REFINERY, 0, testPosition(6, 10), 0);
    Handle harvester = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(8, 10), 0);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_SEEKING);

    worldTick(&world, NULL, 0);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_TO_FIELD);
    uint32_t gatherStart = tickUntilState(&world, harvester, HARVESTER_GATHERING);
    WorldPosition position = world.positions[handleIndex(harvester)];
    CHECK(fixedFloor(position.x) == 20 && fixedFloor(position.y) == 10);

    /* Ten ticks of ten ore fill the harvester, and the field keeps the rest. */
    uint32_t gatherEnd = tickUntilState(&world, harvester, HARVESTER_TO_REFINERY);
    CHECK(gatherEnd - gatherStart == 10);
    CHECK(harvesterOf(&world, harvester)->cargo == 100);
    CHECK(world.resources.amounts[0] == 150);
    CHECK(world.players[0].stock[0] == TEST_STARTING_ORE);

    /* Unloading takes two ticks of fifty ore, and then the harvester goes back. */
    uint32_t unloadStart = tickUntilState(&world, harvester, HARVESTER_UNLOADING);
    uint32_t unloadEnd = tickUntilState(&world, harvester, HARVESTER_TO_FIELD);
    CHECK(unloadEnd - unloadStart == 2);
    CHECK(world.players[0].stock[0] == TEST_STARTING_ORE + 100);
    CHECK(harvesterOf(&world, harvester)->cargo == 0);

    /* After three trips the field is empty, and the last load of fifty arrives as well. */
    while (world.players[0].stock[0] < TEST_STARTING_ORE + 250 && world.tick < 3000) {
        worldTick(&world, NULL, 0);
    }
    tickUntil(&world, world.tick + 30);
    CHECK(world.resources.amounts[0] == 0);
    CHECK(world.players[0].stock[0] == TEST_STARTING_ORE + 250);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_SEEKING);
    CHECK(harvesterOf(&world, harvester)->cargo == 0);
    worldDestroy(&world);
}

static Command harvestCommand(Handle harvester, int32_t x, int32_t y) {
    Command command = {.tick = 1, .type = COMMAND_USE_ABILITY, .parameter = ABILITY_HARVEST};
    command.targetPosition = testCellCentre(x, y);
    command.entityCount = 1;
    command.entities[0] = harvester;
    return command;
}

/*
 * The harvester takes the nearest of two fields, the harvest ability sends
 * it to the field nearest to the target instead, and a move order makes it
 * stop harvesting.
 */
static void testFieldChoiceAndOrders(void) {
    World world;
    createField(&world, 1);
    const int32_t cells[][2] = {{12, 10}, {12, 25}};
    placeOre(&world, cells, 2, 300);
    worldSpawn(&world, TEST_REFINERY, 0, testPosition(6, 10), 0);
    Handle harvester = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(8, 12), 0);
    worldTick(&world, NULL, 0);
    CHECK(harvesterOf(&world, harvester)->field == 0);

    Command order = harvestCommand(harvester, 13, 24);
    order.tick = world.tick + 1;
    worldTick(&world, &order, 1);
    worldTick(&world, NULL, 0);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_TO_FIELD);
    CHECK(harvesterOf(&world, harvester)->field == 1);

    Command move = {.tick = world.tick + 1, .type = COMMAND_MOVE, .entityCount = 1};
    move.entities[0] = harvester;
    move.targetPosition = testCellCentre(3, 3);
    worldTick(&world, &move, 1);
    tickUntil(&world, world.tick + 200);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_IDLE);
    CHECK(world.resources.amounts[0] == 300 && world.resources.amounts[1] == 300);

    /* An unknown ability is ignored as a whole. */
    Command unknown = harvestCommand(harvester, 12, 10);
    unknown.tick = world.tick + 1;
    unknown.parameter = 7;
    worldTick(&world, &unknown, 1);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_IDLE);
    worldDestroy(&world);
}

/*
 * Two harvesters that set out together for a field of three cells take two
 * different cells, and a third shares a cell only once every cell is taken.
 */
static void testHarvestersSpread(void) {
    World world;
    createField(&world, 1);
    const int32_t cells[][2] = {{20, 10}, {21, 10}};
    placeOre(&world, cells, 2, 300);
    worldSpawn(&world, TEST_REFINERY, 0, testPosition(6, 10), 0);
    Handle first = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(9, 10), 0);
    Handle second = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(9, 12), 0);
    worldTick(&world, NULL, 0);
    CHECK(harvesterOf(&world, first)->state == HARVESTER_TO_FIELD);
    CHECK(harvesterOf(&world, second)->state == HARVESTER_TO_FIELD);
    CHECK(harvesterOf(&world, first)->field != harvesterOf(&world, second)->field);
    Handle third = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(9, 8), 0);
    worldTick(&world, NULL, 0);
    CHECK(harvesterOf(&world, third)->state == HARVESTER_TO_FIELD);
    CHECK(harvesterOf(&world, third)->field == 0);
    worldDestroy(&world);
}

enum {
    WIDE_EDGE = 90,
    TALL_EDGE = 70,
    SEEKERS = 160,
};

/* A small generator of the test's own, so the layout is the same on every machine. */
static uint32_t nextNumber(uint32_t* state) {
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

/*
 * Returns the field that a walk over the whole list picks for a harvester
 * searching from the point: the nearest field with ore that is not taken,
 * the first in the list among equals, or the nearest taken one when every
 * field is taken.
 */
static int32_t expectedField(const World* world, WorldPosition point, const bool* taken) {
    int32_t best[2] = {-1, -1};
    int64_t bestDistance[2] = {INT64_MAX, INT64_MAX};
    for (uint32_t slot = 0; slot < world->resources.count; slot++) {
        uint32_t cell = world->resources.cells[slot];
        if (world->resources.amounts[slot] == 0) {
            continue;
        }
        int64_t deltaX =
            (int64_t)fixedFromInt((int32_t)(cell % WIDE_EDGE)) + FIXED_ONE / 2 - point.x;
        int64_t deltaY =
            (int64_t)fixedFromInt((int32_t)(cell / WIDE_EDGE)) + FIXED_ONE / 2 - point.y;
        int64_t distance = deltaX * deltaX + deltaY * deltaY;
        uint32_t kind = taken[slot];
        if (distance < bestDistance[kind]) {
            best[kind] = (int32_t)slot;
            bestDistance[kind] = distance;
        }
    }
    return best[0] >= 0 ? best[0] : best[1];
}

/*
 * The index of the fields picks exactly the field that a walk over the
 * whole list picks, on a map whose edges are no multiple of the index's
 * squares, with fields scattered and some emptied, harvesters on whole
 * cells and corners so that distances tie, and more harvesters than
 * fields in one corner, so that some must share. The question of computer
 * opponents, worldNearestField, searches the same index and answers as
 * the walk does when no field is taken.
 */
static void testIndexMatchesTheWholeList(void) {
    static uint8_t terrain[WIDE_EDGE * TALL_EDGE];
    static uint8_t types[WIDE_EDGE * TALL_EDGE];
    static uint16_t amounts[WIDE_EDGE * TALL_EDGE];
    static World world;
    GameDefinitions definitions = testEconomyDefinitions();
    CHECK(worldCreate(&world, &definitions, WIDE_EDGE, TALL_EDGE, terrain, 1, 5));
    uint32_t state = 2026;
    for (uint32_t cell = 0; cell < WIDE_EDGE * TALL_EDGE; cell++) {
        amounts[cell] = nextNumber(&state) % 53 == 0 ? 50 : 0;
    }
    CHECK(worldSetResources(&world, types, amounts));
    for (uint32_t slot = 0; slot < world.resources.count; slot += 7) {
        world.resources.amounts[slot] = 0;
    }
    WorldPosition points[SEEKERS];
    for (uint32_t number = 0; number < SEEKERS; number++) {
        Fixed half = (Fixed)(nextNumber(&state) % 2) * (FIXED_ONE / 2);
        points[number] =
            (WorldPosition){fixedFromInt((int32_t)(nextNumber(&state) % WIDE_EDGE)) + half,
                            fixedFromInt((int32_t)(nextNumber(&state) % TALL_EDGE)) + half, 0};
        if (number >= SEEKERS / 2) {
            points[number] = testCellCentre(1 + (int32_t)number % 3, 1);
        }
        CHECK(!handleIsNone(worldSpawn(&world, TEST_HARVESTER, 0, points[number], 0)));
    }
    static bool taken[WIDE_EDGE * TALL_EDGE];
    for (uint32_t number = 0; number < SEEKERS; number++) {
        int32_t nearest = expectedField(&world, points[number], taken);
        CHECK(worldNearestField(&world, -1, points[number]) == nearest);
        CHECK(worldNearestField(&world, 0, points[number]) == nearest);
        CHECK(worldNearestField(&world, 1, points[number]) == -1);
    }
    int32_t expected[SEEKERS];
    for (uint32_t number = 0; number < SEEKERS; number++) {
        expected[number] = expectedField(&world, points[number], taken);
        CHECK(expected[number] >= 0);
        taken[expected[number]] = true;
    }
    worldTick(&world, NULL, 0);
    for (uint32_t number = 0; number < SEEKERS; number++) {
        CHECK(world.harvesters[number].state == HARVESTER_TO_FIELD);
        CHECK(world.harvesters[number].field == expected[number]);
    }
    worldDestroy(&world);
}

/*
 * Ore that regrows three units a second fills an emptied field by exactly
 * three units in every second, up to the amount the map gave it, while ore
 * that does not regrow stays empty.
 */
static void testFieldsRegrow(void) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    for (int regrows = 0; regrows <= 1; regrows++) {
        World world;
        GameDefinitions definitions = testEconomyDefinitions();
        definitions.resources[0].regrowth = regrows ? 3 * FIXED_ONE : 0;
        CHECK(worldCreate(&world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 1, 5));
        const int32_t cells[][2] = {{20, 10}};
        placeOre(&world, cells, 1, 10);
        world.resources.amounts[0] = 0;
        tickUntil(&world, world.tick + TEST_TICKS_PER_SECOND);
        CHECK(world.resources.amounts[0] == (regrows ? 3 : 0));
        tickUntil(&world, world.tick + 10 * TEST_TICKS_PER_SECOND);
        CHECK(world.resources.amounts[0] == (regrows ? 10 : 0));
        CHECK(world.resources.capacities[0] == 10);
        worldDestroy(&world);
    }
}

/* A harvester returns to its own player's refinery, even when another player's lies nearer. */
static void testOwnRefineryOnly(void) {
    World world;
    createField(&world, 2);
    const int32_t cells[][2] = {{16, 16}};
    placeOre(&world, cells, 1, 300);
    worldSpawn(&world, TEST_REFINERY, 1, testPosition(20, 16), 0);
    Handle own = worldSpawn(&world, TEST_REFINERY, 0, testPosition(4, 16), 0);
    Handle harvester = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(15, 16), 0);
    tickUntilState(&world, harvester, HARVESTER_TO_REFINERY);
    CHECK(handleEquals(harvesterOf(&world, harvester)->refinery, own));
    tickUntilState(&world, harvester, HARVESTER_TO_FIELD);
    CHECK(world.players[0].stock[0] == TEST_STARTING_ORE + 100);
    CHECK(world.players[1].stock[0] == TEST_STARTING_ORE);
    worldDestroy(&world);
}

/* A harvester without any refinery keeps its load and waits. */
static void testNoRefinery(void) {
    World world;
    createField(&world, 1);
    const int32_t cells[][2] = {{10, 10}};
    placeOre(&world, cells, 1, 300);
    Handle harvester = worldSpawn(&world, TEST_HARVESTER, 0, testCellCentre(8, 10), 0);
    tickUntil(&world, 400);
    CHECK(harvesterOf(&world, harvester)->cargo == 100);
    CHECK(harvesterOf(&world, harvester)->state == HARVESTER_SEEKING);
    CHECK(world.resources.amounts[0] == 200);
    CHECK(world.players[0].stock[0] == TEST_STARTING_ORE);
    worldDestroy(&world);
}

/*
 * Once a game has a building that provides the minimap, a player has the
 * minimap only while owning one that stands and has power; without such a
 * building in the game, every player always has it.
 */
static void testMinimapProvider(void) {
    static WorldSnapshot snapshot;
    World world;
    createField(&world, 2);
    worldPublish(&world, &snapshot);
    CHECK(snapshot.minimapAvailable[0] && snapshot.minimapAvailable[1]);
    worldDestroy(&world);

    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    GameDefinitions definitions = testEconomyDefinitions();
    definitions.entityTypes[TEST_REFINERY].building.providesMinimap = true;
    definitions.entityTypes[TEST_REFINERY].building.needsPower = true;
    definitions.minimapNeedsProvider = true;
    CHECK(worldCreate(&world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 5));
    worldPublish(&world, &snapshot);
    CHECK(!snapshot.minimapAvailable[0] && !snapshot.minimapAvailable[1]);

    worldSpawn(&world, TEST_PLANT, 0, testCellCentre(4, 4), 0);
    Handle provider = worldSpawn(&world, TEST_REFINERY, 0, testCellCentre(10, 4), 0);
    tickUntil(&world, 1);
    worldPublish(&world, &snapshot);
    CHECK(snapshot.minimapAvailable[0] && !snapshot.minimapAvailable[1]);

    /* Without enough power the provider stops, and so does the minimap. */
    for (int32_t number = 0; number < 3; number++) {
        worldSpawn(&world, TEST_BARRACKS, 0, testCellCentre(4 + 4 * number, 12), 0);
    }
    tickUntil(&world, 2);
    worldPublish(&world, &snapshot);
    CHECK(world.players[0].powerUsed > world.players[0].powerMade);
    CHECK(!snapshot.minimapAvailable[0]);
    CHECK(worldEntity(&world, provider) != NULL);
    worldDestroy(&world);
}

int main(void) {
    testMinimapProvider();
    testHarvestCycle();
    testFieldChoiceAndOrders();
    testHarvestersSpread();
    testIndexMatchesTheWholeList();
    testFieldsRegrow();
    testOwnRefineryOnly();
    testNoRefinery();
    return EXIT_SUCCESS;
}

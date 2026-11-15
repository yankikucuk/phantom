/*
 * Tests production and buildings on an open field: the cost that is paid
 * step by step and refunded on cancel, the length of a queue, the
 * prerequisites of the tech tree, the slowdown of a player without enough
 * power, units that leave their factory toward its rally point, the rules
 * of placement, the free unit of a building, selling and repairing, and
 * the checks with which the simulation ignores invalid commands.
 */

#include "check.h"
#include "economyDefinitions.h"
#include "strategy/simulation/world.h"

enum {
    FIELD_EDGE = 32,
};

/* The ten ticks of a barracks cost 300 ore, so every tick at full speed pays 30. */
static const uint32_t BARRACKS_STEP = 30;

typedef struct Base {
    World world;
    Handle yard;
    Handle plant;
} Base;

/* Every cell is ground, except a block of rock at x 26 to 28 and y 2 to 4. */
static void createBase(Base* base, bool withPlant) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    for (int32_t y = 2; y <= 4; y++) {
        for (int32_t x = 26; x <= 28; x++) {
            terrain[y * FIELD_EDGE + x] = TEST_ROCK;
        }
    }
    GameDefinitions definitions = testEconomyDefinitions();
    CHECK(worldCreate(&base->world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 9));
    base->yard = worldSpawn(&base->world, TEST_YARD, 0, testCellCentre(5, 5), 0);
    base->plant = HANDLE_NONE;
    if (withPlant) {
        base->plant = worldSpawn(&base->world, TEST_PLANT, 0, testPosition(10, 5), 0);
    }
}

static Command orderFor(uint8_t type, Handle entity, uint16_t parameter) {
    Command command = {.type = type, .parameter = parameter, .entityCount = 1};
    command.entities[0] = entity;
    return command;
}

/* Applies one command on the next tick. */
static void give(World* world, Command command) {
    command.tick = world->tick + 1;
    command.sequence = world->tick;
    worldTick(world, &command, 1);
}

static void tickTimes(World* world, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        worldTick(world, NULL, 0);
    }
}

static uint32_t ore(const World* world, uint8_t player) {
    return world->players[player].stock[0];
}

static const Factory* factoryOf(const World* world, Handle entity) {
    CHECK(worldEntity(world, entity) != NULL);
    return &world->factories[handleIndex(entity)];
}

static uint32_t countOfType(const World* world, uint16_t type) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&world->entities, index);
        count += worldEntity(world, entity) != NULL && world->entityTypes[index] == type;
    }
    return count;
}

/*
 * The barracks are paid in ten steps of 30 ore, one on every tick of its
 * production, and cancelling refunds every step paid so far.
 */
static void testStagedCostAndRefund(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_BARRACKS));
    CHECK(factoryOf(world, base.yard)->queueCount == 1);
    CHECK(ore(world, 0) == TEST_STARTING_ORE - BARRACKS_STEP);
    tickTimes(world, 3);
    CHECK(ore(world, 0) == TEST_STARTING_ORE - 4 * BARRACKS_STEP);
    CHECK(factoryOf(world, base.yard)->paid[0] == 4 * BARRACKS_STEP);
    give(world, orderFor(COMMAND_CANCEL, base.yard, TEST_BARRACKS));
    CHECK(ore(world, 0) == TEST_STARTING_ORE);
    CHECK(factoryOf(world, base.yard)->queueCount == 0);

    /* A finished building waits without paying more, and cancelling it refunds the whole cost. */
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_BARRACKS));
    tickTimes(world, 20);
    CHECK(factoryOf(world, base.yard)->ready);
    CHECK(ore(world, 0) == TEST_STARTING_ORE - 300);
    give(world, orderFor(COMMAND_CANCEL, base.yard, TEST_BARRACKS));
    CHECK(ore(world, 0) == TEST_STARTING_ORE);
    worldDestroy(world);
}

/* Production stops while the owner cannot pay the next step, and goes on once it can. */
static void testProductionWaitsForMoney(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    world->players[0].stock[0] = 2 * BARRACKS_STEP + 10;
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_BARRACKS));
    tickTimes(world, 5);
    CHECK(factoryOf(world, base.yard)->paid[0] == 2 * BARRACKS_STEP);
    CHECK(ore(world, 0) == 10);
    world->players[0].stock[0] += 1000;
    tickTimes(world, 8);
    CHECK(factoryOf(world, base.yard)->ready);
    worldDestroy(world);
}

/* The yard's queue holds three orders, and a fourth is ignored. */
static void testQueueLimit(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    for (int order = 0; order < 4; order++) {
        give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_PLANT));
    }
    CHECK(factoryOf(world, base.yard)->queueCount == 3);
    worldDestroy(world);
}

/*
 * The barracks need a plant. Without one the order is ignored, with one it
 * is accepted, and while the plant is gone the order waits without paying.
 */
static void testTechTree(void) {
    Base base;
    createBase(&base, false);
    World* world = &base.world;
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_BARRACKS));
    CHECK(factoryOf(world, base.yard)->queueCount == 0);
    CHECK((world->players[0].buildings & ((EntityTypeSet)1 << TEST_PLANT)) == 0);

    base.plant = worldSpawn(world, TEST_PLANT, 0, testPosition(10, 5), 0);
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_BARRACKS));
    CHECK(factoryOf(world, base.yard)->queueCount == 1);
    tickTimes(world, 2);
    uint32_t paid = factoryOf(world, base.yard)->paid[0];
    CHECK(paid == 3 * BARRACKS_STEP);

    world->healths[handleIndex(base.plant)] = 0;
    world->pendingDamage[handleIndex(base.plant)] = 1;
    tickTimes(world, 5);
    CHECK(worldEntity(world, base.plant) == NULL);
    CHECK(factoryOf(world, base.yard)->paid[0] == paid);
    CHECK((world->players[0].buildings & ((EntityTypeSet)1 << TEST_PLANT)) == 0);
    worldDestroy(world);
}

/*
 * The plant makes 20 power and the barracks use 30, so the player runs
 * short, and the yard works at half speed: a plant of ten ticks takes
 * twenty, paying half a step per tick.
 */
static void testPowerShortage(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 5), 0);
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_PLANT));
    CHECK(world->players[0].powerMade == 20 && world->players[0].powerUsed == 30);
    tickTimes(world, 18);
    CHECK(!factoryOf(world, base.yard)->ready);
    CHECK(factoryOf(world, base.yard)->paid[0] == 95);
    tickTimes(world, 1);
    CHECK(factoryOf(world, base.yard)->ready);
    CHECK(ore(world, 0) == TEST_STARTING_ORE - 100);
    worldDestroy(world);
}

/*
 * A plant whose power follows its health makes the share of its 20 power
 * that its health is of 100, rounded down: 20 at full health, 13 at 65.5,
 * none at the last fraction of a point. The barracks still use all 30.
 * Without the flag a damaged plant makes its whole power, as before.
 */
static void testPowerFollowsHealth(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 5), 0);
    uint32_t plant = handleIndex(base.plant);
    world->healths[plant] = 65 * FIXED_ONE + FIXED_ONE / 2;
    tickTimes(world, 1);
    CHECK(world->players[0].powerMade == 20 && world->players[0].powerUsed == 30);
    world->definitions.entityTypes[TEST_PLANT].building.powerFollowsHealth = true;
    tickTimes(world, 1);
    CHECK(world->players[0].powerMade == 13 && world->players[0].powerUsed == 30);
    world->healths[plant] = 1;
    tickTimes(world, 1);
    CHECK(world->players[0].powerMade == 0);
    world->healths[plant] = 100 * FIXED_ONE;
    tickTimes(world, 1);
    CHECK(world->players[0].powerMade == 20);
    worldDestroy(world);
}

/*
 * A finished dummy leaves its barracks for a free cell beside it and walks
 * to the rally point, and the next one appears in another cell.
 */
static void testUnitsLeaveForTheRallyPoint(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    Handle barracks = worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 5), 0);
    Command rally = orderFor(COMMAND_RALLY, barracks, 0);
    rally.targetPosition = testCellCentre(20, 15);
    give(world, rally);
    give(world, orderFor(COMMAND_PRODUCE, barracks, TEST_DUMMY));
    give(world, orderFor(COMMAND_PRODUCE, barracks, TEST_DUMMY));
    CHECK(factoryOf(world, barracks)->queueCount == 2);
    CHECK(countOfType(world, TEST_DUMMY) == 0);
    /* Each dummy takes twenty ticks, because the barracks leave the player short of power. */
    tickTimes(world, 19);
    CHECK(countOfType(world, TEST_DUMMY) == 1);
    CHECK(factoryOf(world, barracks)->queueCount == 1);
    tickTimes(world, 300);
    CHECK(countOfType(world, TEST_DUMMY) == 2);
    CHECK(factoryOf(world, barracks)->queueCount == 0);
    uint32_t arrived = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&world->entities, index);
        if (worldEntity(world, entity) != NULL && world->entityTypes[index] == TEST_DUMMY) {
            WorldPosition position = world->positions[index];
            arrived += fixedLength(position.x - rally.targetPosition.x,
                                   position.y - rally.targetPosition.y) < 2 * FIXED_ONE;
        }
    }
    CHECK(arrived == 2);
    worldDestroy(world);
}

/* Produces a building in the yard until it waits to be placed. */
static void finishBuilding(World* world, Handle yard, uint16_t type) {
    give(world, orderFor(COMMAND_PRODUCE, yard, type));
    tickTimes(world, 40);
    CHECK(factoryOf(world, yard)->ready);
}

/*
 * A plant fits where every cell of its footprint is buildable, free and
 * empty, and where it lies within two cells of a building of its owner.
 */
static void testPlacementRules(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    static uint8_t types[FIELD_EDGE * FIELD_EDGE];
    static uint16_t amounts[FIELD_EDGE * FIELD_EDGE];
    amounts[9 * FIELD_EDGE + 5] = 100;
    CHECK(worldSetResources(world, types, amounts));
    worldSpawn(world, TEST_DUMMY, 1, testCellCentre(8, 8), 0);
    worldSpawn(world, TEST_YARD, 0, testCellCentre(27, 7), 0);

    /* The yard covers x 4 to 6, so the plant's footprint from x 8 lies one cell away. */
    CHECK(worldCanPlace(world, 0, TEST_PLANT, testPosition(9, 3)));
    CHECK(worldCanPlace(world, 0, TEST_PLANT, testPosition(10, 2)));
    CHECK(!worldCanPlace(world, 0, TEST_PLANT, testPosition(16, 2)));
    CHECK(!worldCanPlace(world, 1, TEST_PLANT, testPosition(9, 3)));
    /* The plant at x 9 to 10 covers its cells, and the map's edge cuts a footprint off. */
    CHECK(!worldCanPlace(world, 0, TEST_PLANT, testPosition(10, 6)));
    CHECK(!worldCanPlace(world, 0, TEST_PLANT, testPosition(0, 5)));
    /* The ore at (5, 9), the enemy dummy at (8, 8) and the rock near the far yard block. */
    CHECK(!worldCanPlace(world, 0, TEST_PLANT, testPosition(5, 9)));
    CHECK(worldCanPlace(world, 0, TEST_PLANT, testPosition(4, 9)));
    CHECK(!worldCanPlace(world, 0, TEST_PLANT, testPosition(9, 9)));
    CHECK(worldCanPlace(world, 0, TEST_PLANT, testPosition(10, 9)));
    CHECK(!worldCanPlace(world, 0, TEST_PLANT, testPosition(27, 3)));
    CHECK(worldCanPlace(world, 0, TEST_PLANT, testPosition(30, 7)));
    /* Only buildings can be placed. */
    CHECK(!worldCanPlace(world, 0, TEST_DUMMY, testPosition(9, 3)));

    finishBuilding(world, base.yard, TEST_PLANT);
    Command badPlace = orderFor(COMMAND_PLACE, base.yard, TEST_PLANT);
    badPlace.targetPosition = testPosition(16, 2);
    give(world, badPlace);
    CHECK(factoryOf(world, base.yard)->ready);
    Command place = badPlace;
    place.targetPosition = testPosition(9, 3);
    give(world, place);
    CHECK(factoryOf(world, base.yard)->queueCount == 0);
    CHECK(countOfType(world, TEST_PLANT) == 2);
    /* The plant's cells can no longer be entered, and the clusters around them were rebuilt. */
    CHECK(gridCost(&world->grid, 0, gridCell(&world->grid, 8, 2)) == 0);
    CHECK(world->clusters.changed[0] != 0);
    worldDestroy(world);
}

/* A refinery that is placed brings its harvester, which appears beside it. */
static void testFreeUnit(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    finishBuilding(world, base.yard, TEST_REFINERY);
    CHECK(countOfType(world, TEST_HARVESTER) == 0);
    Command place = orderFor(COMMAND_PLACE, base.yard, TEST_REFINERY);
    place.targetPosition = testPosition(5, 10);
    give(world, place);
    CHECK(countOfType(world, TEST_REFINERY) == 1);
    CHECK(countOfType(world, TEST_HARVESTER) == 1);
    worldDestroy(world);
}

/*
 * Selling the plant returns half of its 100 ore. A barracks that has lost
 * half of its health regains an eighth of its maximum per tick under
 * repair, and the whole repair costs half of the half of its cost that is
 * missing, 75 ore, of which the first step pays 18.
 */
static void testSellAndRepair(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    Command sell = orderFor(COMMAND_SELL, base.plant, 0);
    give(world, sell);
    CHECK(worldEntity(world, base.plant) == NULL);
    CHECK(ore(world, 0) == TEST_STARTING_ORE + 50);
    CHECK(world->players[0].powerMade == 0);

    Handle barracks = worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 5), 0);
    uint32_t index = handleIndex(barracks);
    world->healths[index] = 50 * FIXED_ONE;
    uint32_t before = ore(world, 0);
    give(world, orderFor(COMMAND_REPAIR, barracks, 0));
    CHECK(world->repairs[index].active);
    CHECK(world->healths[index] == 62 * FIXED_ONE + FIXED_ONE / 2);
    CHECK(ore(world, 0) == before - 18);
    tickTimes(world, 3);
    CHECK(world->healths[index] == 100 * FIXED_ONE);
    CHECK(!world->repairs[index].active);
    CHECK(ore(world, 0) == before - 75);

    /* A repair can be stopped again, and a building at full health does not start one. */
    world->healths[index] = 50 * FIXED_ONE;
    give(world, orderFor(COMMAND_REPAIR, barracks, 0));
    give(world, orderFor(COMMAND_REPAIR, barracks, 0));
    CHECK(!world->repairs[index].active);
    CHECK(world->healths[index] == 62 * FIXED_ONE + FIXED_ONE / 2);
    give(world, orderFor(COMMAND_REPAIR, base.yard, 0));
    CHECK(!world->repairs[handleIndex(base.yard)].active);
    worldDestroy(world);
}

/* Applies a command to one base and nothing to another, and tells whether they still match. */
static bool isIgnored(Command command) {
    Base withCommand;
    Base without;
    createBase(&withCommand, true);
    createBase(&without, true);
    worldSpawn(&withCommand.world, TEST_YARD, 1, testCellCentre(25, 25), 0);
    worldSpawn(&without.world, TEST_YARD, 1, testCellCentre(25, 25), 0);
    command.tick = 1;
    worldTick(&withCommand.world, &command, 1);
    worldTick(&without.world, NULL, 0);
    bool ignored = worldHash(&withCommand.world) == worldHash(&without.world);
    worldDestroy(&withCommand.world);
    worldDestroy(&without.world);
    return ignored;
}

static void testCommandValidation(void) {
    Base base;
    createBase(&base, true);
    Handle yard = base.yard;
    Handle plant = base.plant;
    /* The scenes of isIgnored spawn the other player's yard next, so it gets this handle too. */
    Handle otherYard = worldSpawn(&base.world, TEST_YARD, 1, testCellCentre(25, 25), 0);
    worldDestroy(&base.world);

    CHECK(!isIgnored(orderFor(COMMAND_PRODUCE, yard, TEST_PLANT)));
    Command twoFactories = orderFor(COMMAND_PRODUCE, yard, TEST_PLANT);
    twoFactories.entities[twoFactories.entityCount++] = yard;
    CHECK(isIgnored(twoFactories));
    CHECK(isIgnored(orderFor(COMMAND_PRODUCE, plant, TEST_PLANT)));
    CHECK(isIgnored(orderFor(COMMAND_PRODUCE, yard, TEST_DUMMY)));
    CHECK(isIgnored(orderFor(COMMAND_PRODUCE, yard, TEST_YARD)));
    CHECK(isIgnored(orderFor(COMMAND_PRODUCE, yard, 200)));
    Command foreign = orderFor(COMMAND_PRODUCE, otherYard, TEST_PLANT);
    CHECK(isIgnored(foreign));
    foreign.player = 1;
    CHECK(!isIgnored(foreign));

    CHECK(isIgnored(orderFor(COMMAND_CANCEL, yard, TEST_PLANT)));
    Command place = orderFor(COMMAND_PLACE, yard, TEST_PLANT);
    place.targetPosition = testPosition(9, 3);
    CHECK(isIgnored(place));
    place.targetPosition = testPosition(FIELD_EDGE + 3, 3);
    CHECK(isIgnored(place));
    CHECK(isIgnored(orderFor(COMMAND_SELL, yard, 0)) == false);
    CHECK(isIgnored(orderFor(COMMAND_SELL, otherYard, 0)));
    CHECK(isIgnored(orderFor(COMMAND_REPAIR, plant, 0)));
    Command rally = orderFor(COMMAND_RALLY, yard, 0);
    rally.targetPosition = testCellCentre(3, 20);
    CHECK(!isIgnored(rally));
    CHECK(isIgnored(orderFor(COMMAND_RALLY, plant, 0)));
    rally.targetPosition.x = -1;
    CHECK(isIgnored(rally));
    Command ability = orderFor(COMMAND_USE_ABILITY, yard, ABILITY_HARVEST);
    ability.targetPosition = testCellCentre(3, 3);
    CHECK(isIgnored(ability));
    CHECK(!isIgnored(orderFor(COMMAND_PRIMARY, yard, 0)));
    CHECK(isIgnored(orderFor(COMMAND_PRIMARY, plant, 0)));
    CHECK(isIgnored(orderFor(COMMAND_PRIMARY, otherYard, 0)));
    Command unknownType = orderFor(COMMAND_PRIMARY + 1, yard, 0);
    CHECK(isIgnored(unknownType));
}

/*
 * A primary factory is one per entity type and player: choosing another
 * barracks takes the mark from the first, a yard keeps its own mark, and a
 * destroyed primary factory leaves its kind without one.
 */
static void testPrimaryFactory(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    Handle first = worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 5), 0);
    Handle second = worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 9), 0);
    Handle foreign = worldSpawn(world, TEST_BARRACKS, 1, testPosition(24, 20), 0);
    give(world, orderFor(COMMAND_PRIMARY, base.yard, 0));
    give(world, orderFor(COMMAND_PRIMARY, first, 0));
    Command foreignOrder = orderFor(COMMAND_PRIMARY, foreign, 0);
    foreignOrder.player = 1;
    give(world, foreignOrder);
    CHECK(factoryOf(world, first)->primary && !factoryOf(world, second)->primary);
    give(world, orderFor(COMMAND_PRIMARY, second, 0));
    CHECK(!factoryOf(world, first)->primary && factoryOf(world, second)->primary);
    /* Other kinds and other players keep their own primary factories. */
    CHECK(factoryOf(world, base.yard)->primary && factoryOf(world, foreign)->primary);

    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    CHECK(snapshot != NULL);
    worldPublish(world, snapshot);
    uint32_t primaries = 0;
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        primaries += snapshot->factories[number].primary;
    }
    CHECK(primaries == 3);

    world->pendingDamage[handleIndex(second)] = 1000 * FIXED_ONE;
    tickTimes(world, 1);
    CHECK(worldEntity(world, second) == NULL && !factoryOf(world, first)->primary);
    free(snapshot);
    worldDestroy(world);
}

/* Returns the health of an entity in whole points. */
static int32_t healthOf(const World* world, Handle entity) {
    return fixedFloor(world->healths[handleIndex(entity)]);
}

/*
 * A tower that needs power fires at a dummy while its owner has enough
 * power, holds its fire while the player is short, and fires again once a
 * new plant brings the power back. The snapshot shows the stop.
 */
static void testPowerDependentBuildings(void) {
    GameDefinitions definitions = testEconomyDefinitions();
    definitions.entityTypes[TEST_TOWER].building.power = -10;
    definitions.entityTypes[TEST_TOWER].building.needsPower = true;
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    World* world = malloc(sizeof *world);
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    CHECK(world != NULL && snapshot != NULL);
    CHECK(worldCreate(world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 4));
    Handle plant = worldSpawn(world, TEST_PLANT, 0, testPosition(5, 5), 0);
    Handle tower = worldSpawn(world, TEST_TOWER, 0, testCellCentre(10, 10), 0);
    Handle target = worldSpawn(world, TEST_DUMMY, 1, testCellCentre(12, 10), 0);
    tickTimes(world, 10);
    int32_t afterPowered = healthOf(world, target);
    CHECK(afterPowered < 40);

    /* The plant is gone, so the tower uses 10 power of none made and stops. */
    world->pendingDamage[handleIndex(plant)] = 1000 * FIXED_ONE;
    tickTimes(world, 2);
    worldPublish(world, snapshot);
    int32_t atStop = healthOf(world, target);
    tickTimes(world, 30);
    CHECK(healthOf(world, target) == atStop);
    CHECK(world->weapons[handleIndex(tower)].lastShotTick < world->tick - 30);
    bool shownUnpowered = false;
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        const EntityView* view = &snapshot->entities[number];
        if (handleEquals(view->entity, tower)) {
            shownUnpowered = view->unpowered;
        }
        CHECK(!handleEquals(view->entity, target) || !view->unpowered);
    }
    CHECK(shownUnpowered);

    worldSpawn(world, TEST_PLANT, 0, testPosition(5, 5), 0);
    tickTimes(world, 10);
    CHECK(healthOf(world, target) < atStop);
    worldPublish(world, snapshot);
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        CHECK(!snapshot->entities[number].unpowered);
    }
    worldDestroy(world);
    free(world);
    free(snapshot);
}

/* Returns the first event of the kind in the last tick, or NULL. */
static const WorldEvent* findEvent(const World* world, WorldEventKind kind) {
    for (uint32_t number = 0; number < world->eventCount; number++) {
        if (world->events[number].kind == kind) {
            return &world->events[number];
        }
    }
    return NULL;
}

/*
 * Placing a building records that it is finished, and selling or killing
 * an entity records its removal, which tells a sale apart. Units that a
 * mission creates near one cell take different free cells, and a command
 * applied outside a tick passes the same checks as any other.
 */
static void testEventsAndDirectActions(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_PLANT));
    tickTimes(world, 10);
    Command place = orderFor(COMMAND_PLACE, base.yard, TEST_PLANT);
    place.targetPosition = testPosition(5, 9);
    give(world, place);
    const WorldEvent* finished = findEvent(world, WORLD_EVENT_BUILDING_FINISHED);
    CHECK(finished != NULL && finished->entityType == TEST_PLANT && finished->owner == 0);
    tickTimes(world, 1);
    CHECK(world->eventCount == 0);

    give(world, orderFor(COMMAND_SELL, base.plant, 0));
    const WorldEvent* sold = findEvent(world, WORLD_EVENT_REMOVED);
    CHECK(sold != NULL && sold->sold && handleEquals(sold->entity, base.plant));

    Handle first = worldSpawnNear(world, TEST_DUMMY, 1, 20, 20, 0);
    Handle second = worldSpawnNear(world, TEST_DUMMY, 1, 20, 20, 0);
    CHECK(!handleIsNone(first) && !handleIsNone(second));
    WorldPosition firstPlace = world->positions[handleIndex(first)];
    WorldPosition secondPlace = world->positions[handleIndex(second)];
    CHECK(firstPlace.x == testCellCentre(20, 20).x && firstPlace.y == testCellCentre(20, 20).y);
    CHECK(firstPlace.x != secondPlace.x || firstPlace.y != secondPlace.y);
    CHECK(handleIsNone(worldSpawnNear(world, TEST_PLANT, 1, 20, 20, 0)));
    /* Rock is no place for a unit, so the nearest open cell is taken instead. */
    Handle beside = worldSpawnNear(world, TEST_DUMMY, 1, 27, 3, 0);
    CHECK(fixedFloor(world->positions[handleIndex(beside)].x) != 27 ||
          fixedFloor(world->positions[handleIndex(beside)].y) != 3);

    Command move = orderFor(COMMAND_MOVE, first, 0);
    move.player = 1;
    move.targetPosition = testCellCentre(24, 24);
    CHECK(worldApplyCommand(world, &move));
    CHECK(world->movements[handleIndex(first)].goal.x == testCellCentre(24, 24).x);
    move.player = 0;
    CHECK(!worldApplyCommand(world, &move));

    world->pendingDamage[handleIndex(second)] = 1000 * FIXED_ONE;
    tickTimes(world, 1);
    const WorldEvent* killed = findEvent(world, WORLD_EVENT_REMOVED);
    CHECK(killed != NULL && !killed->sold && killed->entityType == TEST_DUMMY);
    CHECK(killed->owner == 1 && handleEquals(killed->entity, second));
    worldDestroy(world);
}

/* Ticks until an event of the kind happens, at most the limit, and returns it or NULL. */
static const WorldEvent* tickUntilEvent(World* world, WorldEventKind kind, uint32_t limit) {
    for (uint32_t tick = 0; tick < limit; tick++) {
        worldTick(world, NULL, 0);
        const WorldEvent* event = findEvent(world, kind);
        if (event != NULL) {
            return event;
        }
    }
    return NULL;
}

/*
 * A unit that leaves its factory, a building that waits to be placed and a
 * weapon that fires are reported as events for the audio.
 */
static void testEventsForSounds(void) {
    Base base;
    createBase(&base, true);
    World* world = &base.world;
    Handle barracks = worldSpawn(world, TEST_BARRACKS, 0, testPosition(14, 5), 0);
    give(world, orderFor(COMMAND_PRODUCE, barracks, TEST_DUMMY));
    const WorldEvent* produced = tickUntilEvent(world, WORLD_EVENT_UNIT_PRODUCED, 60);
    CHECK(produced != NULL && produced->entityType == TEST_DUMMY && produced->owner == 0);
    CHECK(worldEntity(world, produced->entity) != NULL);

    give(world, orderFor(COMMAND_PRODUCE, base.yard, TEST_PLANT));
    const WorldEvent* ready = tickUntilEvent(world, WORLD_EVENT_BUILDING_READY, 60);
    CHECK(ready != NULL && handleEquals(ready->entity, base.yard));

    Handle shooter = worldSpawn(world, TEST_SHOOTER, 0, testPosition(20, 20), 0);
    worldSpawn(world, TEST_DUMMY, 1, testPosition(22, 20), 0);
    const WorldEvent* shot = tickUntilEvent(world, WORLD_EVENT_SHOT, 60);
    CHECK(shot != NULL && handleEquals(shot->entity, shooter) && shot->entityType == TEST_SHOOTER);
    worldDestroy(world);
}

int main(void) {
    testEventsForSounds();
    testStagedCostAndRefund();
    testProductionWaitsForMoney();
    testQueueLimit();
    testTechTree();
    testPowerShortage();
    testPowerFollowsHealth();
    testUnitsLeaveForTheRallyPoint();
    testPlacementRules();
    testFreeUnit();
    testSellAndRepair();
    testCommandValidation();
    testPrimaryFactory();
    testPowerDependentBuildings();
    testEventsAndDirectActions();
    return EXIT_SUCCESS;
}

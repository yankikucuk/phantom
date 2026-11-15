/*
 * Tests flying units: they fly straight over terrain that the ground
 * cannot cross and over buildings, at their altitude above the ground,
 * keep apart only from other flying units, never block the placement of a
 * building, and are hit only by weapons that reach the air.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

enum {
    FIELD_EDGE = 16,
    /* The terrain class that the foot class cannot enter. */
    CLIFF = 1,
    /* The flying movement class. */
    AIR = 1,
    /* A flying unit with the shooter's weapon, which reaches the ground alone. */
    FLYER = 4,
    /* A unit on the ground whose weapon reaches the air alone. */
    FLAK = 5,
};

static const Fixed ALTITUDE = 2 * FIXED_ONE;

/* The test definitions with a cliff, a flying class, a flying shooter and a flak gun. */
static GameDefinitions flightDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.terrainClasses[0].buildable = true;
    definitions.terrainClassCount = 2;
    strcpy(definitions.terrainClasses[CLIFF].name, "cliff");
    definitions.movementClassCount = 2;
    strcpy(definitions.movementClasses[AIR].name, "air");
    definitions.movementClasses[AIR].flying = true;
    definitions.movementClasses[AIR].altitude = ALTITUDE;
    definitions.entityTypeCount = 6;
    definitions.entityTypes[FLYER] = definitions.entityTypes[TEST_SHOOTER];
    strcpy(definitions.entityTypes[FLYER].name, "flyer");
    definitions.entityTypes[FLYER].movement.movementClass = AIR;
    definitions.entityTypes[FLAK] = definitions.entityTypes[TEST_SHOOTER];
    strcpy(definitions.entityTypes[FLAK].name, "flak");
    definitions.entityTypes[FLAK].weapon.hitsAir = true;
    definitions.entityTypes[FLAK].weapon.ignoresGround = true;
    return definitions;
}

/* Creates a field with a wall of cliffs across the column x = 8. */
static void createField(World* world) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    for (uint32_t y = 0; y < FIELD_EDGE; y++) {
        terrain[y * FIELD_EDGE + 8] = CLIFF;
    }
    GameDefinitions definitions = flightDefinitions();
    CHECK(worldCreate(world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 7));
}

static Command moveCommand(Handle entity, WorldPosition target) {
    Command command = {.tick = 1, .type = COMMAND_MOVE, .player = 0, .targetPosition = target};
    command.entityCount = 1;
    command.entities[0] = entity;
    return command;
}

static void tickFor(World* world, uint32_t ticks) {
    for (uint32_t tick = 0; tick < ticks; tick++) {
        worldTick(world, NULL, 0);
    }
}

/*
 * A flying unit crosses the wall of cliffs and a building on its way in a
 * straight line, while it flies at its altitude; a unit on the ground has
 * no way across.
 */
static void testFliesStraightOverEverything(void) {
    World world;
    createField(&world);
    worldSpawn(&world, TEST_TOWER, 1, testPosition(5, 3), 0);
    WorldPosition start = {FIXED_ONE * 2 + FIXED_ONE / 2, FIXED_ONE * 3 + FIXED_ONE / 2, 0};
    WorldPosition goal = {FIXED_ONE * 13 + FIXED_ONE / 2, start.y, 0};
    Handle flyer = worldSpawn(&world, FLYER, 0, start, 0);
    Command command = moveCommand(flyer, goal);
    worldTick(&world, &command, 1);
    CHECK(world.movements[handleIndex(flyer)].state == MOVEMENT_FOLLOWING);
    CHECK(world.positions[handleIndex(flyer)].z == ALTITUDE);
    /* Eleven cells at a tenth of a cell per tick take 110 ticks, and the flight never turns. */
    tickFor(&world, 112);
    WorldPosition arrived = world.positions[handleIndex(flyer)];
    CHECK(arrived.x == goal.x && arrived.y == goal.y && arrived.z == ALTITUDE);
    CHECK(world.movements[handleIndex(flyer)].state == MOVEMENT_IDLE);
    CHECK(world.facings[handleIndex(flyer)] == 0);
    worldDestroy(&world);
}

/*
 * Units on the ground and in the air at the same place leave each other
 * be, while two flying units part like two on the ground.
 */
static void testLayersKeepApartOnTheirOwn(void) {
    World world;
    createField(&world);
    WorldPosition place = testPosition(4, 4);
    Handle walker = worldSpawn(&world, TEST_DUMMY, 0, place, 0);
    Handle flyer = worldSpawn(&world, FLYER, 0, place, 0);
    tickFor(&world, 10);
    CHECK(world.positions[handleIndex(walker)].x == place.x);
    CHECK(world.positions[handleIndex(flyer)].x == place.x);
    Handle second = worldSpawn(&world, FLYER, 0, place, 0);
    tickFor(&world, 10);
    CHECK(world.positions[handleIndex(flyer)].x != world.positions[handleIndex(second)].x);
    CHECK(world.positions[handleIndex(walker)].x == place.x);
    worldDestroy(&world);
}

/* A unit in the air over a building site never keeps the building from being placed. */
static void testFlyersDoNotBlockPlacement(void) {
    World world;
    createField(&world);
    worldSpawn(&world, TEST_TOWER, 0, testPosition(3, 3), 0);
    WorldPosition site = {FIXED_ONE * 4 + FIXED_ONE / 2, FIXED_ONE * 3 + FIXED_ONE / 2, 0};
    Handle flyer = worldSpawn(&world, FLYER, 0, site, 0);
    world.definitions.rules.placementDistance = 2;
    CHECK(worldCanPlace(&world, 0, TEST_TOWER, site));
    worldEntity(&world, flyer)->dying = true;
    worldTick(&world, NULL, 0);
    worldSpawn(&world, TEST_DUMMY, 0, site, 0);
    CHECK(!worldCanPlace(&world, 0, TEST_TOWER, site));
    worldDestroy(&world);
}

/*
 * A weapon that reaches the ground alone ignores a flying enemy in range,
 * even when ordered to attack it, while a flak gun shoots it down and
 * leaves the units on the ground alone.
 */
static void testWeaponsReachTheirLayer(void) {
    World world;
    createField(&world);
    Handle shooter = worldSpawn(&world, TEST_SHOOTER, 0, testPosition(2, 2), 0);
    Handle flyer = worldSpawn(&world, FLYER, 1, testPosition(4, 2), ANGLE_HALF_TURN);
    Command attack = {.tick = 1, .type = COMMAND_ATTACK, .player = 0, .targetEntity = flyer};
    attack.entityCount = 1;
    attack.entities[0] = shooter;
    worldTick(&world, &attack, 1);
    CHECK(handleIsNone(world.weapons[handleIndex(shooter)].target));
    tickFor(&world, 30);
    CHECK(world.healths[handleIndex(flyer)] == 25 * FIXED_ONE);
    /* The flyer's own weapon reaches the ground, so it has worn the shooter down meanwhile. */
    CHECK(world.healths[handleIndex(shooter)] < 25 * FIXED_ONE);

    Handle flak = worldSpawn(&world, FLAK, 0, testPosition(3, 4), 0);
    Handle walker = worldSpawn(&world, TEST_DUMMY, 1, testPosition(4, 4), 0);
    for (uint32_t tick = 0; tick < 120 && worldEntity(&world, flyer) != NULL; tick++) {
        worldTick(&world, NULL, 0);
    }
    CHECK(worldEntity(&world, flyer) == NULL);
    CHECK(worldEntity(&world, flak) != NULL);
    CHECK(world.healths[handleIndex(walker)] == 40 * FIXED_ONE);
    worldDestroy(&world);
}

int main(void) {
    testFliesStraightOverEverything();
    testLayersKeepApartOnTheirOwn();
    testFlyersDoNotBlockPlacement();
    testWeaponsReachTheirLayer();
    return EXIT_SUCCESS;
}

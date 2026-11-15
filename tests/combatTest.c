/*
 * Tests combat on an open field: picking a target in range, the weapon
 * cooldown, damage, deferred removal of the dead, shots of one tick that
 * all land, an ordered attack that follows its target, a building that
 * fires, and a turret that aims while the hull keeps its facing.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

enum {
    FIELD_EDGE = 16,
};

static void createField(World* world) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    GameDefinitions definitions = testDefinitions();
    CHECK(worldCreate(world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 7));
}

static Fixed healthOf(const World* world, Handle entity) {
    CHECK(worldEntity(world, entity) != NULL);
    return world->healths[handleIndex(entity)];
}

static void tickUntil(World* world, uint32_t tick) {
    while (world->tick < tick) {
        worldTick(world, NULL, 0);
    }
}

/*
 * Two idle shooters two cells apart pick each other as targets. The one in
 * slot 1 looks for targets on tick 7 and the one in slot 0 on tick 8, so
 * the first fires on ticks 7, 12 and 17 and the second on ticks 8 and 13.
 */
static void testIdleUnitsFight(void) {
    World world;
    createField(&world);
    Handle first = worldSpawn(&world, TEST_SHOOTER, 0, testPosition(2, 2), 0);
    Handle second = worldSpawn(&world, TEST_SHOOTER, 1, testPosition(4, 2), ANGLE_HALF_TURN);
    tickUntil(&world, 6);
    CHECK(healthOf(&world, first) == 25 * FIXED_ONE && healthOf(&world, second) == 25 * FIXED_ONE);
    tickUntil(&world, 7);
    CHECK(healthOf(&world, first) == 15 * FIXED_ONE);
    tickUntil(&world, 8);
    CHECK(healthOf(&world, second) == 15 * FIXED_ONE);
    tickUntil(&world, 16);
    CHECK(healthOf(&world, first) == 5 * FIXED_ONE && healthOf(&world, second) == 5 * FIXED_ONE);

    /* The first shooter dies on tick 17 and is gone once that tick has ended. */
    tickUntil(&world, 17);
    CHECK(worldEntity(&world, first) == NULL);
    CHECK(healthOf(&world, second) == 5 * FIXED_ONE);
    CHECK(handleIsNone(world.weapons[handleIndex(second)].target) == false);
    tickUntil(&world, 18);
    CHECK(handleIsNone(world.weapons[handleIndex(second)].target));
    worldDestroy(&world);
}

static Command attackCommand(uint8_t player, Handle attacker, Handle target) {
    Command command = {.tick = 1, .type = COMMAND_ATTACK, .player = player};
    command.targetEntity = target;
    command.entityCount = 1;
    command.entities[0] = attacker;
    return command;
}

/* Two ordered attacks that fire on the same ticks kill both units on the same tick. */
static void testShotsOfOneTickAllLand(void) {
    World world;
    createField(&world);
    Handle first = worldSpawn(&world, TEST_SHOOTER, 0, testPosition(2, 2), 0);
    Handle second = worldSpawn(&world, TEST_SHOOTER, 1, testPosition(4, 2), ANGLE_HALF_TURN);
    Command commands[2] = {attackCommand(0, first, second), attackCommand(1, second, first)};
    worldTick(&world, commands, 2);
    CHECK(healthOf(&world, first) == 15 * FIXED_ONE && healthOf(&world, second) == 15 * FIXED_ONE);
    tickUntil(&world, 10);
    CHECK(healthOf(&world, first) == 5 * FIXED_ONE && healthOf(&world, second) == 5 * FIXED_ONE);
    tickUntil(&world, 11);
    CHECK(worldEntity(&world, first) == NULL && worldEntity(&world, second) == NULL);
    worldDestroy(&world);
}

/* An ordered attack on a distant unit walks into range, stops and fires. */
static void testOrderedAttackFollowsTarget(void) {
    World world;
    createField(&world);
    Handle shooter = worldSpawn(&world, TEST_SHOOTER, 0, testPosition(1, 8), 0);
    Handle dummy = worldSpawn(&world, TEST_DUMMY, 1, testPosition(12, 8), 0);
    Command command = attackCommand(0, shooter, dummy);
    worldTick(&world, &command, 1);
    while (worldEntity(&world, dummy) != NULL && world.tick < 600) {
        worldTick(&world, NULL, 0);
    }
    CHECK(worldEntity(&world, dummy) == NULL);
    /* The shooter stopped once the dummy's outline was within its range of three cells. */
    Fixed shooterX = world.positions[handleIndex(shooter)].x;
    CHECK(shooterX > fixedFromInt(8) && shooterX < fixedFromInt(9) + FIXED_ONE / 2);
    CHECK(world.movements[handleIndex(shooter)].state == MOVEMENT_IDLE);
    worldDestroy(&world);
}

/* A building with a weapon defends itself, and its cell opens again when it dies. */
static void testBuildingFires(void) {
    World world;
    createField(&world);
    Handle tower = worldSpawn(
        &world, TEST_TOWER, 0,
        (WorldPosition){FIXED_ONE * 5 + FIXED_ONE / 2, FIXED_ONE * 5 + FIXED_ONE / 2, 0}, 0);
    CHECK(gridCost(&world.grid, 0, gridCell(&world.grid, 5, 5)) == 0);
    Handle dummy = worldSpawn(&world, TEST_DUMMY, 1, testPosition(7, 5), 0);
    tickUntil(&world, 60);
    CHECK(worldEntity(&world, dummy) == NULL);
    CHECK(healthOf(&world, tower) == 100 * FIXED_ONE);

    world.healths[handleIndex(tower)] = 0;
    worldEntity(&world, tower)->dying = true;
    worldTick(&world, NULL, 0);
    CHECK(worldEntity(&world, tower) == NULL);
    CHECK(gridCost(&world.grid, 0, gridCell(&world.grid, 5, 5)) == FIXED_ONE);
    worldDestroy(&world);
}

/*
 * A tank that faces north turns only its turret toward a target to the
 * east, fires once the turret points at it, and turns the turret back over
 * the hull when the target is gone.
 */
static void testTurretAimsOnItsOwn(void) {
    World world;
    createField(&world);
    Handle tank = worldSpawn(&world, TEST_TANK, 0, testPosition(2, 2), ANGLE_QUARTER_TURN);
    Handle dummy = worldSpawn(&world, TEST_DUMMY, 1, testPosition(4, 2), 0);
    uint32_t index = handleIndex(tank);
    CHECK(world.turretFacings[index] == ANGLE_QUARTER_TURN);
    /* The tank finds the target on tick 8 and points within the tolerance on tick 15. */
    tickUntil(&world, 14);
    CHECK(healthOf(&world, dummy) == 40 * FIXED_ONE);
    tickUntil(&world, 20);
    CHECK(world.turretFacings[index] == 0);
    CHECK(world.facings[index] == ANGLE_QUARTER_TURN);
    CHECK(healthOf(&world, dummy) < 40 * FIXED_ONE);

    static WorldSnapshot snapshot;
    worldPublish(&world, &snapshot);
    CHECK(snapshot.entities[0].turretFacing == 0 &&
          snapshot.entities[0].facing == ANGLE_QUARTER_TURN);
    CHECK(snapshot.entities[1].turretFacing == snapshot.entities[1].facing);

    tickUntil(&world, 60);
    CHECK(worldEntity(&world, dummy) == NULL);
    CHECK(world.turretFacings[index] == ANGLE_QUARTER_TURN);
    worldDestroy(&world);
}

int main(void) {
    testIdleUnitsFight();
    testShotsOfOneTickAllLand();
    testOrderedAttackFollowsTarget();
    testBuildingFires();
    testTurretAimsOnItsOwn();
    return EXIT_SUCCESS;
}

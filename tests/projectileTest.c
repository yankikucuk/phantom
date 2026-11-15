/*
 * Tests projectiles in the simulation. A tower's shell does no damage until
 * it lands, and then the target's full damage; a shell aimed at a unit
 * that drives away misses, while a homing one follows it and hits. A
 * splash damages every enemy near the landing, the nearer one more, and
 * spares the shooter's own side unless friendly fire is on. A ballistic
 * shell flies higher in the middle of its way than at its ends, and a
 * world saved while a shell is in flight goes on exactly alike.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdlib.h>
#include <string.h>

enum {
    MAP_EDGE = 24,
    TICK_LIMIT = 200,
};

static const Fixed SPEED = FIXED_ONE / 5;

/* The test definitions, with a tower that fires one slow shell and then waits long. */
static GameDefinitions shellDefinitions(bool homing, Fixed splash, bool friendlyFire, uint8_t arc) {
    GameDefinitions definitions = testDefinitions();
    WeaponDefinition* weapon = &definitions.entityTypes[TEST_TOWER].weapon;
    weapon->range = 6 * FIXED_ONE;
    weapon->cooldownTicks = 10000;
    weapon->projectile = (ProjectileDefinition){.used = true,
                                                .arc = arc,
                                                .homing = homing,
                                                .friendlyFire = friendlyFire,
                                                .speed = SPEED,
                                                .splashRadius = splash};
    return definitions;
}

static void createWorld(World* world, const GameDefinitions* definitions) {
    static uint8_t terrain[MAP_EDGE * MAP_EDGE];
    CHECK(worldCreate(world, definitions, MAP_EDGE, MAP_EDGE, terrain, 2, 5));
}

static WorldPosition at(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}

static Fixed healthOf(const World* world, Handle entity) {
    return world->healths[handleIndex(entity)];
}

/* Runs ticks until the tower has fired its shell, and returns how many ran. */
static uint32_t waitForShot(World* world) {
    for (uint32_t tick = 0; tick < TICK_LIMIT; tick++) {
        worldTick(world, NULL, 0);
        if (world->projectileCount > 0) {
            return tick;
        }
    }
    CHECK(!"the tower never fired");
    return 0;
}

static void waitForLanding(World* world) {
    for (uint32_t tick = 0; tick < TICK_LIMIT && world->projectileCount > 0; tick++) {
        worldTick(world, NULL, 0);
    }
    CHECK(world->projectileCount == 0);
}

static void testDamageOnArrival(void) {
    static World world;
    GameDefinitions definitions = shellDefinitions(false, 0, false, PROJECTILE_STRAIGHT);
    createWorld(&world, &definitions);
    worldSpawn(&world, TEST_TOWER, 0, at(2, 2), 0);
    Handle target = worldSpawn(&world, TEST_DUMMY, 1, at(6, 2), 0);
    Fixed full = healthOf(&world, target);
    waitForShot(&world);
    worldTick(&world, NULL, 0);
    CHECK(healthOf(&world, target) == full && world.projectileCount == 1);
    waitForLanding(&world);
    CHECK(healthOf(&world, target) == full - definitions.entityTypes[TEST_TOWER].weapon.damage);
    worldDestroy(&world);
}

/* A shell flies to where its target stood; a homing one follows its target. */
static void testMovingTarget(bool homing) {
    static World world;
    GameDefinitions definitions = shellDefinitions(homing, 0, false, PROJECTILE_STRAIGHT);
    createWorld(&world, &definitions);
    worldSpawn(&world, TEST_TOWER, 0, at(2, 2), 0);
    Handle target = worldSpawn(&world, TEST_DUMMY, 1, at(6, 2), 0);
    Fixed full = healthOf(&world, target);
    waitForShot(&world);
    Command flee = {.tick = world.tick + 1,
                    .type = COMMAND_MOVE,
                    .player = 1,
                    .targetPosition = at(6, 12),
                    .entityCount = 1};
    flee.entities[0] = target;
    worldTick(&world, &flee, 1);
    waitForLanding(&world);
    CHECK(homing ? healthOf(&world, target) < full : healthOf(&world, target) == full);
    worldDestroy(&world);
}

static void testSplash(bool friendlyFire) {
    static World world;
    GameDefinitions definitions =
        shellDefinitions(false, 2 * FIXED_ONE, friendlyFire, PROJECTILE_STRAIGHT);
    createWorld(&world, &definitions);
    worldSpawn(&world, TEST_TOWER, 0, at(2, 2), 0);
    Handle target = worldSpawn(&world, TEST_DUMMY, 1, at(7, 2), 0);
    Handle near = worldSpawn(&world, TEST_DUMMY, 1, at(8, 3), 0);
    Handle own = worldSpawn(&world, TEST_DUMMY, 0, at(7, 3), 0);
    Fixed full = healthOf(&world, target);
    waitForShot(&world);
    waitForLanding(&world);
    Fixed targetLoss = full - healthOf(&world, target);
    Fixed nearLoss = full - healthOf(&world, near);
    CHECK(targetLoss > 0 && nearLoss > 0 && nearLoss < targetLoss);
    CHECK(friendlyFire ? healthOf(&world, own) < full : healthOf(&world, own) == full);
    worldDestroy(&world);
}

static void testBallisticAndSaving(void) {
    static World world;
    static World restored;
    GameDefinitions definitions = shellDefinitions(false, 0, false, PROJECTILE_BALLISTIC);
    createWorld(&world, &definitions);
    worldSpawn(&world, TEST_TOWER, 0, at(2, 2), 0);
    worldSpawn(&world, TEST_DUMMY, 1, at(8, 2), 0);
    waitForShot(&world);
    Fixed first = world.projectiles[0].position.z;
    for (int tick = 0; tick < 12; tick++) {
        worldTick(&world, NULL, 0);
    }
    CHECK(world.projectileCount == 1 && world.projectiles[0].position.z > first + FIXED_ONE / 2);

    ByteWriter writer = {0};
    worldSave(&world, &writer);
    createWorld(&restored, &definitions);
    ByteReader reader = byteReaderOf(writer.bytes, writer.size);
    CHECK(worldRestore(&restored, WORLD_STATE_VERSION, &reader));
    byteWriterRelease(&writer);
    CHECK(restored.projectileCount == 1 && worldHash(&restored) == worldHash(&world));
    for (int tick = 0; tick < 40; tick++) {
        worldTick(&world, NULL, 0);
        worldTick(&restored, NULL, 0);
        CHECK(worldHash(&restored) == worldHash(&world));
    }
    CHECK(world.projectileCount == 0);
    worldDestroy(&world);
    worldDestroy(&restored);
}

int main(void) {
    testDamageOnArrival();
    testMovingTarget(false);
    testMovingTarget(true);
    testSplash(false);
    testSplash(true);
    testBallisticAndSaving();
    return EXIT_SUCCESS;
}

/*
 * Tests the sight system and the fog of war. Without the fog every player
 * sees everything. With it, a unit sees the cells within its sight range
 * and no farther; a cell once seen stays explored after the unit has gone;
 * an enemy out of sight is not seen and not shot at, while one in sight
 * is; a revealed area stays seen; and a world saved under the fog keeps
 * every player's view.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdlib.h>

enum {
    MAP_EDGE = 32,
    SIGHT_RANGE = 4,
};

static GameDefinitions sightDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    for (uint32_t type = 0; type < definitions.entityTypeCount; type++) {
        definitions.entityTypes[type].components |= COMPONENT_SIGHT;
        definitions.entityTypes[type].sight.range = SIGHT_RANGE * FIXED_ONE;
    }
    definitions.entityTypes[TEST_TOWER].weapon.range = 12 * FIXED_ONE;
    return definitions;
}

static void createWorld(World* world, const GameDefinitions* definitions) {
    static uint8_t terrain[MAP_EDGE * MAP_EDGE];
    CHECK(worldCreate(world, definitions, MAP_EDGE, MAP_EDGE, terrain, 2, 7));
}

static WorldPosition at(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}

static void run(World* world, uint32_t ticks) {
    for (uint32_t tick = 0; tick < ticks; tick++) {
        worldTick(world, NULL, 0);
    }
}

static void testWithoutFog(void) {
    static World world;
    GameDefinitions definitions = sightDefinitions();
    createWorld(&world, &definitions);
    Handle far = worldSpawn(&world, TEST_DUMMY, 1, at(30, 30), 0);
    CHECK(worldCellSeen(&world, 0, 30, 30) && worldEntitySeen(&world, 0, far));
    worldDestroy(&world);
}

static void testSeeingAndExploring(void) {
    static World world;
    GameDefinitions definitions = sightDefinitions();
    createWorld(&world, &definitions);
    Handle scout = worldSpawn(&world, TEST_DUMMY, 0, at(5, 5), 0);
    worldSetFogOfWar(&world, true);
    CHECK(worldCellSeen(&world, 0, 5, 5) && worldCellSeen(&world, 0, 5 + SIGHT_RANGE, 5));
    CHECK(!worldCellSeen(&world, 0, 5 + SIGHT_RANGE + 1, 5) && !worldCellSeen(&world, 0, 8, 8));
    CHECK(!worldCellSeen(&world, 1, 5, 5) && !worldCellExplored(&world, 1, 5, 5));
    uint32_t explored = world.exploredCounts[0];
    CHECK(explored > 0);

    Command move = {.tick = world.tick + 1,
                    .type = COMMAND_MOVE,
                    .targetPosition = at(25, 5),
                    .entityCount = 1};
    move.entities[0] = scout;
    worldTick(&world, &move, 1);
    run(&world, 400);
    CHECK(!worldCellSeen(&world, 0, 5, 5) && worldCellExplored(&world, 0, 5, 5));
    CHECK(worldCellSeen(&world, 0, 25, 5) && world.exploredCounts[0] > explored);

    worldReveal(&world, 1, 10, 20, 3, 3);
    CHECK(worldCellSeen(&world, 1, 11, 21) && worldCellExplored(&world, 1, 12, 22));
    CHECK(!worldCellSeen(&world, 0, 11, 21));
    run(&world, WORLD_SIGHT_INTERVAL * 2);
    CHECK(worldCellSeen(&world, 1, 11, 21));
    worldDestroy(&world);
}

/* A tower whose range reaches farther than its sight shoots only what its side sees. */
static void testUnseenEnemiesAreSafe(void) {
    static World world;
    GameDefinitions definitions = sightDefinitions();
    createWorld(&world, &definitions);
    worldSpawn(&world, TEST_TOWER, 0, at(5, 5), 0);
    Handle hidden = worldSpawn(&world, TEST_DUMMY, 1, at(14, 5), 0);
    worldSetFogOfWar(&world, true);
    Fixed full = world.healths[handleIndex(hidden)];
    CHECK(!worldEntitySeen(&world, 0, hidden));
    run(&world, 60);
    CHECK(world.healths[handleIndex(hidden)] == full);
    /* Once a unit of the tower's side stands near it, the tower sees it and fires. */
    worldSpawn(&world, TEST_DUMMY, 0, at(12, 5), 0);
    run(&world, 60);
    /* The tower's shots have damaged it, or destroyed it already. */
    CHECK(worldEntity(&world, hidden) == NULL || world.healths[handleIndex(hidden)] < full);
    worldDestroy(&world);
}

static void testSaving(void) {
    static World world;
    static World restored;
    GameDefinitions definitions = sightDefinitions();
    createWorld(&world, &definitions);
    worldSpawn(&world, TEST_DUMMY, 0, at(5, 5), 0);
    worldSpawn(&world, TEST_DUMMY, 1, at(25, 25), 0);
    worldSetFogOfWar(&world, true);
    worldReveal(&world, 0, 20, 2, 2, 2);
    run(&world, 12);
    ByteWriter writer = {0};
    worldSave(&world, &writer);
    createWorld(&restored, &definitions);
    ByteReader reader = byteReaderOf(writer.bytes, writer.size);
    CHECK(worldRestore(&restored, WORLD_STATE_VERSION, &reader));
    byteWriterRelease(&writer);
    CHECK(restored.fogOfWar && worldHash(&restored) == worldHash(&world));
    CHECK(worldCellSeen(&restored, 0, 21, 3) && !worldCellSeen(&restored, 0, 25, 25));
    static uint8_t first[MAP_EDGE * MAP_EDGE];
    static uint8_t second[MAP_EDGE * MAP_EDGE];
    for (uint8_t player = 0; player < 2; player++) {
        worldPublishVisibility(&world, player, first);
        worldPublishVisibility(&restored, player, second);
        for (uint32_t cell = 0; cell < MAP_EDGE * MAP_EDGE; cell++) {
            CHECK(first[cell] == second[cell]);
        }
    }
    worldDestroy(&world);
    worldDestroy(&restored);
}

int main(void) {
    testWithoutFog();
    testSeeingAndExploring();
    testUnseenEnemiesAreSafe();
    testSaving();
    return EXIT_SUCCESS;
}

/*
 * Tests the height of the ground and entities standing on it. The height
 * blends the four corners of a cell and holds at the map's edges beyond
 * it; a spawned entity takes the height of its place, a moving one follows
 * the ground as it drives up a slope, and a building stays where it was
 * placed. A class that climbs slowly takes longer up a slope and no
 * longer down it. On a flat map every height stays zero, so older replays
 * keep their hashes.
 */

#include "engine/terrain/terrainHeight.h"
#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdlib.h>

enum {
    MAP_EDGE = 16,
    CORNER_EDGE = MAP_EDGE + 1,
    TICK_LIMIT = 600,
};

static Fixed corners[CORNER_EDGE * CORNER_EDGE];

/* The ground rises by a quarter of a unit per cell eastward. */
static void makeSlope(void) {
    for (uint32_t row = 0; row < CORNER_EDGE; row++) {
        for (uint32_t column = 0; column < CORNER_EDGE; column++) {
            corners[row * CORNER_EDGE + column] = (Fixed)column * FIXED_ONE / 4;
        }
    }
}

static void testBlending(void) {
    Fixed square[4] = {0, 4 * FIXED_ONE, 8 * FIXED_ONE, 12 * FIXED_ONE};
    CHECK(terrainHeightAt(square, 1, 1, 0, 0) == 0);
    CHECK(terrainHeightAt(square, 1, 1, FIXED_ONE / 2, 0) == 2 * FIXED_ONE);
    CHECK(terrainHeightAt(square, 1, 1, 0, FIXED_ONE / 2) == 4 * FIXED_ONE);
    CHECK(terrainHeightAt(square, 1, 1, FIXED_ONE / 2, FIXED_ONE / 2) == 6 * FIXED_ONE);
    /* Beyond the edges the height of the nearest edge holds. */
    CHECK(terrainHeightAt(square, 1, 1, -5 * FIXED_ONE, -5 * FIXED_ONE) == 0);
    Fixed farCorner = terrainHeightAt(square, 1, 1, 9 * FIXED_ONE, 9 * FIXED_ONE);
    CHECK(farCorner > 11 * FIXED_ONE && farCorner <= 12 * FIXED_ONE);
}

static void createClimbingWorld(World* world, bool sloped, Fixed climb) {
    static uint8_t terrain[MAP_EDGE * MAP_EDGE];
    GameDefinitions definitions = testDefinitions();
    definitions.movementClasses[0].climb = climb;
    CHECK(worldCreate(world, &definitions, MAP_EDGE, MAP_EDGE, terrain, 1, 3));
    if (sloped) {
        makeSlope();
        worldSetHeights(world, corners);
    }
}

static void createWorld(World* world, bool sloped) {
    createClimbingWorld(world, sloped, 0);
}

/* Returns the ticks that a walker takes from one cell of row 8 to another, or the limit. */
static uint32_t ticksToWalk(Fixed climb, int32_t fromX, int32_t toX) {
    static World world;
    createClimbingWorld(&world, true, climb);
    Handle walker = worldSpawn(&world, TEST_DUMMY, 0, testPosition(fromX, 8), 0);
    Command move = {
        .tick = 1, .type = COMMAND_MOVE, .targetPosition = testPosition(toX, 8), .entityCount = 1};
    move.entities[0] = walker;
    worldTick(&world, &move, 1);
    uint32_t ticks = 0;
    while (world.movements[handleIndex(walker)].state != MOVEMENT_IDLE && ticks < TICK_LIMIT * 2) {
        worldTick(&world, NULL, 0);
        ticks++;
    }
    worldDestroy(&world);
    return ticks;
}

/*
 * With a climb of two, a slope that rises a quarter of a unit per cell
 * makes the way up take one and a half times as long, and the way down
 * takes as long as it does without climb.
 */
static void testClimbingSlows(void) {
    uint32_t upFree = ticksToWalk(0, 2, 12);
    uint32_t upSlowed = ticksToWalk(2 * FIXED_ONE, 2, 12);
    uint32_t downSlowed = ticksToWalk(2 * FIXED_ONE, 12, 2);
    uint32_t downFree = ticksToWalk(0, 12, 2);
    CHECK(upFree > 90 && upFree < 110);
    CHECK(upSlowed * 2 >= upFree * 3 - 6 && upSlowed * 2 <= upFree * 3 + 6);
    CHECK(downSlowed == downFree);
}

static void testStandingOnTheSlope(void) {
    static World world;
    createWorld(&world, true);
    WorldPosition start = testPosition(2, 8);
    Handle walker = worldSpawn(&world, TEST_DUMMY, 0, start, 0);
    Handle tower = worldSpawn(&world, TEST_TOWER, 0, testPosition(4, 3), 0);
    CHECK(world.positions[handleIndex(walker)].z == FIXED_ONE / 2);
    CHECK(world.positions[handleIndex(tower)].z == FIXED_ONE);
    Command move = {
        .tick = 1, .type = COMMAND_MOVE, .targetPosition = testPosition(12, 8), .entityCount = 1};
    move.entities[0] = walker;
    worldTick(&world, &move, 1);
    Fixed highest = 0;
    for (uint32_t tick = 0; tick < TICK_LIMIT; tick++) {
        worldTick(&world, NULL, 0);
        WorldPosition position = world.positions[handleIndex(walker)];
        CHECK(position.z == terrainHeightAt(corners, MAP_EDGE, MAP_EDGE, position.x, position.y));
        highest = position.z > highest ? position.z : highest;
    }
    CHECK(highest > 2 * FIXED_ONE);
    CHECK(world.positions[handleIndex(tower)].z == FIXED_ONE);
    worldDestroy(&world);
}

static void testFlatStaysZero(void) {
    static World world;
    createWorld(&world, false);
    Handle walker = worldSpawn(&world, TEST_DUMMY, 0, testPosition(2, 8), 0);
    Command move = {
        .tick = 1, .type = COMMAND_MOVE, .targetPosition = testPosition(12, 3), .entityCount = 1};
    move.entities[0] = walker;
    worldTick(&world, &move, 1);
    for (uint32_t tick = 0; tick < 200; tick++) {
        worldTick(&world, NULL, 0);
        CHECK(world.positions[handleIndex(walker)].z == 0);
    }
    worldDestroy(&world);
}

int main(void) {
    testBlending();
    testStandingOnTheSlope();
    testClimbingSlows();
    testFlatStaysZero();
    return EXIT_SUCCESS;
}

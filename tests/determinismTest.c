/*
 * Runs the same simulation twice from the same seed with the same scripted
 * commands and requires the state hash to match on every tick. A third
 * run with another seed must differ, which shows that the hash really
 * depends on the state.
 */

#include "check.h"
#include "simulation/world.h"

#include <stdint.h>

enum {
    TICK_COUNT = 3000,
    ENTITY_COUNT = 50,
    /* The entity number that stands for a stale handle in the script. */
    STALE_ENTITY = ENTITY_COUNT,
};

static const uint32_t TICKS_PER_SECOND = 30;

/* A command of the script, given on a particular tick. */
typedef struct ScriptedCommand {
    uint32_t tick;
    uint32_t entityNumber;
    int32_t targetX;
    int32_t targetY;
} ScriptedCommand;

/*
 * The script includes targets outside the world, which must be clamped,
 * and commands with a stale handle, which must be ignored.
 */
static const ScriptedCommand SCRIPT[] = {
    {10, 0, 5, 5},      {10, 1, 60, 60},           {120, 2, -20, 30},
    {300, 3, 200, 10},  {450, STALE_ENTITY, 0, 0}, {500, STALE_ENTITY, 63, 1},
    {900, 7, 32, 32},   {1500, 0, 10, 50},         {2200, 9, 1, 1},
    {2900, 12, 40, 40},
};

typedef struct Run {
    World world;
    Handle entities[ENTITY_COUNT];
} Run;

static void startRun(Run* run, uint64_t seed) {
    CHECK(worldCreate(&run->world, seed, TICKS_PER_SECOND));
    for (uint32_t number = 0; number < ENTITY_COUNT; number++) {
        Fixed offset = fixedFromInt((int32_t)number);
        run->entities[number] = worldSpawn(&run->world, (WorldPosition){offset, offset, 0});
    }
}

/*
 * Returns the handle that the script means. A stale handle is made by
 * giving the first entity's slot a generation it does not have.
 */
static Handle scriptedHandle(const Run* run, uint32_t entityNumber) {
    if (entityNumber == STALE_ENTITY) {
        Handle live = run->entities[0];
        return handleMake(handleIndex(live), handleGeneration(live) + 1);
    }
    return run->entities[entityNumber];
}

/* Gathers the scripted commands of the current tick. */
static uint32_t commandsForTick(const Run* run, MoveCommand* commands) {
    uint32_t count = 0;
    for (size_t index = 0; index < sizeof SCRIPT / sizeof SCRIPT[0]; index++) {
        if (SCRIPT[index].tick == run->world.tick) {
            commands[count++] = (MoveCommand){
                scriptedHandle(run, SCRIPT[index].entityNumber),
                {fixedFromInt(SCRIPT[index].targetX), fixedFromInt(SCRIPT[index].targetY), 0},
            };
        }
    }
    return count;
}

static void stepRun(Run* run) {
    MoveCommand commands[sizeof SCRIPT / sizeof SCRIPT[0]];
    uint32_t count = commandsForTick(run, commands);
    worldTick(&run->world, commands, count);
}

/* A command with a stale handle must leave the world exactly as it was. */
static void testStaleCommandIsIgnored(void) {
    Run withCommand;
    Run without;
    startRun(&withCommand, 99);
    startRun(&without, 99);
    MoveCommand stale = {scriptedHandle(&withCommand, STALE_ENTITY), {0, 0, 0}};
    worldTick(&withCommand.world, &stale, 1);
    worldTick(&without.world, NULL, 0);
    CHECK(worldHash(&withCommand.world) == worldHash(&without.world));
    worldDestroy(&withCommand.world);
    worldDestroy(&without.world);
}

static void testRunsAreIdentical(void) {
    Run first;
    Run second;
    Run otherSeed;
    startRun(&first, 12345);
    startRun(&second, 12345);
    startRun(&otherSeed, 54321);

    int mismatches = 0;
    int otherSeedMatches = 0;
    uint64_t startHash = worldHash(&first.world);
    for (uint32_t tick = 0; tick < TICK_COUNT; tick++) {
        stepRun(&first);
        stepRun(&second);
        stepRun(&otherSeed);
        mismatches += worldHash(&first.world) != worldHash(&second.world);
        otherSeedMatches += worldHash(&first.world) == worldHash(&otherSeed.world);
    }
    CHECK(mismatches == 0);
    CHECK(otherSeedMatches == 0);
    CHECK(worldHash(&first.world) != startHash);
    CHECK(first.world.tick == TICK_COUNT);

    worldDestroy(&first.world);
    worldDestroy(&second.world);
    worldDestroy(&otherSeed.world);
}

int main(void) {
    testStaleCommandIsIgnored();
    testRunsAreIdentical();
    return EXIT_SUCCESS;
}

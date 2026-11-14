/*
 * Runs the scripted game on the test map twice with the same seed and
 * requires the state hash to match on every tick, while the real systems
 * move, separate and fight. A run with another seed must differ, which
 * shows that the hash covers the state, and a command with a stale handle
 * must leave the world exactly as it was.
 */

#include "check.h"
#include "scriptedGame.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    TICK_COUNT = 3000,
};

static Match* startMatch(uint64_t seed) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = seed};
    bool started = matchStart(match, &settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started);
    return match;
}

static void finishMatch(Match* match) {
    matchEnd(match);
    free(match);
}

static void testStaleCommandIsIgnored(void) {
    Match* withCommand = startMatch(99);
    Match* without = startMatch(99);
    Handle live = scriptedUnit(withCommand, 1);
    Command stale = {.tick = 1, .type = COMMAND_MOVE, .player = 0, .entityCount = 1};
    stale.entities[0] = handleMake(handleIndex(live), handleGeneration(live) + 1);
    stale.targetPosition = (WorldPosition){fixedFromInt(5), fixedFromInt(5), 0};
    commandQueuePush(&withCommand->queue, &stale);
    matchStep(withCommand);
    matchStep(without);
    CHECK(worldHash(&withCommand->world) == worldHash(&without->world));
    finishMatch(withCommand);
    finishMatch(without);
}

static void testRunsAreIdentical(void) {
    Match* first = startMatch(12345);
    Match* second = startMatch(12345);
    Match* otherSeed = startMatch(54321);
    uint32_t sequences[3] = {0};
    int mismatches = 0;
    int otherSeedMatches = 0;
    uint64_t startHash = worldHash(&first->world);
    for (uint32_t tick = 0; tick < TICK_COUNT; tick++) {
        queueScriptedOrders(first, &sequences[0]);
        queueScriptedOrders(second, &sequences[1]);
        queueScriptedOrders(otherSeed, &sequences[2]);
        matchStep(first);
        matchStep(second);
        matchStep(otherSeed);
        mismatches += worldHash(&first->world) != worldHash(&second->world);
        otherSeedMatches += worldHash(&first->world) == worldHash(&otherSeed->world);
    }
    CHECK(mismatches == 0);
    CHECK(otherSeedMatches == 0);
    CHECK(worldHash(&first->world) != startHash);
    CHECK(first->world.tick == TICK_COUNT);
    finishMatch(first);
    finishMatch(second);
    finishMatch(otherSeed);
}

int main(void) {
    testStaleCommandIsIgnored();
    testRunsAreIdentical();
    return EXIT_SUCCESS;
}

/*
 * Records a scripted game on the test map into a replay, plays the replay
 * back and requires the same state hash on every tick. The game fights,
 * harvests, produces and places buildings, so the replay covers the
 * economy and production as well. A replay whose seed
 * was changed must be caught by its stored hashes, and a replay recorded
 * with other definitions must be refused.
 */

#include "check.h"
#include "scriptedGame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    TICK_COUNT = 900,
    /* The seed lies at this offset in the replay header. */
    SEED_OFFSET = 16,
    DEFINITIONS_HASH_OFFSET = 24,
};

static const char* const RECORDING = PHANTOM_TEST_OUTPUT "/scripted.phr";
static const char* const TAMPERED = PHANTOM_TEST_OUTPUT "/tampered.phr";

static uint64_t recordedHashes[TICK_COUNT + 1];

static Match* startMatch(const char* recordPath, const char* replayPath) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER,
        .mapName = "crossing",
        .seed = 2026,
        .recordPath = recordPath,
        .replayPath = replayPath,
    };
    bool started = matchStart(match, &settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started);
    return match;
}

static void recordGame(void) {
    Match* match = startMatch(RECORDING, NULL);
    uint32_t sequence = 0;
    uint32_t deaths = 0;
    for (uint32_t tick = 1; tick <= TICK_COUNT; tick++) {
        queueScriptedOrders(match, &sequence);
        matchStep(match);
        recordedHashes[tick] = worldHash(&match->world);
    }
    for (uint32_t number = 0; number < match->map.unitCount; number++) {
        deaths += worldEntity(&match->world, scriptedUnit(match, number)) == NULL;
    }
    /* The script makes the two sides fight, so some units must have died. */
    CHECK(deaths > 0);
    /* Both players placed their power plants, and the first player its barracks too. */
    CHECK(!handleIsNone(scriptedFactory(match, 0, "powerPlant")));
    CHECK(!handleIsNone(scriptedFactory(match, 0, "barracks")));
    CHECK(!handleIsNone(scriptedFactory(match, 1, "powerPlant")));
    CHECK(handleIsNone(scriptedFactory(match, 1, "barracks")));
    /* The harvesters have unloaded, so both stocks grew beyond what the buildings cost. */
    CHECK(match->world.players[0].stock[0] > 5000 - 300 - 400 - 200);
    CHECK(match->world.players[1].stock[0] > 5000 - 300);
    CHECK(matchEnd(match));
    free(match);
}

static void testPlaybackMatchesRecording(void) {
    Match* match = startMatch(NULL, RECORDING);
    while (!match->replayFinished) {
        matchStep(match);
        CHECK(match->world.tick <= TICK_COUNT);
        CHECK(worldHash(&match->world) == recordedHashes[match->world.tick]);
    }
    CHECK(match->world.tick == TICK_COUNT);
    /* There is one hash per second of play, plus the final hash of the end record. */
    CHECK(match->hashesChecked == TICK_COUNT / 30 + 1);
    CHECK(match->firstMismatchTick == 0);
    CHECK(!match->reader.broken);
    matchEnd(match);
    free(match);
}

/* Copies the recording with one byte changed. */
static void writeTamperedCopy(size_t offset) {
    FILE* source = fopen(RECORDING, "rb");
    CHECK(source != NULL);
    static uint8_t bytes[1 << 20];
    size_t size = fread(bytes, 1, sizeof bytes, source);
    fclose(source);
    CHECK(size > offset && size < sizeof bytes);
    bytes[offset] ^= 1;
    FILE* target = fopen(TAMPERED, "wb");
    CHECK(target != NULL);
    CHECK(fwrite(bytes, 1, size, target) == size);
    fclose(target);
}

static void testChangedSeedIsDetected(void) {
    writeTamperedCopy(SEED_OFFSET);
    Match* match = startMatch(NULL, TAMPERED);
    while (!match->replayFinished) {
        matchStep(match);
    }
    CHECK(match->firstMismatchTick == 30);
    matchEnd(match);
    free(match);
}

static void testOtherDefinitionsAreRefused(void) {
    writeTamperedCopy(DEFINITIONS_HASH_OFFSET);
    Match* match = calloc(1, sizeof *match);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .replayPath = TAMPERED};
    CHECK(!matchStart(match, &settings));
    CHECK(strstr(match->error, "definitions") != NULL);
    free(match);
}

int main(void) {
    recordGame();
    testPlaybackMatchesRecording();
    testChangedSeedIsDetected();
    testOtherDefinitionsAreRefused();
    return EXIT_SUCCESS;
}

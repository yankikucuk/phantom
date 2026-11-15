/*
 * Saves whole games into .phs files through the match and continues them
 * with --load, as the program does. The scripted game on the test map is
 * saved with commands still waiting in the queue, and the test mission is
 * saved while its timers run and its raids march; every loaded game must give the same state
 * hash as the uninterrupted game on every tick, and the mission must end
 * on the same tick with the same outcome. A game saved with other
 * definitions, a damaged file, a loaded game that asks to be recorded and
 * a replay that asks to be saved must all be refused with a reason.
 */

#include "check.h"
#include "scriptedGame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SCRIPTED_TICKS = 1200,
    MISSION_TICKS = 4700,
    SAVE_COUNT = 4,
};

/* The scripted game is saved on these ticks, two of them with orders waiting in the queue. */
static const uint32_t SCRIPTED_SAVE_TICKS[SAVE_COUNT] = {4, 329, 339, 731};
static const uint32_t MISSION_SAVE_TICKS[SAVE_COUNT] = {1, 1349, 2300, 4300};

static uint64_t referenceHashes[MISSION_TICKS + 1];

static void savePath(char* path, size_t capacity, const char* kind, uint32_t tick) {
    snprintf(path, capacity, "%s/%s%u.phs", PHANTOM_TEST_OUTPUT, kind, tick);
}

static Match* startMatch(const MatchSettings* settings) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    bool started = matchStart(match, settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started);
    return match;
}

static void endMatch(Match* match) {
    CHECK(matchEnd(match));
    free(match);
}

static void saveMatch(Match* match, const char* path) {
    char error[MATCH_ERROR_CAPACITY];
    bool saved = matchSave(match, path, NULL, error, sizeof error);
    if (!saved) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(saved);
}

static Match* loadMatch(const char* path) {
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = path};
    return startMatch(&settings);
}

/*
 * Plays the script and saves on the chosen ticks after the orders of the
 * next tick are queued, so a save holds them, then loads every save and
 * plays it to the end.
 */
static void testScriptedGame(void) {
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 2026};
    Match* reference = startMatch(&settings);
    uint32_t sequence = 0;
    uint32_t saveNumber = 0;
    uint32_t savesWithOrders = 0;
    char path[1024];
    for (uint32_t tick = 1; tick <= SCRIPTED_TICKS; tick++) {
        queueScriptedOrders(reference, &sequence);
        if (saveNumber < SAVE_COUNT && SCRIPTED_SAVE_TICKS[saveNumber] == reference->world.tick) {
            savesWithOrders += reference->queue.count > 0;
            savePath(path, sizeof path, "scripted", reference->world.tick);
            saveMatch(reference, path);
            saveNumber++;
        }
        matchStep(reference);
        referenceHashes[tick] = worldHash(&reference->world);
    }
    CHECK(saveNumber == SAVE_COUNT && savesWithOrders >= 2);
    endMatch(reference);
    for (uint32_t save = 0; save < SAVE_COUNT; save++) {
        savePath(path, sizeof path, "scripted", SCRIPTED_SAVE_TICKS[save]);
        Match* loaded = loadMatch(path);
        CHECK(loaded->world.tick == SCRIPTED_SAVE_TICKS[save] && loaded->mission == NULL);
        uint32_t loadedSequence = 1000;
        bool followed = true;
        while (loaded->world.tick < SCRIPTED_TICKS && followed) {
            /* The orders of the saved tick wait in the loaded queue already. */
            if (loaded->world.tick != SCRIPTED_SAVE_TICKS[save]) {
                queueScriptedOrders(loaded, &loadedSequence);
            }
            matchStep(loaded);
            followed = worldHash(&loaded->world) == referenceHashes[loaded->world.tick];
        }
        CHECK(followed);
        endMatch(loaded);
    }
}

/*
 * Sends every blue unit away from the base on the fifth tick and again
 * after the reinforcements arrive, so the raids destroy the blue yard and
 * blue loses, as in missionRunTest.
 */
static void orderBlueAway(Match* match, uint32_t* sequence) {
    uint32_t tick = match->world.tick + 1;
    if (tick != 5 && tick != 1400) {
        return;
    }
    Command command = {
        .tick = tick,
        .sequence = (*sequence)++,
        .type = COMMAND_MOVE,
        .targetPosition = {fixedFromInt(10), fixedFromInt(21), 0},
    };
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record =
            worldEntity(&match->world, poolHandleAt(&match->world.entities, index));
        if (record != NULL && match->world.owners[index] == 0 &&
            (record->components & COMPONENT_MOVEMENT) &&
            !(record->components & COMPONENT_HARVESTER) &&
            command.entityCount < COMMAND_MAX_ENTITIES) {
            command.entities[command.entityCount++] = poolHandleAt(&match->world.entities, index);
        }
    }
    CHECK(commandQueuePush(&match->queue, &command));
}

static void testMission(void) {
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .missionName = "foothold", .seed = 2026};
    Match* reference = startMatch(&settings);
    uint32_t saveNumber = 0;
    uint32_t sequence = 0;
    char path[1024];
    while (!matchMissionOver(reference) && reference->world.tick < MISSION_TICKS) {
        if (saveNumber < SAVE_COUNT && MISSION_SAVE_TICKS[saveNumber] == reference->world.tick) {
            savePath(path, sizeof path, "mission", reference->world.tick);
            saveMatch(reference, path);
            saveNumber++;
        }
        orderBlueAway(reference, &sequence);
        matchStep(reference);
        referenceHashes[reference->world.tick] = worldHash(&reference->world);
    }
    uint32_t endTick = reference->world.tick;
    MissionStatus outcome = *matchMissionStatus(reference);
    CHECK(saveNumber == SAVE_COUNT && outcome.over);
    endMatch(reference);
    for (uint32_t save = 0; save < SAVE_COUNT; save++) {
        savePath(path, sizeof path, "mission", MISSION_SAVE_TICKS[save]);
        Match* loaded = loadMatch(path);
        CHECK(loaded->mission != NULL && !matchMissionOver(loaded));
        bool followed = true;
        uint32_t loadedSequence = 0;
        while (!matchMissionOver(loaded) && loaded->world.tick < MISSION_TICKS && followed) {
            orderBlueAway(loaded, &loadedSequence);
            matchStep(loaded);
            followed = worldHash(&loaded->world) == referenceHashes[loaded->world.tick];
        }
        CHECK(followed && loaded->world.tick == endTick);
        const MissionStatus* status = matchMissionStatus(loaded);
        CHECK(memcmp(status->outcomes, outcome.outcomes, sizeof outcome.outcomes) == 0);
        CHECK(strcmp(status->title, outcome.title) == 0);
        CHECK(status->objectiveCount == outcome.objectiveCount);
        endMatch(loaded);
    }
}

static void expectRefusal(const MatchSettings* settings, const char* reason) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    bool started = matchStart(match, settings);
    if (started || strstr(match->error, reason) == NULL) {
        fprintf(stderr, "expected \"%s\", got \"%s\"\n", reason, match->error);
    }
    CHECK(!started && strstr(match->error, reason) != NULL);
    free(match);
}

/* Writes a copy of a saved game whose header claims other definitions. */
static void writeForeignCopy(const char* original, const char* copy) {
    SaveFile file;
    char error[SAVE_ERROR_CAPACITY];
    CHECK(saveFileRead(original, &file, error, sizeof error));
    SaveHeader header = file.header;
    header.definitionsHash ^= 1;
    CHECK(saveFileWrite(copy, &header, file.sections, file.sectionCount, error, sizeof error));
    saveFileRelease(&file);
}

static void testRefusals(void) {
    char original[1024];
    char foreign[1024];
    savePath(original, sizeof original, "scripted", SCRIPTED_SAVE_TICKS[1]);
    savePath(foreign, sizeof foreign, "foreign", 0);
    writeForeignCopy(original, foreign);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = foreign};
    expectRefusal(&settings, "other game definitions");

    /* A short replay of a new game, which the refusals and the replay below read. */
    MatchSettings recording = {.gameFolder = PHANTOM_GAME_FOLDER,
                               .mapName = "crossing",
                               .seed = 1,
                               .recordPath = PHANTOM_TEST_OUTPUT "/short.phr"};
    Match* recorded = startMatch(&recording);
    matchStep(recorded);
    endMatch(recorded);

    settings.loadPath = original;
    settings.replayPath = PHANTOM_TEST_OUTPUT "/short.phr";
    expectRefusal(&settings, "brings its own start");
    settings.replayPath = NULL;

    FILE* damaged = fopen(foreign, "r+b");
    CHECK(damaged != NULL);
    fseek(damaged, 200, SEEK_SET);
    fputc(0x5a, damaged);
    fclose(damaged);
    settings = (MatchSettings){.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = foreign};
    expectRefusal(&settings, "damaged");

    MatchSettings replaying = {.gameFolder = PHANTOM_GAME_FOLDER,
                               .replayPath = PHANTOM_TEST_OUTPUT "/short.phr"};
    Match* replay = startMatch(&replaying);
    char error[MATCH_ERROR_CAPACITY];
    CHECK(!matchSave(replay, PHANTOM_TEST_OUTPUT "/replay.phs", NULL, error, sizeof error));
    CHECK(strstr(error, "replay cannot be saved") != NULL);
    endMatch(replay);
}

/*
 * A loaded game is recorded as a replay that starts from the saved game.
 * Played back, the replay restores that game, reproduces every stored hash
 * and ends where the recorded game ended, as the same game played on
 * without recording does.
 */
static void testRecordingLoadedGame(void) {
    enum { MORE_TICKS = 300 };
    char original[1024];
    savePath(original, sizeof original, "scripted", SCRIPTED_SAVE_TICKS[1]);
    MatchSettings recording = {.gameFolder = PHANTOM_GAME_FOLDER,
                               .loadPath = original,
                               .recordPath = PHANTOM_TEST_OUTPUT "/loaded.phr"};
    Match* recorded = startMatch(&recording);
    uint32_t startTick = recorded->world.tick;
    for (int tick = 0; tick < MORE_TICKS; tick++) {
        matchStep(recorded);
    }
    uint64_t recordedHash = worldHash(&recorded->world);
    endMatch(recorded);

    MatchSettings playing = {.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = original};
    Match* straight = startMatch(&playing);
    for (int tick = 0; tick < MORE_TICKS; tick++) {
        matchStep(straight);
    }
    CHECK(worldHash(&straight->world) == recordedHash);
    endMatch(straight);

    MatchSettings replaying = {.gameFolder = PHANTOM_GAME_FOLDER,
                               .replayPath = PHANTOM_TEST_OUTPUT "/loaded.phr"};
    Match* replay = startMatch(&replaying);
    CHECK(replay->loaded && replay->world.tick == startTick);
    for (int tick = 0; tick < MORE_TICKS + 10 && !replay->replayFinished; tick++) {
        matchStep(replay);
    }
    CHECK(replay->replayFinished && replay->hashesChecked > 1 && replay->firstMismatchTick == 0);
    CHECK(replay->world.tick == startTick + MORE_TICKS);
    CHECK(worldHash(&replay->world) == recordedHash);
    endMatch(replay);
}

/* Tells whether two craters are the same, field by field, as their padding may differ. */
static bool sameCrater(const Crater* first, const Crater* second) {
    return first->x == second->x && first->y == second->y && first->angle == second->angle &&
           first->shooterType == second->shooterType && first->seenBy == second->seenBy;
}

/* The craters of play go into a section of their own and come back with the game. */
static void testCratersAreKept(void) {
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 2026};
    Match* match = startMatch(&settings);
    int32_t tank = definitionsFindEntityType(&match->definitions, "tank");
    CHECK(tank >= 0);
    match->world.events[0] = (WorldEvent){.kind = WORLD_EVENT_IMPACT,
                                          .entityType = (uint16_t)tank,
                                          .position = {FIXED_ONE * 20, FIXED_ONE * 10, 0}};
    match->world.eventCount = 1;
    craterLogRecord(&match->craters, &match->world);
    CHECK(match->craters.count == 1);
    const char* path = PHANTOM_TEST_OUTPUT "/craters.phs";
    saveMatch(match, path);
    Match* loaded = loadMatch(path);
    CHECK(loaded->craters.count == 1);
    CHECK(sameCrater(craterLogAt(&loaded->craters, 0), craterLogAt(&match->craters, 0)));
    endMatch(loaded);
    endMatch(match);
}

int main(void) {
    testCratersAreKept();
    testScriptedGame();
    testMission();
    testRefusals();
    testRecordingLoadedGame();
    return EXIT_SUCCESS;
}

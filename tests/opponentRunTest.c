/*
 * Lets the standard opponent of the proving ground play through a match,
 * as the program does. Two opponents play each other on the test map for
 * five minutes: both must build their bases and train armies, units must
 * die, and no handler may fail. The game is played twice to the same hash
 * on every tick, it is recorded and the replay plays back without any
 * opponent, from the recorded commands alone, and games saved halfway
 * continue exactly like the original. A single opponent attacks a player
 * who does nothing once it is stronger, and wrong opponent settings are refused with a reason.
 */

#include "check.h"
#include "scriptedGame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    GAME_TICKS = 9000,
    /* A careful opponent waits until it is stronger, so the idle player is watched for ten minutes.
     */
    IDLE_TICKS = 18000,
    SAVE_COUNT = 2,
};

static const char* const RECORDING = PHANTOM_TEST_OUTPUT "/opponents.phr";
static const uint32_t SAVE_TICKS[SAVE_COUNT] = {2003, 6011};

static uint64_t referenceHashes[GAME_TICKS + 1];

/* What happened in a game, counted from the events of its ticks. */
typedef struct Story {
    uint32_t buildingsFinished[WORLD_MAX_PLAYERS];
    uint32_t removed[WORLD_MAX_PLAYERS];
} Story;

static MatchSettings twoOpponents(void) {
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER,
        .mapName = "crossing",
        .seed = 2026,
        .opponentCount = 2,
    };
    settings.opponents[0] = (MatchOpponent){0, "standard", OPPONENT_NORMAL};
    settings.opponents[1] = (MatchOpponent){1, "standard", OPPONENT_HARD};
    return settings;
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

static void readStory(const Match* match, Story* story) {
    const World* world = &match->world;
    for (uint32_t number = 0; number < world->eventCount; number++) {
        const WorldEvent* event = &world->events[number];
        if (event->kind == WORLD_EVENT_BUILDING_FINISHED) {
            story->buildingsFinished[event->owner]++;
        } else if (event->kind == WORLD_EVENT_REMOVED) {
            story->removed[event->owner]++;
        }
    }
}

static void checkNoFailures(const Match* match) {
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        if (opponentErrorCount(match->opponents[number]) > 0) {
            fprintf(stderr, "%s\n", opponentLastError(match->opponents[number]));
        }
        CHECK(opponentErrorCount(match->opponents[number]) == 0);
    }
}

/* Plays the reference game, records it and saves it on the chosen ticks. */
static void playReference(void) {
    MatchSettings settings = twoOpponents();
    settings.recordPath = RECORDING;
    Match* match = startMatch(&settings);
    CHECK(match->opponentCount == 2);
    Story story = {0};
    uint32_t saveNumber = 0;
    char path[1024];
    while (match->world.tick < GAME_TICKS) {
        if (saveNumber < SAVE_COUNT && SAVE_TICKS[saveNumber] == match->world.tick) {
            snprintf(path, sizeof path, "%s/opponents%u.phs", PHANTOM_TEST_OUTPUT,
                     SAVE_TICKS[saveNumber]);
            char error[MATCH_ERROR_CAPACITY];
            CHECK(matchSave(match, path, NULL, error, sizeof error));
            saveNumber++;
        }
        matchStep(match);
        referenceHashes[match->world.tick] = worldHash(&match->world);
        readStory(match, &story);
    }
    printf("buildings finished: blue %u, red %u; entities removed: blue %u, red %u\n",
           story.buildingsFinished[0], story.buildingsFinished[1], story.removed[0],
           story.removed[1]);
    CHECK(story.buildingsFinished[0] >= 4 && story.buildingsFinished[1] >= 4);
    CHECK(story.removed[0] + story.removed[1] >= 10);
    checkNoFailures(match);
    endMatch(match);
}

static void playAgain(void) {
    MatchSettings settings = twoOpponents();
    Match* match = startMatch(&settings);
    bool same = true;
    while (match->world.tick < GAME_TICKS && same) {
        matchStep(match);
        same = worldHash(&match->world) == referenceHashes[match->world.tick];
    }
    CHECK(same);
    endMatch(match);
}

/* The replay holds the opponents' commands, so it plays back with no opponent at all. */
static void playReplay(void) {
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .replayPath = RECORDING};
    Match* match = startMatch(&settings);
    CHECK(match->opponentCount == 0);
    while (!match->replayFinished) {
        matchStep(match);
    }
    CHECK(match->firstMismatchTick == 0 && match->hashesChecked >= GAME_TICKS / 30);
    CHECK(match->world.tick == GAME_TICKS);
    endMatch(match);
}

static void continueSaves(void) {
    for (uint32_t save = 0; save < SAVE_COUNT; save++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/opponents%u.phs", PHANTOM_TEST_OUTPUT, SAVE_TICKS[save]);
        MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = path};
        Match* match = startMatch(&settings);
        CHECK(match->opponentCount == 2 && match->world.tick == SAVE_TICKS[save]);
        bool same = true;
        while (match->world.tick < GAME_TICKS && same) {
            matchStep(match);
            same = worldHash(&match->world) == referenceHashes[match->world.tick];
        }
        if (!same) {
            fprintf(stderr, "the save of tick %u differs from tick %u\n", SAVE_TICKS[save],
                    match->world.tick);
        }
        CHECK(same);
        checkNoFailures(match);
        endMatch(match);
    }
}

/* Against a player who does nothing, the opponent's waves destroy blue units within ten minutes. */
static void attackIdlePlayer(void) {
    MatchSettings settings = twoOpponents();
    settings.opponentCount = 1;
    settings.opponents[0] = (MatchOpponent){1, "standard", OPPONENT_NORMAL};
    Match* match = startMatch(&settings);
    Story story = {0};
    while (match->world.tick < IDLE_TICKS) {
        matchStep(match);
        readStory(match, &story);
    }
    printf("against an idle player, blue lost %u entities\n", story.removed[0]);
    CHECK(story.removed[0] >= 5);
    checkNoFailures(match);
    endMatch(match);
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

static void testRefusals(void) {
    MatchSettings settings = twoOpponents();
    settings.opponents[1].player = 0;
    expectRefusal(&settings, "two opponents play the same player");
    settings = twoOpponents();
    settings.opponents[1].player = 5;
    expectRefusal(&settings, "a player that the map does not have");
    settings = twoOpponents();
    strcpy(settings.opponents[0].script, "../standard");
    expectRefusal(&settings, "letters and digits");
    settings = twoOpponents();
    strcpy(settings.opponents[0].script, "missing");
    expectRefusal(&settings, "cannot be read");
    settings = twoOpponents();
    settings.replayPath = RECORDING;
    expectRefusal(&settings, "brings its own opponents");
}

int main(void) {
    playReference();
    playAgain();
    playReplay();
    continueSaves();
    attackIdlePlayer();
    testRefusals();
    return EXIT_SUCCESS;
}

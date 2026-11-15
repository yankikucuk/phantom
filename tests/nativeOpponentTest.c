/*
 * Tests computer opponents written in C through the public interface of
 * include/phantom/opponent.h, in matches on the proving ground's crossing
 * map: the game's code gives a simple opponent that sends its units at the
 * enemy it sees nearest. The match runs its handlers at their moments, the
 * same game gives the same hash on every tick, a game saved halfway goes
 * on exactly like the original, the questions answer as the runtime sees
 * the world, refused arguments become the opponent's errors, an opponent
 * in C wins over a script of the same name, and scripts run only where
 * the game opens their part to mods.
 */

#include "check.h"
#include "phantom/game.h"
#include "phantom/opponent.h"
#include "strategy/match/match.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    GAME_TICKS = 1800,
    SAVE_TICK = 901,
    MAX_UNITS = 64,
};

static const char* const SAVED = PHANTOM_TEST_OUTPUT "/nativeOpponents.phs";

/* What the test's opponent keeps between its thoughts. */
typedef struct ChargerState {
    uint32_t starts;
    uint32_t thoughts;
    uint32_t lastTick;
    uint32_t orders;
} ChargerState;

static void chargerStart(PhantomOpponent* opponent, void* state) {
    ChargerState* charger = state;
    charger->starts++;
    CHECK(phantomOpponentTick(opponent) == 0);
}

/* Sends every own unit that is not a building at the nearest enemy it sees, or to the middle. */
static void chargerThink(PhantomOpponent* opponent, void* state) {
    ChargerState* charger = state;
    charger->thoughts++;
    uint32_t interval = phantomOpponentTicksPerSecond(opponent) / 2;
    CHECK(charger->lastTick == 0 || phantomOpponentTick(opponent) - charger->lastTick == interval);
    charger->lastTick = phantomOpponentTick(opponent);
    PhantomOpponentUnit mine[MAX_UNITS];
    size_t count = phantomOpponentMyUnits(opponent, mine, MAX_UNITS);
    uint32_t ids[MAX_UNITS];
    size_t idCount = 0;
    for (size_t number = 0; number < count && number < MAX_UNITS; number++) {
        CHECK(mine[number].owner == phantomOpponentPlayer(opponent));
        if (!mine[number].building) {
            ids[idCount++] = mine[number].id;
        }
    }
    PhantomOpponentUnit enemies[MAX_UNITS];
    size_t enemyCount = phantomOpponentEnemies(opponent, enemies, MAX_UNITS);
    if (enemyCount > 0) {
        phantomOpponentAttack(opponent, ids, idCount, enemies[0].id);
    } else {
        int width = 0;
        int height = 0;
        phantomOpponentMapSize(opponent, &width, &height);
        CHECK(phantomOpponentMove(opponent, ids, idCount,
                                  (int)phantomOpponentRandom(opponent, 0, width - 1), height / 2));
    }
    charger->orders++;
}

/*
 * The charger is spelled out as a macro, because C17 does not count a
 * const object as a constant in another static initializer.
 */
#define CHARGER                                                                                    \
    {.name = "charger",                                                                            \
     .stateSize = sizeof(ChargerState),                                                            \
     .onStart = chargerStart,                                                                      \
     .onThink = chargerThink}

/* An opponent of the name of the proving ground's script, which the C one must replace. */
static void standInThink(PhantomOpponent* opponent, void* state) {
    (void)opponent;
    (*(uint32_t*)state)++;
}

static const PhantomOpponentDefinition OPPONENTS[] = {
    CHARGER,
    {.name = "standard", .stateSize = sizeof(uint32_t), .onThink = standInThink},
};

static const GameCode CODE = {
    .name = "Opponent test",
    .version = "1.0.0",
    .opponents = OPPONENTS,
    .opponentCount = 2,
};

static MatchSettings twoChargers(void) {
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER,
        .code = &CODE,
        .mapName = "crossing",
        .seed = 2026,
        .opponentCount = 2,
    };
    settings.opponents[0] = (MatchOpponent){0, "charger", OPPONENT_NORMAL};
    settings.opponents[1] = (MatchOpponent){1, "charger", OPPONENT_HARD};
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

static void checkNoErrors(const Match* match) {
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        CHECK(opponentErrorCount(match->opponents[number]) == 0);
    }
}

/* Plays the game and returns the hash after its last tick, saving it once on the way. */
static uint64_t play(bool save) {
    MatchSettings settings = twoChargers();
    Match* match = startMatch(&settings);
    uint32_t removed = 0;
    for (uint32_t tick = 0; tick < GAME_TICKS; tick++) {
        if (save && match->world.tick == SAVE_TICK) {
            char error[256];
            CHECK(matchSave(match, SAVED, NULL, error, sizeof error));
        }
        matchStep(match);
        for (uint32_t number = 0; number < match->world.eventCount; number++) {
            removed += match->world.events[number].kind == WORLD_EVENT_REMOVED;
        }
    }
    CHECK(removed > 0);
    checkNoErrors(match);
    uint64_t hash = worldHash(&match->world);
    endMatch(match);
    return hash;
}

static void testGamesRepeat(void) {
    uint64_t first = play(true);
    uint64_t second = play(false);
    CHECK(first == second);

    MatchSettings loading = {.gameFolder = PHANTOM_GAME_FOLDER, .code = &CODE, .loadPath = SAVED};
    Match* loaded = startMatch(&loading);
    CHECK(loaded->opponentCount == 2);
    while (loaded->world.tick < GAME_TICKS) {
        matchStep(loaded);
    }
    CHECK(worldHash(&loaded->world) == first);
    checkNoErrors(loaded);
    endMatch(loaded);

    /* Another build of the game is another opponent, so the saved game is refused. */
    GameCode otherBuild = CODE;
    otherBuild.version = "1.0.1";
    loading.code = &otherBuild;
    Match* refused = calloc(1, sizeof *refused);
    CHECK(refused != NULL && !matchStart(refused, &loading));
    free(refused);
}

/* Lets the opponent of player 1 think once, through the match's own runtime. */
static PhantomOpponent* firstOpponent(Match* match) {
    return (PhantomOpponent*)match->opponents[0];
}

static void testQuestionsAndRefusals(void) {
    MatchSettings settings = twoChargers();
    Match* match = startMatch(&settings);
    matchStep(match);
    PhantomOpponent* opponent = firstOpponent(match);
    CHECK(phantomOpponentPlayer(opponent) == 1);
    CHECK(phantomOpponentDifficulty(opponent) == PHANTOM_NORMAL);
    PhantomTypeInfo info;
    CHECK(phantomOpponentTypeInfo(opponent, "barracks", &info));
    CHECK(info.building && info.factory && !info.moves && info.width > 0);
    CHECK(phantomOpponentTypeInfo(opponent, "rifleman", &info) && info.moves && info.armed);
    CHECK(phantomOpponentTypeCost(opponent, "rifleman", "ore") == 100);
    CHECK(phantomOpponentTypeProducedBy(opponent, "rifleman", "barracks"));
    CHECK(!phantomOpponentTypeProducedBy(opponent, "rifleman", "refinery"));
    CHECK(phantomOpponentTypeRequires(opponent, "tank", "barracks"));
    PhantomOpponentUnit units[MAX_UNITS];
    size_t count = phantomOpponentMyUnits(opponent, units, MAX_UNITS);
    CHECK(count > 0 && strcmp(units[0].type, "outpost") == 0 && units[0].building);
    PhantomOpponentUnit unit;
    CHECK(phantomOpponentUnit(opponent, units[1].id, &unit) && unit.id == units[1].id);
    int made = 0;
    int used = 0;
    phantomOpponentPower(opponent, &made, &used);
    CHECK(made >= 0 && used >= 0);
    CHECK(phantomOpponentRouteDistance(opponent, "rifleman", units[1].x, units[1].y, units[1].x,
                                       units[1].y) == 0);

    uint32_t before = opponentErrorCount(match->opponents[0]);
    CHECK(!phantomOpponentTypeInfo(opponent, "dragon", &info));
    CHECK(!phantomOpponentMove(opponent, &units[1].id, 1, -1, 0));
    CHECK(!phantomOpponentFindPlacement(opponent, "barracks", 4, 16, 99, &made, &used));
    CHECK(phantomOpponentResources(opponent, "gold") == 0);
    CHECK(phantomOpponentRouteDistance(opponent, "outpost", 0, 0, 1, 1) == -1);
    CHECK(opponentErrorCount(match->opponents[0]) == before + 5);
    CHECK(strstr(opponentLastError(match->opponents[0]), "phantomOpponentRouteDistance") != NULL);
    endMatch(match);
}

/* The proving ground has a script called standard, but the game's opponent of that name plays. */
static void testCodeWinsOverScripts(void) {
    MatchSettings settings = twoChargers();
    settings.opponents[1] = (MatchOpponent){1, "standard", OPPONENT_NORMAL};
    Match* match = startMatch(&settings);
    for (uint32_t tick = 0; tick < 60; tick++) {
        matchStep(match);
    }
    char error[256];
    ByteWriter saved = {0};
    CHECK(opponentSave(match->opponents[1], &saved, error, sizeof error));
    uint32_t thoughts = 0;
    memcpy(&thoughts, saved.bytes + saved.size - sizeof thoughts, sizeof thoughts);
    CHECK(thoughts == 4);
    byteWriterRelease(&saved);
    endMatch(match);
}

/* Tells whether a match of the settings starts, and ends it when it does. */
static bool starts(const MatchSettings* settings) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    bool started = matchStart(match, settings);
    if (started) {
        CHECK(matchEnd(match));
    }
    free(match);
    return started;
}

/*
 * The proving ground's script opponent and its scripted mission count as
 * mods, which run only where the game's code opens their part.
 */
static void testModdingPermissions(void) {
    GameCode closed = {.name = "Closed", .version = "1.0.0"};
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER,
        .code = &closed,
        .mapName = "crossing",
        .seed = 3,
        .opponentCount = 1,
    };
    settings.opponents[0] = (MatchOpponent){1, "standard", OPPONENT_NORMAL};
    CHECK(!starts(&settings));
    closed.modding = PHANTOM_MOD_MISSIONS;
    CHECK(!starts(&settings));
    closed.modding = PHANTOM_MOD_OPPONENTS;
    CHECK(starts(&settings));

    MatchSettings mission = {
        .gameFolder = PHANTOM_GAME_FOLDER, .code = &closed, .missionName = "foothold", .seed = 3};
    CHECK(!starts(&mission));
    closed.modding = PHANTOM_MOD_MISSIONS;
    CHECK(starts(&mission));
}

int main(void) {
    testModdingPermissions();
    testGamesRepeat();
    testQuestionsAndRefusals();
    testCodeWinsOverScripts();
    return EXIT_SUCCESS;
}

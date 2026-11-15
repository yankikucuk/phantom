/*
 * Tests the music that follows the battle without a sound card. The
 * measure must rise with attacks and fade by half over the half-life; a
 * fiercer level must start at once when the measure reaches it, a battle
 * that flares around the bounds must not make the music change back and
 * forth, and the music must fall back only after the measure has stayed
 * calm for the linger; levels play their pieces in turn. The observation
 * must count the local player's entities that lost health on consecutive
 * ticks and the combat it hears near its forces, and nothing else.
 */

#include "strategy/audio/battleMusic.h"
#include "check.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    TICKS_PER_SECOND = 30,
    LINGER_TICKS = 5 * TICKS_PER_SECOND,
};

static bool near(float value, float expected, float tolerance) {
    return fabsf(value - expected) <= tolerance;
}

/* Two levels, calm and battle: enter at 40 and leave below 15 for five seconds. */
static BattleMusic twoLevels(void) {
    BattleMusic music = {
        .levelCount = 2,
        .attackedPoints = 2.0F,
        .combatPoints = 1.0F,
        .nearCells = 10.0F,
        .keepPerTick = powf(0.5F, 1.0F / (8.0F * TICKS_PER_SECOND)),
    };
    music.levels[0] = (BattleLevel){.pieceCount = 2, .pieces = {0, 1}};
    music.levels[1] = (BattleLevel){.pieceCount = 1,
                                    .pieces = {2},
                                    .enter = 40.0F,
                                    .leave = 15.0F,
                                    .lingerTicks = LINGER_TICKS};
    return music;
}

static const BattleObservation QUIET = {0, 0};

/* The measure halves over the half-life of eight seconds. */
static void testFading(void) {
    BattleMusic music = twoLevels();
    BattleMood mood;
    battleMoodStart(&mood);
    CHECK(!battleMoodStep(&mood, &music, (BattleObservation){.attacked = 5, .combat = 10}));
    CHECK(near(mood.measure, 20.0F, 0.001F) && mood.level == 0);
    for (uint32_t tick = 0; tick < 8 * TICKS_PER_SECOND; tick++) {
        CHECK(!battleMoodStep(&mood, &music, QUIET));
    }
    CHECK(near(mood.measure, 10.0F, 0.01F));
}

/*
 * A battle starts the battle music on the tick that the measure reaches
 * its entry; the measure then flares and falls around the bounds without
 * a change; only five seconds of calm below the leave bring the calm back.
 */
static void testHysteresis(void) {
    BattleMusic music = twoLevels();
    BattleMood mood;
    battleMoodStart(&mood);
    uint32_t ticks = 0;
    bool changed = false;
    while (!changed) {
        changed = battleMoodStep(&mood, &music, (BattleObservation){.attacked = 1});
        ticks++;
    }
    CHECK(ticks == 21 && mood.level == 1 && mood.measure >= 40.0F);

    /* Flaring: the measure falls below the leave for less than the linger, then rises again. */
    for (uint32_t round = 0; round < 6; round++) {
        mood.measure = 14.0F;
        for (uint32_t tick = 0; tick + 1 < LINGER_TICKS; tick++) {
            CHECK(!battleMoodStep(&mood, &music, QUIET));
        }
        CHECK(!battleMoodStep(&mood, &music, (BattleObservation){.combat = 30}));
        CHECK(mood.level == 1 && mood.calmTicks == 0);
    }

    /* Between the bounds the music stays, however long. */
    mood.measure = 30.0F;
    for (uint32_t tick = 0; tick < 4 * LINGER_TICKS; tick++) {
        mood.measure = 30.0F;
        CHECK(!battleMoodStep(&mood, &music, QUIET) && mood.level == 1);
    }

    /* Below the leave for the whole linger, the calm returns on the last tick of it. */
    mood.measure = 14.0F;
    for (uint32_t tick = 0; tick + 1 < LINGER_TICKS; tick++) {
        CHECK(!battleMoodStep(&mood, &music, QUIET));
    }
    CHECK(battleMoodStep(&mood, &music, QUIET) && mood.level == 0);
    /* The calm level has no bound, so it stays without a battle. */
    for (uint32_t tick = 0; tick < 4 * LINGER_TICKS; tick++) {
        CHECK(!battleMoodStep(&mood, &music, QUIET));
    }
}

/* A burst reaches the fiercest of three levels at once, and lasting calm falls back to the calmest
 * at once. */
static void testThreeLevels(void) {
    BattleMusic music = twoLevels();
    music.levelCount = 3;
    music.levels[2] = (BattleLevel){.pieceCount = 1,
                                    .pieces = {3},
                                    .enter = 100.0F,
                                    .leave = 60.0F,
                                    .lingerTicks = LINGER_TICKS};
    BattleMood mood;
    battleMoodStart(&mood);
    CHECK(battleMoodStep(&mood, &music, (BattleObservation){.combat = 120}));
    CHECK(mood.level == 2 && battleMoodNextPiece(&mood, &music) == 3);
    mood.measure = 5.0F;
    for (uint32_t tick = 0; tick + 1 < LINGER_TICKS; tick++) {
        CHECK(!battleMoodStep(&mood, &music, QUIET));
    }
    CHECK(battleMoodStep(&mood, &music, QUIET) && mood.level == 0);

    /* Between the middle level's entry and the fiercest level's leave, the music falls one level.
     */
    CHECK(battleMoodStep(&mood, &music, (BattleObservation){.combat = 120}) && mood.level == 2);
    mood.measure = 59.0F;
    bool changed = false;
    for (uint32_t tick = 0; tick < LINGER_TICKS && !changed; tick++) {
        mood.measure = 59.0F;
        changed = battleMoodStep(&mood, &music, QUIET);
    }
    CHECK(changed && mood.level == 1);
}

/* The calm level plays its two pieces in turn; a game without levels never changes. */
static void testPiecesInTurn(void) {
    BattleMusic music = twoLevels();
    BattleMood mood;
    battleMoodStart(&mood);
    CHECK(battleMoodNextPiece(&mood, &music) == 0);
    CHECK(battleMoodNextPiece(&mood, &music) == 1);
    CHECK(battleMoodNextPiece(&mood, &music) == 0);
    BattleMusic none = {0};
    CHECK(!battleMoodStep(&mood, &none, (BattleObservation){.attacked = 1000}));
}

static WorldPosition at(int32_t x, int32_t y) {
    return (WorldPosition){x * 65536, y * 65536, 0};
}

static void addEntity(WorldSnapshot* snapshot, uint32_t index, uint8_t owner, int32_t x, int32_t y,
                      Fixed health) {
    EntityView* entity = &snapshot->entities[snapshot->entityCount++];
    memset(entity, 0, sizeof *entity);
    entity->entity = handleMake(index, 1);
    entity->owner = owner;
    entity->position = at(x, y);
    entity->health = health;
}

static void addEvent(WorldSnapshot* snapshot, WorldEventKind kind, uint8_t owner, int32_t x,
                     int32_t y, bool sold) {
    snapshot->events[snapshot->eventCount++] =
        (WorldEvent){.kind = (uint8_t)kind, .sold = sold, .owner = owner, .position = at(x, y)};
}

/*
 * The local player 0 owns entities at (10, 10) and (50, 50), the other
 * player one at (12, 10). Health that drops counts only between
 * consecutive ticks, and only for the local player; combat counts when it
 * is the player's own, or heard within ten cells of its forces.
 */
static void testObservation(void) {
    BattleWatch* watch = calloc(1, sizeof *watch);
    WorldSnapshot* snapshot = calloc(1, sizeof *snapshot);
    CHECK(watch != NULL && snapshot != NULL);
    snapshot->tick = 10;
    addEntity(snapshot, 0, 0, 10, 10, 100);
    addEntity(snapshot, 1, 0, 50, 50, 100);
    addEntity(snapshot, 2, 1, 12, 10, 100);
    BattleObservation first = battleObserve(watch, snapshot, NULL, 0, 10.0F);
    CHECK(first.attacked == 0 && first.combat == 0);

    snapshot->tick = 11;
    snapshot->entities[0].health = 90;
    snapshot->entities[1].health = 80;
    snapshot->entities[2].health = 50;
    addEvent(snapshot, WORLD_EVENT_SHOT, 1, 12, 10, false);
    addEvent(snapshot, WORLD_EVENT_IMPACT, 1, 10, 11, false);
    addEvent(snapshot, WORLD_EVENT_SHOT, 0, 50, 50, false);
    addEvent(snapshot, WORLD_EVENT_SHOT, 1, 30, 30, false);
    addEvent(snapshot, WORLD_EVENT_REMOVED, 1, 11, 10, true);
    addEvent(snapshot, WORLD_EVENT_REMOVED, 1, 11, 10, false);
    addEvent(snapshot, WORLD_EVENT_UNIT_PRODUCED, 1, 10, 10, false);
    BattleObservation second = battleObserve(watch, snapshot, NULL, 0, 10.0F);
    CHECK(second.attacked == 2);
    /* The shot and landing near, the player's own shot and the death; not the far shot, the sale or
     * the unit. */
    CHECK(second.combat == 4);

    /* Under the fog, what the player does not see is not heard, unless it is its own. */
    uint8_t* cells = calloc((size_t)64 * 64, 1);
    CHECK(cells != NULL);
    VisibilityView fog = {cells, 64, 64};
    BattleObservation unseen = battleObserve(watch, snapshot, &fog, 0, 10.0F);
    CHECK(unseen.combat == 1);
    free(cells);

    /* A gap in the ticks, as after loading a game, counts no lost health. */
    snapshot->tick = 20;
    snapshot->entities[0].health = 10;
    CHECK(battleObserve(watch, snapshot, NULL, 0, 10.0F).attacked == 0);
    free(snapshot);
    free(watch);
}

int main(void) {
    testFading();
    testHysteresis();
    testThreeLevels();
    testPiecesInTurn();
    testObservation();
    return EXIT_SUCCESS;
}

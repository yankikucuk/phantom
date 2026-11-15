/*
 * Puts 500 units on the test map, 250 for each side, sends both armies
 * across the map into each other and runs the battle. The test checks
 * that the world stays consistent while many units route, push and fight
 * at once, and it prints the average and the longest tick time, which is
 * the engine's performance figure for crowds.
 */

#include "check.h"
#include "strategy/match/match.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    UNITS_PER_SIDE = 250,
    TICK_COUNT = 900,
    /* The armies stand in blocks this many units wide. */
    BLOCK_WIDTH = 10,
};

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static uint16_t typeNamed(const Match* match, const char* name) {
    for (uint32_t index = 0; index < match->definitions.entityTypeCount; index++) {
        if (strcmp(match->definitions.entityTypes[index].name, name) == 0) {
            return (uint16_t)index;
        }
    }
    CHECK(false);
    return 0;
}

/* Spawns one side's army as a block of riflemen and scouts near its edge of the map. */
static void spawnArmy(Match* match, uint8_t player, Handle* army) {
    uint16_t rifleman = typeNamed(match, "rifleman");
    uint16_t scout = typeNamed(match, "scout");
    for (uint32_t number = 0; number < UNITS_PER_SIDE; number++) {
        int32_t column = (int32_t)(number % BLOCK_WIDTH);
        int32_t row = (int32_t)(number / BLOCK_WIDTH);
        int32_t x = player == 0 ? 2 + column : 45 - column;
        Fixed half = FIXED_ONE / 2;
        WorldPosition position = {fixedFromInt(x) + half, fixedFromInt(4 + row) + half, 0};
        uint16_t type = number % 4 == 0 ? scout : rifleman;
        army[number] = worldSpawn(&match->world, type, player, position, 0);
        CHECK(!handleIsNone(army[number]));
    }
}

/* Orders the army to the other side of the map, in commands of the largest size. */
static void sendArmy(Match* match, uint8_t player, const Handle* army, uint32_t* sequence) {
    for (uint32_t first = 0; first < UNITS_PER_SIDE; first += COMMAND_MAX_ENTITIES) {
        Command command = {
            .tick = match->world.tick + 1,
            .sequence = (*sequence)++,
            .type = COMMAND_MOVE,
            .player = player,
            .targetPosition = {fixedFromInt(player == 0 ? 40 : 8), fixedFromInt(16), 0},
        };
        uint32_t count = UNITS_PER_SIDE - first;
        command.entityCount =
            (uint16_t)(count < COMMAND_MAX_ENTITIES ? count : COMMAND_MAX_ENTITIES);
        for (uint16_t number = 0; number < command.entityCount; number++) {
            command.entities[number] = army[first + number];
        }
        CHECK(commandQueuePush(&match->queue, &command));
    }
}

static uint32_t livingUnits(const Match* match) {
    return match->world.entities.capacity - match->world.entities.freeCount;
}

int main(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 5};
    CHECK(matchStart(match, &settings));
    static Handle armies[2][UNITS_PER_SIDE];
    spawnArmy(match, 0, armies[0]);
    spawnArmy(match, 1, armies[1]);
    uint32_t startingUnits = livingUnits(match);
    uint32_t sequences[2] = {0};
    sendArmy(match, 0, armies[0], &sequences[0]);
    sendArmy(match, 1, armies[1], &sequences[1]);

    double total = 0.0;
    double longest = 0.0;
    for (uint32_t tick = 0; tick < TICK_COUNT; tick++) {
        double start = secondsNow();
        matchStep(match);
        double spent = secondsNow() - start;
        total += spent;
        longest = spent > longest ? spent : longest;
    }
    uint32_t endingUnits = livingUnits(match);
    printf("%u units at the start, %u after %d ticks\n", startingUnits, endingUnits, TICK_COUNT);
    printf("tick time: average %.3f ms, longest %.3f ms\n", total / TICK_COUNT * 1000.0,
           longest * 1000.0);
    CHECK(endingUnits < startingUnits);
    CHECK(match->world.routeRequestCount <= WORLD_MAX_ENTITIES);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

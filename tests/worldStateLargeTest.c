/*
 * Saves and restores a world whose route finding is busy over many ticks,
 * which the small test map never is. A generated map of 256 by 256 cells
 * holds 800 units; groups share flow fields toward distant goals, single
 * units queue routes, and a tower placed on the way makes the cluster map
 * rebuild and the fields start over. After every tick the world is saved,
 * restored into a second world and saved again, and both saves must be
 * equal. Worlds restored from saves taken while searches were half done
 * then play on and must match the original's hash on every tick.
 */

#include "check.h"
#include "engine/core/random.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    MAP_EDGE = 256,
    UNIT_COUNT = 800,
    GROUP_COUNT = 8,
    GROUP_SIZE = 32,
    SINGLES_PER_TICK = 32,
    /* The singles of ticks 2 to 18 use the 544 units after the groups. */
    LAST_SINGLE_TICK = 18,
    TOWER_TICK = 12,
    SECOND_ORDER_TICK = 150,
    TICK_COUNT = 260,
    MAX_KEPT = 8,
    GROUND = 0,
    ROCK = 1,
};

static uint8_t terrain[MAP_EDGE * MAP_EDGE];
static uint64_t originalHashes[TICK_COUNT + 1];

/* A save kept from a tick on which the route finding had work left. */
typedef struct KeptSave {
    uint32_t tick;
    ByteWriter bytes;
} KeptSave;

static KeptSave kept[MAX_KEPT];
static uint32_t keptCount;

static GameDefinitions largeDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.terrainClassCount = 2;
    strcpy(definitions.terrainClasses[ROCK].name, "rock");
    return definitions;
}

/* Scatters blocks of rock, which the test's movement class cannot enter. */
static void generateTerrain(void) {
    Random random;
    randomSeed(&random, 11, 1);
    for (uint32_t block = 0; block < 260; block++) {
        uint32_t left = randomBelow(&random, MAP_EDGE);
        uint32_t bottom = randomBelow(&random, MAP_EDGE);
        uint32_t width = 2 + randomBelow(&random, 10);
        uint32_t height = 2 + randomBelow(&random, 10);
        for (uint32_t y = bottom; y < bottom + height && y < MAP_EDGE; y++) {
            for (uint32_t x = left; x < left + width && x < MAP_EDGE; x++) {
                terrain[y * MAP_EDGE + x] = ROCK;
            }
        }
    }
}

static WorldPosition openPlace(const World* world, Random* random) {
    for (;;) {
        int32_t x = (int32_t)randomBelow(random, MAP_EDGE);
        int32_t y = (int32_t)randomBelow(random, MAP_EDGE);
        if (gridCost(&world->grid, 0, gridCell(&world->grid, x, y)) > 0) {
            return testPosition(x, y);
        }
    }
}

static void createWorld(World* world, bool withUnits) {
    GameDefinitions definitions = largeDefinitions();
    CHECK(worldCreate(world, &definitions, MAP_EDGE, MAP_EDGE, terrain, 2, 99));
    Random random;
    randomSeed(&random, 5, 2);
    for (uint32_t unit = 0; withUnits && unit < UNIT_COUNT; unit++) {
        WorldPosition place = openPlace(world, &random);
        CHECK(handleIndex(worldSpawn(world, TEST_DUMMY, 0, place, 0)) == unit);
    }
}

/* The groups stand in the first slots; each is sent across the map in one command. */
static uint32_t orderGroups(const World* world, Random* random, Command* commands) {
    for (uint32_t group = 0; group < GROUP_COUNT; group++) {
        commands[group] = (Command){
            .tick = world->tick + 1,
            .sequence = group,
            .type = COMMAND_MOVE,
            .targetPosition = openPlace(world, random),
            .entityCount = GROUP_SIZE,
        };
        for (uint32_t member = 0; member < GROUP_SIZE; member++) {
            commands[group].entities[member] =
                poolHandleAt(&world->entities, group * GROUP_SIZE + member);
        }
    }
    return GROUP_COUNT;
}

/* The other units are sent alone, a few each tick, so their requests queue. */
static uint32_t orderSingles(const World* world, Random* random, Command* commands) {
    uint32_t first = GROUP_COUNT * GROUP_SIZE + (world->tick - 1) * SINGLES_PER_TICK;
    for (uint32_t number = 0; number < SINGLES_PER_TICK; number++) {
        commands[number] = (Command){
            .tick = world->tick + 1,
            .sequence = GROUP_COUNT + number,
            .type = COMMAND_MOVE,
            .targetPosition = openPlace(world, random),
            .entityCount = 1,
        };
        commands[number].entities[0] = poolHandleAt(&world->entities, first + number);
    }
    return SINGLES_PER_TICK;
}

/* The orders of the coming tick depend only on its number, so a restored world gets the same. */
static void runTick(World* world) {
    uint32_t tick = world->tick + 1;
    Random random;
    randomSeed(&random, tick, 4);
    Command commands[WORLD_MAX_COMMANDS_PER_TICK];
    uint32_t count = 0;
    if (tick == 1 || tick == SECOND_ORDER_TICK) {
        count = orderGroups(world, &random, commands);
    } else if (tick <= LAST_SINGLE_TICK) {
        count = orderSingles(world, &random, commands);
    }
    worldTick(world, commands, count);
    if (tick == TOWER_TICK) {
        worldSpawn(world, TEST_TOWER, 1, testPosition(MAP_EDGE / 2, MAP_EDGE / 2), 0);
    }
}

static bool searchesHalfDone(const World* world) {
    bool fieldsBusy = false;
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        uint8_t state = world->flowFields.fields[slot].state;
        fieldsBusy |= state == FLOW_FIELD_COVERING || state == FLOW_FIELD_INTEGRATING;
    }
    PlannerPhase phase = world->planner.phase;
    return fieldsBusy || phase == PLANNER_COARSE || phase == PLANNER_DETAILED;
}

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static void runOriginal(void) {
    World* original = malloc(sizeof *original);
    World* copy = malloc(sizeof *copy);
    CHECK(original != NULL && copy != NULL);
    createWorld(original, true);
    createWorld(copy, false);
    uint32_t busyTicks = 0;
    double saveSeconds = 0.0;
    double restoreSeconds = 0.0;
    size_t largestSave = 0;
    for (uint32_t tick = 1; tick <= TICK_COUNT; tick++) {
        runTick(original);
        originalHashes[tick] = worldHash(original);
        double start = secondsNow();
        ByteWriter saved = {0};
        worldSave(original, &saved);
        double saving = secondsNow();
        ByteReader reader = byteReaderOf(saved.bytes, saved.size);
        CHECK(!saved.failed && worldRestore(copy, WORLD_STATE_VERSION, &reader));
        saveSeconds += saving - start;
        restoreSeconds += secondsNow() - saving;
        largestSave = saved.size > largestSave ? saved.size : largestSave;
        ByteWriter again = {0};
        worldSave(copy, &again);
        CHECK(again.size == saved.size && memcmp(again.bytes, saved.bytes, saved.size) == 0);
        byteWriterRelease(&again);
        bool busy = searchesHalfDone(original);
        busyTicks += busy;
        /* Every third busy tick is kept, so the kept saves spread over the work. */
        if (busy && busyTicks % 3 == 1 && keptCount < MAX_KEPT) {
            kept[keptCount++] = (KeptSave){tick, saved};
        } else {
            byteWriterRelease(&saved);
        }
    }
    printf("ticks with half-done searches: %u, saves kept: %u\n", busyTicks, keptCount);
    printf("save %.2f ms, restore %.2f ms on average, largest save %zu bytes\n",
           1000.0 * saveSeconds / TICK_COUNT, 1000.0 * restoreSeconds / TICK_COUNT, largestSave);
    CHECK(keptCount >= 4);
    worldDestroy(copy);
    worldDestroy(original);
    free(copy);
    free(original);
}

static void continueFromKept(void) {
    World* world = malloc(sizeof *world);
    CHECK(world != NULL);
    createWorld(world, false);
    for (uint32_t number = 0; number < keptCount; number++) {
        ByteReader reader = byteReaderOf(kept[number].bytes.bytes, kept[number].bytes.size);
        CHECK(worldRestore(world, WORLD_STATE_VERSION, &reader));
        bool followed = true;
        while (world->tick < TICK_COUNT && followed) {
            runTick(world);
            followed = worldHash(world) == originalHashes[world->tick];
        }
        if (!followed) {
            fprintf(stderr, "the save of tick %u differs from tick %u\n", kept[number].tick,
                    world->tick);
        }
        CHECK(followed);
        byteWriterRelease(&kept[number].bytes);
    }
    worldDestroy(world);
    free(world);
}

int main(void) {
    generateTerrain();
    runOriginal();
    continueFromKept();
    return EXIT_SUCCESS;
}

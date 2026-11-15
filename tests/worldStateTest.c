/*
 * Saves the simulation of the scripted game and restores it into a second
 * world. A reference run saves its world after every tick, restores the
 * bytes into the second world and requires that the restored world saves
 * the same bytes and has rebuilt the same cluster map. Worlds restored from
 * a dozen of those saves then play on to the end of the script and must
 * match the reference run's hash on every tick, which proves that nothing
 * a later tick reads was left out. Broken and truncated sections must be
 * refused without harm, and so must a section of another map. A world
 * saved before its first tick, with its starting units, must restore too.
 * worldStateLargeTest covers the searches that last over several ticks.
 */

#include "check.h"
#include "engine/core/random.h"
#include "scriptedGame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    TICK_COUNT = 1200,
    CONTINUED_SAVES = 12,
    DAMAGED_COPIES = 3000,
};

/* The worlds restored from these ticks play on to the end; they cover moves, fights and builds. */
static const uint32_t CONTINUED_TICKS[CONTINUED_SAVES] = {1,   6,   7,   41,  205, 321,
                                                          333, 422, 601, 721, 733, 950};

static uint64_t referenceHashes[TICK_COUNT + 1];
static ByteWriter continuedSaves[CONTINUED_SAVES];

/* How often the saves caught the route finding in the middle of its work. */
typedef struct Coverage {
    uint32_t queuedRequests;
    uint32_t plannerWorking;
    uint32_t fieldsComputing;
    uint32_t fieldsReady;
} Coverage;

static Match* startMatch(const char* mapName) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = mapName, .seed = 2026};
    bool started = matchStart(match, &settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started);
    return match;
}

static void endMatch(Match* match) {
    matchEnd(match);
    free(match);
}

static bool restoreBytes(World* world, const ByteWriter* saved) {
    ByteReader reader = byteReaderOf(saved->bytes, saved->size);
    return worldRestore(world, WORLD_STATE_VERSION, &reader);
}

static bool sameClusters(const ClusterMap* first, const ClusterMap* second) {
    size_t nodeCount = (size_t)first->count * CLUSTER_SLOTS;
    bool same = first->count == second->count;
    for (uint32_t layer = 0; same && layer < first->movementClassCount; layer++) {
        same = memcmp(first->layers[layer].nodes, second->layers[layer].nodes,
                      sizeof(ClusterNode) * nodeCount) == 0 &&
               memcmp(first->layers[layer].costs, second->layers[layer].costs,
                      sizeof(uint32_t) * nodeCount * CLUSTER_SLOTS) == 0;
    }
    return same;
}

static void countCoverage(const World* world, Coverage* coverage) {
    coverage->queuedRequests += world->routeRequestCount > 0;
    PlannerPhase phase = world->planner.phase;
    coverage->plannerWorking += phase == PLANNER_COARSE || phase == PLANNER_DETAILED;
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        uint8_t state = world->flowFields.fields[slot].state;
        coverage->fieldsComputing +=
            state == FLOW_FIELD_COVERING || state == FLOW_FIELD_INTEGRATING;
        coverage->fieldsReady += state == FLOW_FIELD_READY;
    }
}

/* Saves after every tick, restores each save into the copy and checks the round trip. */
static void runReference(void) {
    Match* reference = startMatch("crossing");
    Match* copy = startMatch("crossing");
    Coverage coverage = {0};
    uint32_t sequence = 0;
    uint32_t continued = 0;
    for (uint32_t tick = 1; tick <= TICK_COUNT; tick++) {
        queueScriptedOrders(reference, &sequence);
        matchStep(reference);
        referenceHashes[tick] = worldHash(&reference->world);
        ByteWriter saved = {0};
        worldSave(&reference->world, &saved);
        CHECK(!saved.failed);
        CHECK(restoreBytes(&copy->world, &saved));
        ByteWriter again = {0};
        worldSave(&copy->world, &again);
        CHECK(again.size == saved.size && memcmp(again.bytes, saved.bytes, saved.size) == 0);
        CHECK(worldHash(&copy->world) == referenceHashes[tick]);
        CHECK(sameClusters(&reference->world.clusters, &copy->world.clusters));
        countCoverage(&reference->world, &coverage);
        byteWriterRelease(&again);
        if (continued < CONTINUED_SAVES && CONTINUED_TICKS[continued] == tick) {
            continuedSaves[continued++] = saved;
        } else {
            byteWriterRelease(&saved);
        }
    }
    printf("saves with queued routes %u, planner working %u, fields computing %u, ready %u\n",
           coverage.queuedRequests, coverage.plannerWorking, coverage.fieldsComputing,
           coverage.fieldsReady);
    /* The route budget finishes every search of this small map within its tick, so
     * worldStateLargeTest covers the searches that a save catches half done. */
    CHECK(coverage.queuedRequests > 0 && coverage.fieldsReady > 0);
    endMatch(copy);
    endMatch(reference);
}

/* Each restored world plays on with the script and must follow the reference run exactly. */
static void continueFromSaves(void) {
    Match* match = startMatch("crossing");
    for (uint32_t save = 0; save < CONTINUED_SAVES; save++) {
        CHECK(restoreBytes(&match->world, &continuedSaves[save]));
        CHECK(match->world.tick == CONTINUED_TICKS[save]);
        /* The script's sequence numbers only order commands within a tick, so any start serves. */
        uint32_t sequence = 0;
        bool followed = true;
        while (match->world.tick < TICK_COUNT && followed) {
            queueScriptedOrders(match, &sequence);
            matchStep(match);
            followed = worldHash(&match->world) == referenceHashes[match->world.tick];
        }
        if (!followed) {
            fprintf(stderr, "the save of tick %u differs from tick %u\n", CONTINUED_TICKS[save],
                    match->world.tick);
        }
        CHECK(followed);
    }
    endMatch(match);
}

/*
 * Damaged copies of a save, with bytes changed at random places, must
 * either be refused or restore into a world that runs on without harm,
 * which the sanitizer build checks. Every truncated copy must be refused.
 */
static void refuseDamagedSaves(void) {
    Match* match = startMatch("crossing");
    const ByteWriter* original = &continuedSaves[CONTINUED_SAVES / 2];
    uint8_t* damaged = malloc(original->size);
    CHECK(damaged != NULL);
    Random random;
    randomSeed(&random, 7, 3);
    uint32_t refused = 0;
    for (uint32_t copy = 0; copy < DAMAGED_COPIES; copy++) {
        memcpy(damaged, original->bytes, original->size);
        for (uint32_t change = 0; change <= copy % 4; change++) {
            damaged[randomBelow(&random, (uint32_t)original->size)] = (uint8_t)randomNext(&random);
        }
        ByteReader reader = byteReaderOf(damaged, original->size);
        if (worldRestore(&match->world, WORLD_STATE_VERSION, &reader)) {
            for (uint32_t tick = 0; tick < 10; tick++) {
                matchStep(match);
            }
        } else {
            refused++;
        }
    }
    printf("damaged saves refused: %u of %u\n", refused, DAMAGED_COPIES);
    for (size_t size = 0; size < original->size; size += 1 + size / 64) {
        ByteReader reader = byteReaderOf(original->bytes, size);
        CHECK(!worldRestore(&match->world, WORLD_STATE_VERSION, &reader));
    }
    ByteReader unknown = byteReaderOf(original->bytes, original->size);
    CHECK(!worldRestore(&match->world, WORLD_STATE_VERSION + 1, &unknown));
    free(damaged);
    endMatch(match);
    Match* other = startMatch("skirmish");
    CHECK(!restoreBytes(&other->world, original));
    endMatch(other);
}

/* A world saved before its first tick has run must restore, units and all. */
static void restoreBeforeFirstTick(void) {
    Match* match = startMatch("crossing");
    Match* copy = startMatch("crossing");
    CHECK(match->world.tick == 0);
    ByteWriter saved = {0};
    worldSave(&match->world, &saved);
    CHECK(restoreBytes(&copy->world, &saved));
    CHECK(worldHash(&copy->world) == worldHash(&match->world));
    byteWriterRelease(&saved);
    endMatch(match);
    endMatch(copy);
}

int main(void) {
    restoreBeforeFirstTick();
    runReference();
    continueFromSaves();
    refuseDamagedSaves();
    for (uint32_t save = 0; save < CONTINUED_SAVES; save++) {
        byteWriterRelease(&continuedSaves[save]);
    }
    return EXIT_SUCCESS;
}

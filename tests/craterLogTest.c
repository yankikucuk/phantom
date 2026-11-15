/*
 * Tests the log of craters: the impacts of projectiles that leave a crater
 * enter it with the players who saw them land, others do not, the oldest
 * give way once it is full, and its bytes go round through a save and are
 * refused when damaged.
 */

#include "strategy/simulation/craterLog.h"
#include "check.h"
#include "economyDefinitions.h"
#include "strategy/simulation/systems.h"

#include <stdlib.h>
#include <string.h>

enum {
    EDGE = 32,
};

static void createWorld(World* world, bool fog) {
    static uint8_t terrain[EDGE * EDGE];
    GameDefinitions definitions = testEconomyDefinitions();
    strcpy(definitions.entityTypes[TEST_TANK].weapon.projectile.crater, "crater");
    /* The dummy sees three cells around it, so it can watch a shell land. */
    definitions.entityTypes[TEST_DUMMY].components |= COMPONENT_SIGHT;
    definitions.entityTypes[TEST_DUMMY].sight.range = 3 * FIXED_ONE;
    CHECK(worldCreate(world, &definitions, EDGE, EDGE, terrain, 2, 7));
    worldSetFogOfWar(world, fog);
}

/* Lets the world hold one impact of the shooter's projectile at the cell, as a tick leaves it. */
static void land(World* world, uint16_t shooter, int32_t x, int32_t y) {
    world->events[0] = (WorldEvent){
        .kind = WORLD_EVENT_IMPACT, .entityType = shooter, .position = testCellCentre(x, y)};
    world->eventCount = 1;
}

/* Tells whether two craters are the same, field by field, as their padding may differ. */
static bool sameCrater(const Crater* first, const Crater* second) {
    return first->x == second->x && first->y == second->y && first->angle == second->angle &&
           first->shooterType == second->shooterType && first->seenBy == second->seenBy;
}

static void testRecording(void) {
    static CraterLog log;
    log = (CraterLog){0};
    World world;
    createWorld(&world, false);
    land(&world, TEST_TANK, 5, 5);
    craterLogRecord(&log, &world);
    land(&world, TEST_SHOOTER, 6, 6);
    craterLogRecord(&log, &world);
    CHECK(log.count == 1);
    const Crater* crater = craterLogAt(&log, 0);
    CHECK(crater->shooterType == TEST_TANK && crater->seenBy == 3);
    CHECK(crater->x == testCellCentre(5, 5).x);
    worldDestroy(&world);

    /* Under the fog only the player whose unit sees the place saw it land. */
    createWorld(&world, true);
    worldSpawn(&world, TEST_DUMMY, 0, testCellCentre(5, 5), 0);
    worldTick(&world, NULL, 0);
    refreshSight(&world);
    land(&world, TEST_TANK, 5, 5);
    craterLogRecord(&log, &world);
    land(&world, TEST_TANK, 28, 28);
    craterLogRecord(&log, &world);
    CHECK(log.count == 3);
    CHECK(craterLogAt(&log, 1)->seenBy == 1 && craterLogAt(&log, 2)->seenBy == 0);
    worldDestroy(&world);
}

static void testCapacityAndSaving(void) {
    static CraterLog log;
    log = (CraterLog){0};
    World world;
    createWorld(&world, false);
    for (int32_t number = 0; number < CRATER_LOG_CAPACITY + 5; number++) {
        land(&world, TEST_TANK, number % EDGE, number / EDGE);
        craterLogRecord(&log, &world);
    }
    CHECK(log.count == CRATER_LOG_CAPACITY);
    CHECK(craterLogAt(&log, 0)->x == testCellCentre(5, 0).x);

    ByteWriter saved = {0};
    craterLogSave(&log, &saved);
    static CraterLog restored;
    ByteReader reader = byteReaderOf(saved.bytes, saved.size);
    CHECK(craterLogRestore(&restored, &world, &reader));
    CHECK(restored.count == log.count);
    for (uint32_t position = 0; position < log.count; position++) {
        CHECK(sameCrater(craterLogAt(&restored, position), craterLogAt(&log, position)));
    }
    reader = byteReaderOf(saved.bytes, saved.size - 1);
    CHECK(!craterLogRestore(&restored, &world, &reader) && restored.count == 0);
    /* The first crater's shooter, after the count and its place and turn, names no type. */
    saved.bytes[14] = 0xff;
    saved.bytes[15] = 0xff;
    reader = byteReaderOf(saved.bytes, saved.size);
    CHECK(!craterLogRestore(&restored, &world, &reader));
    byteWriterRelease(&saved);
    worldDestroy(&world);
}

int main(void) {
    testRecording();
    testCapacityAndSaving();
    return EXIT_SUCCESS;
}

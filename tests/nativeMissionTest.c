/*
 * Tests missions written in C through the public interface of
 * include/phantom/mission.h, on a small world of test definitions: the
 * handlers of every event, timers and intervals, watched areas, queries
 * and actions, refused arguments, which become the mission's errors, and
 * the round trip of the state block through the saved mission section.
 */

#include "check.h"
#include "economyDefinitions.h"
#include "phantom/mission.h"
#include "strategy/mission/mission.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    EDGE = 32,
};

/* The state of the test's mission, which the engine keeps and saves. */
typedef struct GuardState {
    int32_t starts;
    int32_t timers;
    int32_t intervals;
    int32_t entered;
    int32_t destroyed;
    uint32_t guards[2];
    uint32_t guardCount;
    int32_t lastEnteredX;
} GuardState;

static void guardStart(PhantomMission* mission, void* state) {
    GuardState* guard = state;
    guard->starts++;
    CHECK(phantomMissionSetTitle(mission, "Guard the gate"));
    CHECK(phantomMissionSetObjective(mission, "gate", "Reach the gate"));
    CHECK(phantomMissionStartTimer(mission, "wave", 2));
    CHECK(phantomMissionStartInterval(mission, "pulse", 1));
    CHECK(phantomMissionWatchArea(mission, "gate", 12, 5, 3, 3));
    guard->guardCount =
        (uint32_t)phantomMissionCreateUnits(mission, 1, "shooter", 8, 6, 2, 90, guard->guards, 2);
    CHECK(guard->guardCount == 2);
    CHECK(phantomMissionMove(mission, guard->guards, guard->guardCount, 13, 6));
}

static void guardTimer(PhantomMission* mission, void* state, const char* timer) {
    GuardState* guard = state;
    CHECK(strcmp(timer, "wave") == 0);
    guard->timers++;
    CHECK(phantomMissionShowMessage(mission, "A wave comes", -1));
}

static void guardInterval(PhantomMission* mission, void* state, const char* interval) {
    GuardState* guard = state;
    CHECK(strcmp(interval, "pulse") == 0);
    guard->intervals++;
    CHECK(phantomMissionTick(mission) % phantomMissionTicksPerSecond(mission) == 0);
}

static void guardEntered(PhantomMission* mission, void* state, const char* area,
                         const PhantomUnit* unit) {
    GuardState* guard = state;
    CHECK(strcmp(area, "gate") == 0);
    CHECK(strcmp(unit->type, "shooter") == 0 && unit->owner == 1 && !unit->building);
    guard->entered++;
    guard->lastEnteredX = unit->x;
    if (guard->entered == (int32_t)guard->guardCount) {
        CHECK(phantomMissionCompleteObjective(mission, "gate"));
    }
}

static void guardDestroyed(PhantomMission* mission, void* state, const PhantomUnit* unit) {
    GuardState* guard = state;
    (void)mission;
    CHECK(unit->building && unit->owner == 2);
    guard->destroyed++;
}

static const PhantomMissionDefinition GUARD = {
    .name = "guard",
    .stateSize = sizeof(GuardState),
    .onStart = guardStart,
    .onTimer = guardTimer,
    .onInterval = guardInterval,
    .onUnitDestroyed = guardDestroyed,
    .onUnitEntersArea = guardEntered,
};

typedef struct Stage {
    World world;
    Mission* mission;
} Stage;

/* Every cell is ground, with ore at (5, 20). */
static void createWorld(World* world) {
    static uint8_t terrain[EDGE * EDGE];
    static uint8_t resourceTypes[EDGE * EDGE];
    static uint16_t amounts[EDGE * EDGE];
    amounts[20 * EDGE + 5] = 300;
    GameDefinitions definitions = testEconomyDefinitions();
    CHECK(worldCreate(world, &definitions, EDGE, EDGE, terrain, 2, 77));
    CHECK(worldSetResources(world, resourceTypes, amounts));
}

static Stage* openStage(void) {
    Stage* stage = calloc(1, sizeof *stage);
    CHECK(stage != NULL);
    createWorld(&stage->world);
    worldSpawn(&stage->world, TEST_YARD, 0, testCellCentre(5, 5), 0);
    worldSpawn(&stage->world, TEST_YARD, 1, testCellCentre(25, 25), 0);
    char error[256];
    stage->mission = missionCreateNative(&stage->world, &GUARD, 9, error, sizeof error);
    CHECK(stage->mission != NULL);
    missionStart(stage->mission);
    return stage;
}

static void closeStage(Stage* stage) {
    missionDestroy(stage->mission);
    worldDestroy(&stage->world);
    free(stage);
}

static void step(Stage* stage, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        worldTick(&stage->world, NULL, 0);
        missionTick(stage->mission);
    }
}

/* Returns the state block that the runtime keeps for the mission. */
static const GuardState* stateOf(Stage* stage) {
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    static GuardState state;
    CHECK(saved.size >= sizeof state);
    memcpy(&state, saved.bytes + saved.size - sizeof state, sizeof state);
    missionFreeBytes(&saved);
    return &state;
}

static void testEventsReachTheHandlers(void) {
    Stage* stage = openStage();
    const MissionStatus* status = missionStatus(stage->mission);
    CHECK(strcmp(status->title, "Guard the gate") == 0);
    CHECK(status->objectiveCount == 1 && status->objectives[0].state == MISSION_OBJECTIVE_OPEN);
    step(stage, 3 * TEST_TICKS_PER_SECOND);
    const GuardState* state = stateOf(stage);
    CHECK(state->starts == 1);
    CHECK(state->timers == 1);
    CHECK(state->intervals == 3);
    CHECK(status->messageCount == 1 && strcmp(status->messages[0].text, "A wave comes") == 0);
    step(stage, 10 * TEST_TICKS_PER_SECOND);
    state = stateOf(stage);
    CHECK(state->entered == 2);
    CHECK(state->lastEnteredX >= 12 && state->lastEnteredX < 15);
    CHECK(status->objectives[0].state == MISSION_OBJECTIVE_DONE);
    CHECK(missionErrorCount(stage->mission) == 0);
    closeStage(stage);
}

/* The questions see the world as the Lua interface does, in the order of the slots. */
static void testQuestions(void) {
    Stage* stage = openStage();
    PhantomMission* mission = (PhantomMission*)stage->mission;
    PhantomUnit units[4];
    CHECK(phantomMissionBuildings(mission, 2, units, 4) == 1);
    CHECK(strcmp(units[0].type, "yard") == 0 && units[0].building && units[0].x == 25);
    CHECK(phantomMissionUnitsInArea(mission, 0, 0, EDGE, EDGE, 0, units, 1) == 2);
    CHECK(phantomMissionUnitsInArea(mission, 0, 0, EDGE, EDGE, 2, units, 4) == 0);
    PhantomUnit unit;
    CHECK(phantomMissionUnit(mission, units[0].id, &unit) && unit.id == units[0].id);
    CHECK(!phantomMissionUnit(mission, 12345, &unit));
    PhantomCell cell;
    CHECK(phantomMissionCell(mission, 5, 20, &cell));
    CHECK(strcmp(cell.terrain, "ground") == 0 && strcmp(cell.resource, "ore") == 0 &&
          cell.amount == 300);
    CHECK(phantomMissionCell(mission, 6, 20, &cell) && cell.resource == NULL);
    CHECK(phantomMissionResources(mission, 1, "ore") == stage->world.players[0].stock[0]);
    int64_t first = phantomMissionRandom(mission, 1, 6);
    CHECK(first >= 1 && first <= 6);
    CHECK(missionErrorCount(stage->mission) == 0);
    closeStage(stage);
}

/*
 * Buildings come as they do through world.createBuildings: next to the
 * yard with the rules, anywhere free without them, never on the ore, and a
 * name that is no building is refused as an error.
 */
static void testCreateBuilding(void) {
    Stage* stage = openStage();
    PhantomMission* mission = (PhantomMission*)stage->mission;
    PhantomBuildingOptions rules = {.checkRules = true};
    CHECK(phantomMissionCreateBuilding(mission, 1, "plant", 15, 15, rules) == 0);
    uint32_t near = phantomMissionCreateBuilding(mission, 1, "plant", 8, 4, rules);
    PhantomUnit unit;
    CHECK(near != 0 && phantomMissionUnit(mission, near, &unit) && unit.building);
    PhantomBuildingOptions rising = {.underConstruction = true};
    CHECK(phantomMissionCreateBuilding(mission, 2, "refinery", 15, 15, rising) != 0);
    CHECK(stage->world.eventCount == 1 &&
          stage->world.events[0].kind == WORLD_EVENT_BUILDING_FINISHED);
    CHECK(phantomMissionCreateBuilding(mission, 1, "plant", 4, 19, (PhantomBuildingOptions){0}) ==
          0);
    CHECK(missionErrorCount(stage->mission) == 0);
    CHECK(phantomMissionCreateBuilding(mission, 1, "shooter", 10, 10, rules) == 0);
    CHECK(missionErrorCount(stage->mission) == 1);
    closeStage(stage);
}

/* A refused call does nothing and becomes the mission's latest error; the handler goes on. */
static void testRefusalsBecomeErrors(void) {
    Stage* stage = openStage();
    PhantomMission* mission = (PhantomMission*)stage->mission;
    CHECK(!phantomMissionWin(mission, 9));
    CHECK(missionErrorCount(stage->mission) == 1);
    CHECK(strstr(missionLastError(stage->mission), "phantomMissionWin") != NULL);
    CHECK(!missionStatus(stage->mission)->over);
    CHECK(!phantomMissionStartTimer(mission, "", 3));
    CHECK(!phantomMissionStartInterval(mission, "never", 0));
    CHECK(!phantomMissionWatchMapArea(mission, "nowhere"));
    CHECK(!phantomMissionPlayVideo(mission, "../secret"));
    CHECK(!phantomMissionPlaySoundEverywhere(mission, "/etc/passwd"));
    CHECK(phantomMissionCreateUnits(mission, 1, "yard", 3, 3, 1, 0, NULL, 0) == 0);
    CHECK(missionErrorCount(stage->mission) == 7);
    CHECK(phantomMissionLose(mission, 2) && missionStatus(stage->mission)->over);
    closeStage(stage);
}

/* The state block and the runtime's timers survive a save, and a script's section is refused. */
static void testStateIsSaved(void) {
    Stage* stage = openStage();
    step(stage, 45);
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    Mission* restored = missionCreateNative(&stage->world, &GUARD, 9, error, sizeof error);
    CHECK(restored != NULL);
    CHECK(missionRestore(restored, saved.bytes, saved.size, error, sizeof error));
    missionDestroy(stage->mission);
    stage->mission = restored;
    const GuardState* state = stateOf(stage);
    CHECK(state->starts == 1 && state->intervals == 1 && state->guardCount == 2);
    step(stage, 20);
    CHECK(stateOf(stage)->timers == 1);

    Mission* scripted = missionCreate(&stage->world, "=test", "", 9, error, sizeof error);
    CHECK(scripted != NULL);
    CHECK(!missionRestore(scripted, saved.bytes, saved.size, error, sizeof error));
    MissionBytes scriptSaved;
    CHECK(missionSave(scripted, &scriptSaved, error, sizeof error));
    CHECK(
        !missionRestore(stage->mission, scriptSaved.bytes, scriptSaved.size, error, sizeof error));
    missionFreeBytes(&scriptSaved);
    missionDestroy(scripted);

    PhantomMissionDefinition larger = GUARD;
    larger.stateSize += 4;
    Mission* other = missionCreateNative(&stage->world, &larger, 9, error, sizeof error);
    CHECK(other != NULL);
    CHECK(!missionRestore(other, saved.bytes, saved.size, error, sizeof error));
    missionDestroy(other);
    missionFreeBytes(&saved);
    closeStage(stage);
}

int main(void) {
    testEventsReachTheHandlers();
    testQuestions();
    testCreateBuilding();
    testRefusalsBecomeErrors();
    testStateIsSaved();
    return EXIT_SUCCESS;
}

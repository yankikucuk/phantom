/*
 * Tests the mission runtime on a small world of test definitions: every
 * event, query and action of the Lua interface, the sandbox with its
 * forbidden libraries, its instruction budget per tick and its memory
 * cap, and the round trip of mission.state through the saved mission
 * section. The scripts check themselves with assert, so a failed check
 * shows up as a handler error.
 */

#include "strategy/mission/mission.h"
#include "check.h"
#include "economyDefinitions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    EDGE = 32,
    TICKS_PER_SECOND = TEST_TICKS_PER_SECOND,
};

typedef struct Stage {
    World world;
    Mission* mission;
} Stage;

/* Every cell is ground, except a block of rock at x 26 to 28 and y 2 to 4, and ore at (5, 20). */
static void createWorld(World* world) {
    static uint8_t terrain[EDGE * EDGE];
    static uint8_t resourceTypes[EDGE * EDGE];
    static uint16_t amounts[EDGE * EDGE];
    for (int32_t y = 2; y <= 4; y++) {
        for (int32_t x = 26; x <= 28; x++) {
            terrain[y * EDGE + x] = TEST_ROCK;
        }
    }
    amounts[20 * EDGE + 5] = 300;
    GameDefinitions definitions = testEconomyDefinitions();
    CHECK(worldCreate(world, &definitions, EDGE, EDGE, terrain, 2, 77));
    CHECK(worldSetResources(world, resourceTypes, amounts));
}

/* Creates a world with a yard for each player and the mission of the script, and starts it. */
static Stage* openStage(const char* script) {
    Stage* stage = calloc(1, sizeof *stage);
    CHECK(stage != NULL);
    createWorld(&stage->world);
    worldSpawn(&stage->world, TEST_YARD, 0, testCellCentre(5, 5), 0);
    worldSpawn(&stage->world, TEST_YARD, 1, testCellCentre(25, 25), 0);
    char error[512];
    stage->mission = missionCreate(&stage->world, "=test", script, 9, error, sizeof error);
    if (stage->mission == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(stage->mission != NULL);
    missionStart(stage->mission);
    return stage;
}

static void closeStage(Stage* stage) {
    missionDestroy(stage->mission);
    worldDestroy(&stage->world);
    free(stage);
}

/* Runs ticks of the world, each followed by the mission. */
static void step(Stage* stage, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        worldTick(&stage->world, NULL, 0);
        missionTick(stage->mission);
    }
}

/* Gives one command to the world on its next tick, followed by the mission. */
static void stepWith(Stage* stage, Command command) {
    command.tick = stage->world.tick + 1;
    worldTick(&stage->world, &command, 1);
    missionTick(stage->mission);
}

static void checkNoErrors(const Stage* stage) {
    if (missionErrorCount(stage->mission) > 0) {
        fprintf(stderr, "mission error: %s\n", missionLastError(stage->mission));
    }
    CHECK(missionErrorCount(stage->mission) == 0);
}

/* Returns the text of the objective with the key, or NULL. */
static const char* objectiveText(const Stage* stage, const char* key, uint8_t* state) {
    const MissionStatus* status = missionStatus(stage->mission);
    for (uint32_t number = 0; number < status->objectiveCount; number++) {
        if (strcmp(status->objectives[number].key, key) == 0) {
            *state = status->objectives[number].state;
            return status->objectives[number].text;
        }
    }
    return NULL;
}

static const char* const LIBRARY_SCRIPT =
    "assert(io == nil and os == nil and debug == nil and package == nil and require == nil)\n"
    "assert(dofile == nil and loadfile == nil and collectgarbage == nil)\n"
    "assert(math.random == nil and math.pi == nil and string.dump == nil)\n"
    "assert(not pcall(setmetatable, {}, { __gc = print }))\n"
    "assert(mission.ticksPerSecond == 30 and type(mission.state) == 'table')\n";

/* The forbidden libraries are gone, decimals fail and a broken script is refused. */
static void testSandbox(void) {
    Stage* stage = openStage(LIBRARY_SCRIPT);
    checkNoErrors(stage);
    closeStage(stage);

    World* world = malloc(sizeof *world);
    CHECK(world != NULL);
    createWorld(world);
    char error[512];
    CHECK(missionCreate(world, "=decimal", "local speed = 1.5", 1, error, sizeof error) == NULL);
    CHECK(strstr(error, "deterministic mode") != NULL);
    CHECK(missionCreate(world, "=broken", "function mission.onStart(", 1, error, sizeof error) ==
          NULL);
    worldDestroy(world);
    free(world);
}

static const char* const BUDGET_SCRIPT =
    "function mission.onStart()\n"
    "    mission.state.pulses = 0\n"
    "    mission.startInterval('pulse', 1)\n"
    "    mission.startTimer('spin', 2)\n"
    "    mission.startTimer('hoard', 3)\n"
    "end\n"
    "function mission.onTimer(name)\n"
    "    if name == 'spin' then while true do end end\n"
    "    local parts = {}\n"
    "    for i = 1, 100 do parts[i] = string.rep('x', 1000000) .. i end\n"
    "end\n"
    "function mission.onInterval(name)\n"
    "    mission.state.pulses = mission.state.pulses + 1\n"
    "end\n";

/*
 * A handler that never ends runs out of the tick's budget and one that
 * hoards memory runs into the cap, and each error stops only that handler:
 * the interval keeps firing on every second, because each tick brings a
 * fresh budget.
 */
static void testBudgetAndMemory(void) {
    Stage* stage = openStage(BUDGET_SCRIPT);
    step(stage, 2 * TICKS_PER_SECOND);
    CHECK(missionErrorCount(stage->mission) == 1);
    CHECK(strstr(missionLastError(stage->mission), "instruction budget") != NULL);
    step(stage, TICKS_PER_SECOND);
    CHECK(missionErrorCount(stage->mission) == 2);
    CHECK(strstr(missionLastError(stage->mission), "not enough memory") != NULL);
    step(stage, 2 * TICKS_PER_SECOND);
    CHECK(missionErrorCount(stage->mission) == 2);
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    missionFreeBytes(&saved);
    closeStage(stage);

    /* The same script on a fresh world reaches the same count of pulses. */
    Stage* again = openStage(BUDGET_SCRIPT);
    step(again, 5 * TICKS_PER_SECOND);
    CHECK(missionErrorCount(again->mission) == 2);
    closeStage(again);
}

static const char* const EVENT_SCRIPT =
    "local log = {}\n"
    "mission.state.log = log\n"
    "function mission.onStart()\n"
    "    log[#log + 1] = 'start ' .. mission.tick()\n"
    "    mission.startTimer('once', 1)\n"
    "    mission.startInterval('pulse', 2)\n"
    "    mission.watchArea('gate', 10, 10, 3, 3)\n"
    "end\n"
    "function mission.onTimer(name)\n"
    "    log[#log + 1] = name .. ' ' .. mission.tick()\n"
    "end\n"
    "function mission.onInterval(name)\n"
    "    log[#log + 1] = name .. ' ' .. mission.tick()\n"
    "    if mission.tick() >= 120 then mission.stopTimer('pulse') end\n"
    "end\n"
    "function mission.onUnitDestroyed(unit)\n"
    "    log[#log + 1] = 'gone ' .. unit.type .. ' ' .. unit.owner .. ' ' .. tostring(unit.sold)\n"
    "end\n"
    "function mission.onBuildingFinished(building)\n"
    "    log[#log + 1] = 'built ' .. building.type .. ' ' .. building.x .. ' ' .. building.y\n"
    "end\n"
    "function mission.onUnitEntersArea(area, unit)\n"
    "    log[#log + 1] = 'enter ' .. area .. ' ' .. unit.type .. ' ' .. unit.owner\n"
    "end\n";

/*
 * Checks the log that the event script keeps in mission.state. The saved
 * section holds the log's strings in the order of their keys, so every
 * expected entry, separated by a comma and a space, must follow the one
 * before it in the saved bytes.
 */
static void checkLog(Stage* stage, const char* expected) {
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    const char* cursor = (const char*)saved.bytes;
    const char* end = cursor + saved.size;
    const char* wanted = expected;
    while (*wanted != '\0') {
        const char* comma = strstr(wanted, ", ");
        size_t length = comma != NULL ? (size_t)(comma - wanted) : strlen(wanted);
        const char* found = NULL;
        for (const char* place = cursor; place + length <= end; place++) {
            if (memcmp(place, wanted, length) == 0) {
                found = place;
                break;
            }
        }
        if (found == NULL) {
            fprintf(stderr, "the log lacks \"%.*s\" in order\n", (int)length, wanted);
        }
        CHECK(found != NULL);
        cursor = found + length;
        wanted += length + (comma != NULL ? 2 : 0);
    }
    missionFreeBytes(&saved);
}

/*
 * The handlers see the start, a timer, an interval until it is stopped, a
 * finished building, a sale, a death and a unit that walks into an area
 * once, and again after it left.
 */
static void testEvents(void) {
    Stage* stage = openStage(EVENT_SCRIPT);
    World* world = &stage->world;
    Handle yard = poolHandleAt(&world->entities, 0);
    Command produce = {.type = COMMAND_PRODUCE, .parameter = TEST_PLANT, .entityCount = 1};
    produce.entities[0] = yard;
    stepWith(stage, produce);
    step(stage, 10);
    Command place = {.type = COMMAND_PLACE, .parameter = TEST_PLANT, .entityCount = 1};
    place.entities[0] = yard;
    place.targetPosition = testPosition(5, 9);
    stepWith(stage, place);

    Handle walker = worldSpawn(world, TEST_DUMMY, 1, testCellCentre(7, 11), 0);
    Command move = {.type = COMMAND_MOVE, .player = 1, .entityCount = 1};
    move.entities[0] = walker;
    move.targetPosition = testCellCentre(11, 11);
    stepWith(stage, move);
    step(stage, 60);
    move.targetPosition = testCellCentre(16, 11);
    stepWith(stage, move);
    step(stage, 60);
    move.targetPosition = testCellCentre(11, 11);
    stepWith(stage, move);
    step(stage, 60);

    Command sell = {.type = COMMAND_SELL, .entityCount = 1};
    sell.entities[0] = poolHandleAt(&world->entities, 2);
    stepWith(stage, sell);
    world->pendingDamage[handleIndex(walker)] = 1000 * FIXED_ONE;
    step(stage, 1);
    checkNoErrors(stage);
    checkLog(stage, "start 0, built plant 5 9, once 30, enter gate dummy 2, pulse 60, pulse 120, "
                    "enter gate dummy 2, gone plant 1 true, gone dummy 2 false");
    closeStage(stage);
}

static const char* const WIDE_AREA_SCRIPT =
    "function mission.onStart()\n"
    "    mission.watchArea('wide', 10, 10, 2147483647, 2147483647)\n"
    "end\n"
    "function mission.onUnitEntersArea(area, unit)\n"
    "    local largest = 9223372036854775807\n"
    "    assert(#world.unitsInArea(1, 1, largest, largest, 0) == 1)\n"
    "    mission.setObjective(area, unit.type)\n"
    "end\n";

/*
 * An area as wide as an area may be reaches beyond the map's far edge, so
 * a unit inside the map beyond its corner enters it, although the corner
 * plus the size does not fit 32 bits; a rectangle that world.unitsInArea
 * searches holds it too, although its corner plus its size does not fit
 * 64 bits.
 */
static void testWideArea(void) {
    Stage* stage = openStage(WIDE_AREA_SCRIPT);
    worldSpawn(&stage->world, TEST_DUMMY, 1, testCellCentre(20, 20), 0);
    step(stage, 1);
    checkNoErrors(stage);
    uint8_t state = 0;
    const char* text = objectiveText(stage, "wide", &state);
    CHECK(text != NULL && strcmp(text, "dummy") == 0);
    closeStage(stage);
}

static const char* const QUERY_SCRIPT =
    "function mission.onStart()\n"
    "    local ids = world.createUnits(2, 'dummy', 20, 20, 3, 90)\n"
    "    assert(#ids == 3)\n"
    "    local seen = world.unitsInArea(18, 18, 5, 5)\n"
    "    assert(#seen == 3 and seen[1].id == ids[1] and seen[1].owner == 2)\n"
    "    assert(#world.unitsInArea(18, 18, 5, 5, 1) == 0)\n"
    "    local unit = world.unit(ids[2])\n"
    "    assert(unit.type == 'dummy' and unit.health == 40 and not unit.building)\n"
    "    local buildings = world.buildings(1)\n"
    "    assert(#buildings == 1 and buildings[1].type == 'yard' and buildings[1].building)\n"
    "    assert(world.resources(1).ore == 1000)\n"
    "    local rock = world.cell(27, 3)\n"
    "    assert(rock.terrain == 'rock' and not rock.buildable and rock.resource == nil)\n"
    "    local ore = world.cell(5, 20)\n"
    "    assert(ore.resource == 'ore' and ore.amount == 300 and ore.buildable)\n"
    "    assert(world.cell(5, 5).occupied)\n"
    "    assert(not pcall(world.cell, 40, 3))\n"
    "    assert(not pcall(world.createUnits, 1, 'yard', 3, 3))\n"
    "    assert(not pcall(world.resources, 3))\n"
    "    local shooters = world.createUnits(1, 'shooter', 20, 16, 2)\n"
    "    world.attack(shooters, ids[1])\n"
    "    world.move({ ids[2], ids[3] }, 22, 24)\n"
    "    mission.state.target = ids[1]\n"
    "    mission.state.walkers = { ids[2], ids[3] }\n"
    "    mission.setTitle('Proving Grounds')\n"
    "    mission.setObjective('hold', 'Hold the yard')\n"
    "    mission.setObjective('break', 'Break the line')\n"
    "    mission.setObjective('break', 'Break the line, ağır')\n"
    "    mission.showMessage('Hello there')\n"
    "    mission.showMessage('Second', 2)\n"
    "    mission.startTimer('check', 4)\n"
    "end\n"
    "function mission.onTimer()\n"
    "    assert(world.unit(mission.state.target) == nil)\n"
    "    for _, id in ipairs(mission.state.walkers) do\n"
    "        local walker = world.unit(id)\n"
    "        assert(walker.x >= 21 and walker.x <= 23 and walker.y >= 23 and walker.y <= 25)\n"
    "    end\n"
    "    mission.completeObjective('hold')\n"
    "    mission.failObjective('break')\n"
    "    assert(not pcall(mission.completeObjective, 'missing'))\n"
    "    mission.win(1)\n"
    "    mission.lose(2)\n"
    "    mission.lose(1)\n"
    "end\n";

/* The queries describe the world, and the actions create units, give orders and steer the status.
 */
static void testQueriesAndActions(void) {
    Stage* stage = openStage(QUERY_SCRIPT);
    checkNoErrors(stage);
    const MissionStatus* status = missionStatus(stage->mission);
    CHECK(strcmp(status->title, "Proving Grounds") == 0);
    CHECK(status->messageCount == 2 && strcmp(status->messages[0].text, "Hello there") == 0);
    CHECK(status->messages[0].endTick == 6 * TICKS_PER_SECOND);
    CHECK(status->messages[1].endTick == 2 * TICKS_PER_SECOND);
    uint8_t state = 0;
    CHECK(strcmp(objectiveText(stage, "break", &state), "Break the line, ağır") == 0);
    CHECK(status->objectiveCount == 2 && state == MISSION_OBJECTIVE_OPEN && !status->over);
    step(stage, 4 * TICKS_PER_SECOND);
    checkNoErrors(stage);
    CHECK(objectiveText(stage, "hold", &state) != NULL && state == MISSION_OBJECTIVE_DONE);
    CHECK(objectiveText(stage, "break", &state) != NULL && state == MISSION_OBJECTIVE_FAILED);
    CHECK(status->over && status->outcomes[0] == MISSION_WON &&
          status->outcomes[1] == MISSION_LOST);
    /* A mission that is over handles no more events. */
    uint32_t tick = stage->world.tick;
    step(stage, 10);
    CHECK(stage->world.tick == tick + 10 && status->outcomes[0] == MISSION_WON);
    closeStage(stage);
}

static const char* const BUILDING_SCRIPT =
    "local function one(ids)\n"
    "    assert(#ids <= 1)\n"
    "    return ids[1]\n"
    "end\n"
    "function mission.onStart()\n"
    "    assert(mission.interfaceVersion == 3)\n"
    "    local checked = { checkRules = true }\n"
    "    assert(one(world.createBuildings(1, 'plant', 15, 15, checked)) == nil)\n"
    "    local near = one(world.createBuildings(1, 'plant', 8, 4, checked))\n"
    "    assert(near ~= nil and world.unit(near).type == 'plant' and world.unit(near).building)\n"
    "    assert(world.unit(near).x == 9 and world.unit(near).y == 5)\n"
    "    assert(one(world.createBuildings(1, 'plant', 26, 2, checked)) == nil)\n"
    "    local onRock = one(world.createBuildings(1, 'plant', 26, 2))\n"
    "    local far = one(world.createBuildings(1, 'plant', 15, 15))\n"
    "    assert(onRock ~= nil and far ~= nil)\n"
    "    assert(one(world.createBuildings(2, 'plant', 5, 5)) == nil)\n"
    "    assert(one(world.createBuildings(2, 'plant', 16, 16)) == nil)\n"
    "    assert(one(world.createBuildings(1, 'plant', 31, 31)) == nil)\n"
    "    assert(one(world.createBuildings(1, 'plant', 4, 19)) == nil)\n"
    "    world.createUnits(2, 'dummy', 20, 20, 1)\n"
    "    assert(one(world.createBuildings(1, 'plant', 20, 20)) == nil)\n"
    "    assert(not pcall(world.createBuildings, 1, 'dummy', 10, 10))\n"
    "    assert(not pcall(world.createBuildings, 1, 'plant', 32, 10))\n"
    "    assert(not pcall(world.createBuildings, 3, 'plant', 10, 10))\n"
    "    assert(not pcall(world.createBuildings, 1, 'plant', 10, 10, 5))\n"
    "    mission.state.standing = one(world.createBuildings(2, 'refinery', 20, 26))\n"
    "end\n"
    "function mission.onUnitDestroyed(unit)\n"
    "    local rising = { underConstruction = true }\n"
    "    mission.state.rising = one(world.createBuildings(1, 'refinery', 12, 12, rising))\n"
    "end\n"
    "function mission.onBuildingFinished(building)\n"
    "    mission.setObjective('heard', 'A building was heard of')\n"
    "end\n";

/* Counts the living entities of the type. */
static uint32_t countOfType(const World* world, uint16_t type) {
    uint32_t count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&world->entities, index);
        count += worldEntity(world, entity) != NULL && world->entityTypes[index] == type;
    }
    return count;
}

/*
 * Missions create buildings with and without the rules of placement; the
 * map, other buildings, fields and units refuse a place in any case. A
 * finished building stands at once without an event or a free unit, while
 * one under construction reports that it was finished, which raises it in
 * the renderer, and brings its harvester; the mission that created it does
 * not hear of it. The plants count for their owner's power at once.
 */
static void testCreateBuildings(void) {
    Stage* stage = openStage(BUILDING_SCRIPT);
    World* world = &stage->world;
    checkNoErrors(stage);
    CHECK(countOfType(world, TEST_PLANT) == 3 && countOfType(world, TEST_REFINERY) == 1);
    CHECK(world->players[0].powerMade == 60 && world->players[1].powerUsed == 10);
    CHECK(countOfType(world, TEST_HARVESTER) == 0);
    Handle dummy = HANDLE_NONE;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&world->entities, index);
        if (worldEntity(world, entity) != NULL && world->entityTypes[index] == TEST_DUMMY) {
            dummy = entity;
        }
    }
    world->pendingDamage[handleIndex(dummy)] = 1000 * FIXED_ONE;
    step(stage, 1);
    checkNoErrors(stage);
    CHECK(countOfType(world, TEST_REFINERY) == 2 && countOfType(world, TEST_HARVESTER) == 1);
    bool risen = false;
    for (uint32_t number = 0; number < world->eventCount; number++) {
        const WorldEvent* event = &world->events[number];
        risen |= event->kind == WORLD_EVENT_BUILDING_FINISHED && event->entityType == TEST_REFINERY;
    }
    CHECK(risen);
    uint8_t state = 0;
    CHECK(objectiveText(stage, "heard", &state) == NULL);
    step(stage, 1);
    CHECK(objectiveText(stage, "heard", &state) == NULL);
    closeStage(stage);
}

static const char* const RANDOM_SCRIPT =
    "function mission.onStart()\n"
    "    local rolls = {}\n"
    "    for i = 1, 20 do rolls[i] = mission.random(1, 6) "
    "assert(rolls[i] >= 1 and rolls[i] <= 6) end\n"
    "    local lowest = -9223372036854775807 - 1\n"
    "    assert(not pcall(mission.random, lowest, 9223372036854775807))\n"
    "    local roll = mission.random(lowest, lowest + 5)\n"
    "    assert(roll >= lowest and roll <= lowest + 5)\n"
    "    mission.state.rolls = rolls\n"
    "end\n";

/*
 * The same seed gives the same random numbers, and a range wider than the
 * generator's is refused, even one so wide that its span overflows.
 */
static void testRandomNumbers(void) {
    Stage* first = openStage(RANDOM_SCRIPT);
    Stage* second = openStage(RANDOM_SCRIPT);
    checkNoErrors(first);
    MissionBytes firstBytes;
    MissionBytes secondBytes;
    char error[256];
    CHECK(missionSave(first->mission, &firstBytes, error, sizeof error));
    CHECK(missionSave(second->mission, &secondBytes, error, sizeof error));
    CHECK(firstBytes.size == secondBytes.size &&
          memcmp(firstBytes.bytes, secondBytes.bytes, firstBytes.size) == 0);
    missionFreeBytes(&firstBytes);
    missionFreeBytes(&secondBytes);
    closeStage(first);
    closeStage(second);
}

static const char* const STATE_SCRIPT =
    "function mission.onStart()\n"
    "    local state = mission.state\n"
    "    state.phase = 'raid'\n"
    "    state.count = -42\n"
    "    state.big = 9007199254740993\n"
    "    state.flags = { ready = true, [false] = 'no', [7] = 'seven' }\n"
    "    state.names = { 'Ağır', 'Şimşek', 'İz' }\n"
    "    state.nested = { a = { b = { c = { 1, 2, 3 } } } }\n"
    "    mission.setObjective('phase', 'Phase')\n"
    "    mission.watchArea('north', 0, 20, 32, 12)\n"
    "    mission.startInterval('check', 1)\n"
    "end\n"
    "function mission.onInterval()\n"
    "    local state = mission.state\n"
    "    assert(state.phase == 'raid' and state.count == -42 and state.big == 9007199254740993)\n"
    "    assert(state.flags.ready == true and state.flags[false] == 'no' and state.flags[7] == "
    "'seven')\n"
    "    assert(state.names[1] == 'Ağır' and state.names[3] == 'İz' and #state.names == 3)\n"
    "    assert(state.nested.a.b.c[3] == 3)\n"
    "    state.checks = (state.checks or 0) + 1\n"
    "    mission.setObjective('phase', 'Checked ' .. state.checks)\n"
    "end\n";

/*
 * mission.state survives the saved section: a fresh mission of the same
 * script that restores it, without starting, gives the same bytes again,
 * keeps its interval and reads the same values.
 */
static void testStateRoundTrip(void) {
    Stage* original = openStage(STATE_SCRIPT);
    step(original, TICKS_PER_SECOND);
    checkNoErrors(original);
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(original->mission, &saved, error, sizeof error));

    Stage* restored = calloc(1, sizeof *restored);
    CHECK(restored != NULL);
    createWorld(&restored->world);
    restored->mission =
        missionCreate(&restored->world, "=test", STATE_SCRIPT, 1, error, sizeof error);
    CHECK(restored->mission != NULL);
    CHECK(missionRestore(restored->mission, saved.bytes, saved.size, error, sizeof error));
    MissionBytes again;
    CHECK(missionSave(restored->mission, &again, error, sizeof error));
    CHECK(again.size == saved.size && memcmp(again.bytes, saved.bytes, saved.size) == 0);
    missionFreeBytes(&again);

    /* The restored interval fires when the world reaches its due tick. */
    step(restored, 2 * TICKS_PER_SECOND);
    checkNoErrors(restored);
    uint8_t state = 0;
    CHECK(strcmp(objectiveText(restored, "phase", &state), "Checked 2") == 0);

    /* Malformed and cut bytes are refused. */
    CHECK(!missionRestore(restored->mission, saved.bytes, saved.size - 3, error, sizeof error));
    saved.bytes[0] = 'X';
    CHECK(!missionRestore(restored->mission, saved.bytes, saved.size, error, sizeof error));
    missionFreeBytes(&saved);
    closeStage(original);
    closeStage(restored);
}

/* A state that holds a function cannot be saved, and the reason says so. */
static void testStateRefusesFunctions(void) {
    Stage* stage = openStage("function mission.onStart() mission.state.callback = print end");
    MissionBytes saved;
    char error[256];
    CHECK(!missionSave(stage->mission, &saved, error, sizeof error));
    CHECK(strstr(error, "booleans, whole numbers, strings and tables") != NULL);
    closeStage(stage);
    stage =
        openStage("function mission.onStart() local t = {} t.self = t mission.state.loop = t end");
    CHECK(!missionSave(stage->mission, &saved, error, sizeof error));
    CHECK(strstr(error, "deep") != NULL);
    closeStage(stage);
}

static const char* const SOUND_SCRIPT =
    "function mission.onStart()\n"
    "  mission.playMusic('battle')\n"
    "  mission.playVideo('intro')\n"
    "  mission.showVideoPanel('briefing2')\n"
    "  assert(not pcall(mission.playVideo, '../intro'))\n"
    "  assert(not pcall(mission.showVideoPanel, 'a.b'))\n"
    "  mission.startTimer('noise', 1)\n"
    "end\n"
    "function mission.onTimer(name)\n"
    "  mission.playSound('assets/sounds/click.flac')\n"
    "  mission.playSound('assets/sounds/buildingPlaced.flac', 4, 5)\n"
    "  assert(not pcall(mission.playSound, '../outside.flac'))\n"
    "  assert(not pcall(mission.playSound, 'a.flac', 99, 5))\n"
    "  for number = 1, 20 do mission.playSound('assets/sounds/click.flac') end\n"
    "end\n";

/*
 * Sounds, music and videos only reach the status, which the audio and the
 * program read: the sounds of the tick they were asked on, the name of the
 * music, which a saved mission keeps, and the videos by their names, which
 * may only hold letters and digits.
 */
static void testSoundsAndMusic(void) {
    Stage* stage = openStage(SOUND_SCRIPT);
    const MissionStatus* status = missionStatus(stage->mission);
    CHECK(strcmp(status->music, "battle") == 0 && status->soundCount == 0);
    CHECK(strcmp(status->cutscene, "intro") == 0 && status->cutsceneTick == 0);
    CHECK(strcmp(status->panelVideo, "briefing2") == 0);
    step(stage, TICKS_PER_SECOND);
    checkNoErrors(stage);
    CHECK(status->soundTick == stage->world.tick && status->soundCount == MISSION_MAX_SOUNDS);
    CHECK(!status->sounds[0].placed &&
          strcmp(status->sounds[0].path, "assets/sounds/click.flac") == 0);
    CHECK(status->sounds[1].placed && status->sounds[1].x == 4 && status->sounds[1].y == 5);

    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    Mission* restored = missionCreate(&stage->world, "=test", SOUND_SCRIPT, 1, error, sizeof error);
    CHECK(restored != NULL);
    CHECK(missionRestore(restored, saved.bytes, saved.size, error, sizeof error));
    CHECK(strcmp(missionStatus(restored)->music, "battle") == 0);
    missionDestroy(restored);
    missionFreeBytes(&saved);
    closeStage(stage);
}

/*
 * Sections of older versions are still read. The section of a mission
 * without title, objectives, messages, timers or areas holds its music's
 * name, as two bytes of length, right after the 43 bytes of the header,
 * the random numbers and the rest of the status; then come the counts of
 * the timers and the areas, four bytes each, the cut-scene that the
 * mission waits for, an empty name of two bytes and a tick of four, and
 * the kind of the state, one byte. The third version lacks the cut-scene,
 * which the fourth added for mission.onVideoEnded, the second also lacks
 * the kind, which the third added for missions in C, and the first also
 * lacks the music, so it is read as a mission that plays the game's first
 * piece.
 */
static void testOlderVersionsAreUpgraded(void) {
    Stage* stage = openStage("mission.state.kept = 7");
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    enum {
        MUSIC_OFFSET = 43,
        CUTSCENE_OFFSET = MUSIC_OFFSET + 2 + 4 + 4,
        CUTSCENE_SIZE = 2 + 4,
        KIND_OFFSET = CUTSCENE_OFFSET,
    };
    CHECK(saved.bytes[4] == 4 && saved.bytes[MUSIC_OFFSET] == 0 &&
          saved.bytes[MUSIC_OFFSET + 1] == 0 && saved.bytes[CUTSCENE_OFFSET] == 0 &&
          saved.bytes[CUTSCENE_OFFSET + CUTSCENE_SIZE] == 0);
    Mission* restored =
        missionCreate(&stage->world, "=test", "mission.state.kept = 0", 1, error, sizeof error);
    CHECK(restored != NULL);

    memmove(saved.bytes + CUTSCENE_OFFSET, saved.bytes + CUTSCENE_OFFSET + CUTSCENE_SIZE,
            saved.size - CUTSCENE_OFFSET - CUTSCENE_SIZE);
    size_t thirdSize = saved.size - CUTSCENE_SIZE;
    saved.bytes[4] = 3;
    CHECK(missionRestore(restored, saved.bytes, thirdSize, error, sizeof error));

    memmove(saved.bytes + KIND_OFFSET, saved.bytes + KIND_OFFSET + 1, thirdSize - KIND_OFFSET - 1);
    size_t secondSize = thirdSize - 1;
    saved.bytes[4] = 2;
    CHECK(missionRestore(restored, saved.bytes, secondSize, error, sizeof error));

    memmove(saved.bytes + MUSIC_OFFSET, saved.bytes + MUSIC_OFFSET + 2,
            secondSize - MUSIC_OFFSET - 2);
    size_t firstSize = secondSize - 2;
    saved.bytes[4] = 1;
    CHECK(missionRestore(restored, saved.bytes, firstSize, error, sizeof error));
    CHECK(missionStatus(restored)->music[0] == '\0');
    saved.bytes[4] = 5;
    CHECK(!missionRestore(restored, saved.bytes, firstSize, error, sizeof error));
    missionDestroy(restored);
    missionFreeBytes(&saved);
    closeStage(stage);
}

static const char* const CUTSCENE_SCRIPT =
    "function mission.onStart()\n"
    "  mission.state.log = ''\n"
    "  mission.playVideo('briefing')\n"
    "end\n"
    "function mission.onVideoEnded(name)\n"
    "  mission.state.log = mission.state.log .. name .. '@' .. mission.tick() .. ' '\n"
    "  mission.setObjective('log', mission.state.log)\n"
    "  if name == 'briefing' then mission.playVideo('landing') end\n"
    "  if name == 'landing' then mission.setObjective('go', 'Go on') end\n"
    "end\n";

/* Returns the ends that the cut-scene script logged in its objective, or an empty text. */
static const char* cutsceneLog(const Stage* stage) {
    uint8_t state = 0;
    const char* log = objectiveText(stage, "log", &state);
    return log != NULL ? log : "";
}

/*
 * A mission hears of the end of its cut-scene on the tick after the one
 * that asked for it, since no tick runs while a cut-scene plays, so the
 * end lies at the same tick in every run, with a window or without, and
 * a cut-scene asked for in the handler ends on the tick after. A game
 * saved before the end still hears of it after loading, at the same tick.
 */
static void testCutsceneEnds(void) {
    Stage* stage = openStage(CUTSCENE_SCRIPT);
    CHECK(strcmp(cutsceneLog(stage), "") == 0);
    MissionBytes saved;
    char error[256];
    CHECK(missionSave(stage->mission, &saved, error, sizeof error));
    step(stage, 1);
    CHECK(strcmp(cutsceneLog(stage), "briefing@1 ") == 0);
    CHECK(strcmp(missionStatus(stage->mission)->cutscene, "landing") == 0);
    step(stage, 3);
    checkNoErrors(stage);
    CHECK(strcmp(cutsceneLog(stage), "briefing@1 landing@2 ") == 0);
    uint8_t objective = 0;
    CHECK(objectiveText(stage, "go", &objective) != NULL);

    Stage* restored = calloc(1, sizeof *restored);
    CHECK(restored != NULL);
    createWorld(&restored->world);
    restored->mission =
        missionCreate(&restored->world, "=test", CUTSCENE_SCRIPT, 1, error, sizeof error);
    CHECK(restored->mission != NULL);
    CHECK(missionRestore(restored->mission, saved.bytes, saved.size, error, sizeof error));
    step(restored, 3);
    checkNoErrors(restored);
    CHECK(strcmp(cutsceneLog(restored), "briefing@1 landing@2 ") == 0);
    missionFreeBytes(&saved);
    closeStage(stage);
    closeStage(restored);
}

/* The map's named areas are found by name, and a missing one gives nil or an error. */
static void testNamedAreas(void) {
    Stage* stage = calloc(1, sizeof *stage);
    CHECK(stage != NULL);
    createWorld(&stage->world);
    char error[512];
    stage->mission = missionCreate(&stage->world, "=test",
                                   "function mission.onStart()\n"
                                   "  local x, y, width, height = world.area('pass')\n"
                                   "  assert(x == 18 and y == 10 and width == 4 and height == 4)\n"
                                   "  assert(world.area('nowhere') == nil)\n"
                                   "  mission.watchArea('pass')\n"
                                   "  assert(not pcall(mission.watchArea, 'nowhere'))\n"
                                   "end\n",
                                   9, error, sizeof error);
    CHECK(stage->mission != NULL);
    MissionPlace places[1] = {{"pass", 18, 10, 4, 4}};
    missionSetPlaces(stage->mission, places, 1);
    missionStart(stage->mission);
    checkNoErrors(stage);
    closeStage(stage);
}

int main(void) {
    testSandbox();
    testBudgetAndMemory();
    testEvents();
    testWideArea();
    testQueriesAndActions();
    testCreateBuildings();
    testRandomNumbers();
    testStateRoundTrip();
    testStateRefusesFunctions();
    testSoundsAndMusic();
    testOlderVersionsAreUpgraded();
    testCutsceneEnds();
    testNamedAreas();
    return EXIT_SUCCESS;
}

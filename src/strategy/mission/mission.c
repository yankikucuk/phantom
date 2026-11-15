#include "strategy/mission/missionActions.h"
#include "strategy/mission/missionInternal.h"

#include "engine/script/scriptState.h"

#include <lauxlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * A mission may hold this much memory and spend this many instructions per
 * tick. On the development Mac a busy loop spends the whole budget in about
 * a millisecond, and a loop that makes a table on every turn in about
 * three, so a script that never ends stops long before a tick of 33
 * milliseconds is over.
 */
static const ScriptLimits MISSION_LIMITS = {
    .memoryBytes = (size_t)16 * 1024 * 1024,
    .instructions = 500000,
};

/* The mission draws its random numbers from its own stream, apart from the world's. */
static const uint64_t MISSION_RANDOM_STREAM = 2;

enum {
    /* Only this many errors are printed, so a handler that fails every tick cannot flood the log.
     */
    PRINTED_ERRORS = 8,
};

/* The events that a mission handles, each with the handler that the script defines for it. */
typedef enum HandlerKind {
    HANDLER_START,
    HANDLER_TIMER,
    HANDLER_INTERVAL,
    HANDLER_DESTROYED,
    HANDLER_FINISHED,
    HANDLER_ENTERED,
    HANDLER_VIDEO_ENDED,
} HandlerKind;

static const char* const HANDLER_NAMES[] = {
    "onStart",          "onTimer",      "onInterval", "onUnitDestroyed", "onBuildingFinished",
    "onUnitEntersArea", "onVideoEnded",
};

/* One call of a handler with what it is about: a name, an event or an area and a slot. */
typedef struct HandlerCall {
    Mission* mission;
    HandlerKind kind;
    const char* name;
    const WorldEvent* event;
    uint32_t index;
} HandlerCall;

void missionCopyText(char* buffer, size_t capacity, const char* text) {
    size_t length = strlen(text);
    if (length >= capacity) {
        length = capacity - 1;
        while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) {
            length--;
        }
    }
    memcpy(buffer, text, length);
    buffer[length] = '\0';
}

/*
 * Pushes the arguments of the call and calls the handler, if the script
 * defines one. It runs in protected mode, so every table that it creates
 * for the arguments counts against the memory cap, and an error ends only
 * this handler.
 */
static int runHandler(lua_State* state) {
    const HandlerCall* call = lua_touserdata(state, 1);
    Mission* mission = call->mission;
    lua_rawgeti(state, LUA_REGISTRYINDEX, mission->missionTable);
    if (lua_getfield(state, -1, HANDLER_NAMES[call->kind]) != LUA_TFUNCTION) {
        return 0;
    }
    int argumentCount = 0;
    if (call->kind == HANDLER_TIMER || call->kind == HANDLER_INTERVAL ||
        call->kind == HANDLER_VIDEO_ENDED) {
        lua_pushstring(state, call->name);
        argumentCount = 1;
    } else if (call->kind == HANDLER_DESTROYED || call->kind == HANDLER_FINISHED) {
        missionPushEvent(mission, call->event);
        argumentCount = 1;
    } else if (call->kind == HANDLER_ENTERED) {
        lua_pushstring(state, call->name);
        missionPushEntity(mission, call->index);
        argumentCount = 2;
    }
    lua_call(state, argumentCount, 0);
    return 0;
}

void missionRecordError(Mission* mission, const char* message) {
    mission->errorCount++;
    snprintf(mission->lastError, sizeof mission->lastError, "%s", message);
    if (mission->errorCount <= PRINTED_ERRORS) {
        fprintf(stderr, "phantom: the mission failed at tick %u: %s\n", mission->world->tick,
                message);
    }
}

/* Calls the handler of a mission in C, if the game gave one. */
static void dispatchNative(Mission* mission, const HandlerCall* call) {
    const PhantomMissionDefinition* definition = mission->native;
    PhantomMission* handle = (PhantomMission*)mission;
    void* state = mission->nativeState;
    MissionUnit unit = {0};
    if (call->event != NULL) {
        unit = missionDescribeEvent(mission, call->event);
    } else if (call->kind == HANDLER_ENTERED) {
        unit = missionDescribe(mission, call->index);
    }
    PhantomUnit described = missionPublicUnit(mission, &unit);
    switch (call->kind) {
    case HANDLER_START:
        if (definition->onStart != NULL) {
            definition->onStart(handle, state);
        }
        break;
    case HANDLER_TIMER:
        if (definition->onTimer != NULL) {
            definition->onTimer(handle, state, call->name);
        }
        break;
    case HANDLER_INTERVAL:
        if (definition->onInterval != NULL) {
            definition->onInterval(handle, state, call->name);
        }
        break;
    case HANDLER_DESTROYED:
        if (definition->onUnitDestroyed != NULL) {
            definition->onUnitDestroyed(handle, state, &described);
        }
        break;
    case HANDLER_FINISHED:
        if (definition->onBuildingFinished != NULL) {
            definition->onBuildingFinished(handle, state, &described);
        }
        break;
    case HANDLER_ENTERED:
        if (definition->onUnitEntersArea != NULL) {
            definition->onUnitEntersArea(handle, state, call->name, &described);
        }
        break;
    case HANDLER_VIDEO_ENDED:
        /* The C interface of missions has no handler for it yet. */
        break;
    }
}

static void dispatch(Mission* mission, HandlerCall call) {
    if (mission->native != NULL) {
        dispatchNative(mission, &call);
        return;
    }
    lua_State* state = scriptLuaState(mission->script);
    lua_pushcfunction(state, runHandler);
    lua_pushlightuserdata(state, &call);
    if (!scriptCallProtected(mission->script, 1, 0)) {
        missionRecordError(mission, scriptError(mission->script));
    }
}

Mission* missionCreate(World* world, const char* chunkName, const char* source, uint64_t seed,
                       char* error, size_t errorCapacity) {
    Mission* mission = calloc(1, sizeof *mission);
    if (mission == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the mission");
        return NULL;
    }
    mission->world = world;
    randomSeed(&mission->random, seed, MISSION_RANDOM_STREAM);
    mission->script = scriptCreate(SCRIPT_FOR_SIMULATION, MISSION_LIMITS);
    if (mission->script == NULL) {
        snprintf(error, errorCapacity, "the state of the mission could not be created");
        free(mission);
        return NULL;
    }
    missionOpenInterface(mission);
    if (!scriptRunText(mission->script, chunkName, source)) {
        snprintf(error, errorCapacity, "%s", scriptError(mission->script));
        missionDestroy(mission);
        return NULL;
    }
    return mission;
}

Mission* missionCreateNative(World* world, const PhantomMissionDefinition* definition,
                             uint64_t seed, char* error, size_t errorCapacity) {
    Mission* mission = calloc(1, sizeof *mission);
    uint8_t* state = calloc(definition->stateSize > 0 ? definition->stateSize : 1, 1);
    if (mission == NULL || state == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the mission");
        free(mission);
        free(state);
        return NULL;
    }
    mission->world = world;
    mission->native = definition;
    mission->nativeState = state;
    randomSeed(&mission->random, seed, MISSION_RANDOM_STREAM);
    return mission;
}

void missionSetPlaces(Mission* mission, const MissionPlace* places, uint32_t count) {
    mission->placeCount = count < MISSION_MAX_PLACES ? count : MISSION_MAX_PLACES;
    memcpy(mission->places, places, sizeof(MissionPlace) * mission->placeCount);
}

void missionDestroy(Mission* mission) {
    if (mission != NULL) {
        scriptDestroy(mission->script);
        free(mission->nativeState);
        free(mission);
    }
}

/* Gives a script a fresh budget of instructions; a mission in C has none. */
static void refillBudget(Mission* mission) {
    if (mission->script != NULL) {
        scriptRefillBudget(mission->script);
    }
}

void missionStart(Mission* mission) {
    refillBudget(mission);
    dispatch(mission, (HandlerCall){.mission = mission, .kind = HANDLER_START});
}

/*
 * Tells whether the cell lies in the area. The far edges are summed in 64
 * bits, because an area may be as wide as INT32_MAX cells from any corner.
 */
static bool areaHolds(const MissionArea* area, int32_t x, int32_t y) {
    return x >= area->x && x < (int64_t)area->x + area->width && y >= area->y &&
           y < (int64_t)area->y + area->height;
}

static void setInside(MissionArea* area, uint32_t index, bool inside) {
    uint8_t bit = (uint8_t)(1U << (index % 8));
    area->inside[index / 8] =
        (uint8_t)(inside ? area->inside[index / 8] | bit : area->inside[index / 8] & ~bit);
}

static bool wasInside(const MissionArea* area, uint32_t index) {
    return (area->inside[index / 8] >> (index % 8) & 1U) != 0;
}

/*
 * Handles the removals and the finished buildings in the order in which
 * they happened. A removed entity's slot leaves every area, so a unit that
 * later takes the slot enters anew. Only the events of the world's tick
 * are handled: a building that a handler creates under construction adds
 * an event, which the mission does not hear of, as it does not of the
 * buildings that its timers create, since the script has their ids.
 */
static void handleWorldEvents(Mission* mission) {
    const World* world = mission->world;
    uint32_t eventCount = world->eventCount;
    for (uint32_t number = 0; number < eventCount; number++) {
        const WorldEvent* event = &world->events[number];
        HandlerCall call = {.mission = mission, .event = event};
        if (event->kind == WORLD_EVENT_REMOVED) {
            for (uint32_t area = 0; area < mission->areaCount; area++) {
                setInside(&mission->areas[area], handleIndex(event->entity), false);
            }
            call.kind = HANDLER_DESTROYED;
        } else if (event->kind == WORLD_EVENT_BUILDING_FINISHED) {
            call.kind = HANDLER_FINISHED;
        } else {
            continue;
        }
        dispatch(mission, call);
    }
}

/*
 * Checks every unit against every watched area, in the order of the
 * units' slots and then of the areas, and raises an event for each unit
 * that stands inside an area now but did not at the last check.
 */
static void watchAreas(Mission* mission) {
    const World* world = mission->world;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES && mission->areaCount > 0; index++) {
        const EntityRecord* record =
            poolGet(&world->entities, poolHandleAt(&world->entities, index));
        bool isUnit = record != NULL && !record->dying && (record->components & COMPONENT_MOVEMENT);
        int32_t x = isUnit ? fixedFloor(world->positions[index].x) : 0;
        int32_t y = isUnit ? fixedFloor(world->positions[index].y) : 0;
        for (uint32_t number = 0; number < mission->areaCount; number++) {
            MissionArea* area = &mission->areas[number];
            bool inside = isUnit && areaHolds(area, x, y);
            bool entered = inside && !wasInside(area, index);
            setInside(area, index, inside);
            if (entered) {
                dispatch(mission, (HandlerCall){mission, HANDLER_ENTERED, area->name, NULL, index});
            }
        }
    }
}

/*
 * Fires the timers and intervals that are due, in the order in which they
 * were started. The due ones are taken out first, a timer for good and an
 * interval until its next period, so a handler that starts or stops timers
 * cannot disturb the walk.
 */
static void runTimers(Mission* mission) {
    MissionTimer due[MISSION_MAX_TIMERS];
    uint32_t dueCount = 0;
    uint32_t kept = 0;
    for (uint32_t number = 0; number < mission->timerCount; number++) {
        MissionTimer* timer = &mission->timers[number];
        bool isDue = timer->dueTick <= mission->world->tick;
        if (isDue) {
            due[dueCount++] = *timer;
            timer->dueTick += timer->period;
        }
        if (!isDue || timer->period > 0) {
            mission->timers[kept++] = *timer;
        }
    }
    mission->timerCount = kept;
    for (uint32_t number = 0; number < dueCount; number++) {
        HandlerKind kind = due[number].period > 0 ? HANDLER_INTERVAL : HANDLER_TIMER;
        dispatch(mission, (HandlerCall){mission, kind, due[number].name, NULL, 0});
    }
}

/*
 * Calls onVideoEnded for the cut-scene that an earlier tick asked for:
 * the cut-scene held the game until this tick, so it has ended. The name
 * is cleared first, so the handler may ask for the next cut-scene, whose
 * end the tick after this one reports.
 */
static void reportCutsceneEnd(Mission* mission) {
    if (mission->awaitedCutscene[0] == '\0' ||
        mission->world->tick <= mission->awaitedCutsceneTick) {
        return;
    }
    char name[MISSION_KEY_CAPACITY];
    missionCopyText(name, sizeof name, mission->awaitedCutscene);
    mission->awaitedCutscene[0] = '\0';
    dispatch(mission, (HandlerCall){mission, HANDLER_VIDEO_ENDED, name, NULL, 0});
}

void missionTick(Mission* mission) {
    if (mission->status.over) {
        return;
    }
    refillBudget(mission);
    reportCutsceneEnd(mission);
    handleWorldEvents(mission);
    watchAreas(mission);
    runTimers(mission);
}

const MissionStatus* missionStatus(const Mission* mission) {
    return &mission->status;
}

const char* missionLastError(const Mission* mission) {
    return mission->lastError;
}

uint32_t missionErrorCount(const Mission* mission) {
    return mission->errorCount;
}

#pragma once

#include "engine/core/random.h"
#include "engine/script/script.h"
#include "phantom/mission.h"
#include "strategy/mission/mission.h"

#include <lua.h>

#include <stdbool.h>
#include <stdint.h>

/*
 * The inside of the mission runtime, shared by mission.c, which runs the
 * events, missionApi.c, which gives the script its Lua interface, and
 * missionState.c, which saves and restores it. No other file includes it.
 */

enum {
    MISSION_MAX_TIMERS = 32,
    MISSION_MAX_AREAS = 16,
    MISSION_NAME_CAPACITY = 32,
    /* An area remembers one bit for every entity slot: whether it stood inside. */
    MISSION_AREA_BYTES = WORLD_MAX_ENTITIES / 8,
    MISSION_MAX_PLACES = 64,
};

/*
 * A timer fires once when the world reaches its tick, and an interval,
 * which has a period, fires again every period after that.
 */
typedef struct MissionTimer {
    char name[MISSION_NAME_CAPACITY];
    uint32_t dueTick;
    uint32_t period;
} MissionTimer;

/*
 * An area is a rectangle of cells, given by its first cell and its size,
 * whose units the mission watches. Its bits tell which entity slots held a
 * unit inside the area at the last check, so only a unit that comes in
 * raises an event.
 */
typedef struct MissionArea {
    char name[MISSION_NAME_CAPACITY];
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint8_t inside[MISSION_AREA_BYTES];
} MissionArea;

/*
 * A mission is driven either by a Lua script, for mods, or by the handlers
 * of a game written in C, as docs/decisions/engineSdk.md decides. Exactly
 * one of script and native is set.
 */
struct Mission {
    Script* script;
    /* The handlers of a mission in C, and the block of its state, which the runtime owns. */
    const PhantomMissionDefinition* native;
    uint8_t* nativeState;
    World* world;
    /* The table that the script knows as mission, kept in the registry under this reference. */
    int missionTable;
    Random random;
    uint32_t timerCount;
    MissionTimer timers[MISSION_MAX_TIMERS];
    uint32_t areaCount;
    MissionArea areas[MISSION_MAX_AREAS];
    MissionStatus status;
    /*
     * The cut-scene whose end the mission waits for, by its name, and the
     * tick that asked for it, or an empty name. No tick runs while a
     * cut-scene plays, so for the simulation it has ended once the next
     * tick comes; that tick calls mission.onVideoEnded(name) first, on
     * every machine and in every replay alike, whether the video played,
     * was skipped or played nowhere, as in a headless run. Saved games
     * keep it, so a game saved in between still hears of the end.
     */
    char awaitedCutscene[MISSION_KEY_CAPACITY];
    uint32_t awaitedCutsceneTick;
    /* The named areas of the map, which never change during the mission. */
    uint32_t placeCount;
    MissionPlace places[MISSION_MAX_PLACES];
    uint32_t errorCount;
    char lastError[MISSION_TEXT_CAPACITY * 2];
};

/*
 * Creates the global tables mission and world with the functions of the
 * Lua interface, each of which reaches the runtime through an upvalue.
 */
void missionOpenInterface(Mission* mission);

/*
 * Pushes a table that describes the entity in the slot to a script: its
 * id, type, owner, cell, health and whether it is a building.
 */
void missionPushEntity(Mission* mission, uint32_t index);

/* Pushes a table that describes an entity at the moment of an event. */
void missionPushEvent(Mission* mission, const WorldEvent* event);

/*
 * Counts an error of the mission and keeps its message as the latest,
 * printing only the first few, so a handler that fails on every tick
 * cannot flood the log.
 */
void missionRecordError(Mission* mission, const char* message);

/*
 * Copies a text into a buffer of the given capacity, cutting it at the end
 * of the last whole UTF-8 character that fits.
 */
void missionCopyText(char* buffer, size_t capacity, const char* text);

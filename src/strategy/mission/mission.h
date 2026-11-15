#pragma once

#include "phantom/mission.h"
#include "strategy/mission/missionStatus.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The runtime of a mission script, as luaScripting.md describes. The
 * script runs in a sandboxed Lua state in the deterministic mode, with a
 * memory cap and an instruction budget that is refilled on every tick. It
 * reacts to events: the start of the mission, its timers and intervals,
 * units that are destroyed or enter an area, and buildings that are
 * finished. It asks about the world, creates units, gives orders, shows
 * messages, updates its objectives and decides who wins or loses.
 *
 * The mission runs inside the simulation: after every tick of the world,
 * at the same point on every machine, it handles the events of that tick
 * and its actions change the world at once. A replay therefore needs only
 * the same script to reproduce the game, and the commands of the players
 * stay the only input that it records.
 *
 * A game may instead write a mission in C, through include/phantom/mission.h;
 * the runtime then calls its handlers at the same points and keeps the
 * game's block of state in place of the table.
 *
 * The script keeps its state in the table mission.state. That table and
 * the runtime's own data, such as its timers and areas, can be written
 * into the mission section of a saved game and restored from it.
 *
 * The Lua interface of the script is described in missionApi.c and in
 * docs/decisions/fourthMilestoneSecondPart.md.
 */
typedef struct Mission Mission;

/* The bytes of a saved mission section, which the caller frees with missionFreeBytes. */
typedef struct MissionBytes {
    uint8_t* bytes;
    size_t size;
} MissionBytes;

/*
 * Creates the runtime for the world and runs the script's text once, which
 * defines its event handlers. The script's random numbers start from the
 * seed. It does not start the mission yet, so a restored mission can skip
 * the start. It returns NULL and writes the reason into the error buffer
 * when the state cannot be created or the script fails. The caller owns the
 * result and releases it with missionDestroy before the world.
 */
Mission* missionCreate(World* world, const char* chunkName, const char* source, uint64_t seed,
                       char* error, size_t errorCapacity);

/*
 * Creates the runtime of a mission that a game wrote in C, with its state
 * filled with zeros. Like missionCreate, it does not start the mission.
 * The definition must live as long as the runtime. It returns NULL and
 * writes the reason into the error buffer when memory runs out.
 */
Mission* missionCreateNative(World* world, const PhantomMissionDefinition* definition,
                             uint64_t seed, char* error, size_t errorCapacity);

/* A named rectangle of cells of the mission's map, which the script finds by its name. */
typedef struct MissionPlace {
    char name[64];
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} MissionPlace;

/*
 * Gives the mission the named areas of its map, which world.area and
 * mission.watchArea find by name. The mission copies them; at most 64 are
 * kept.
 */
void missionSetPlaces(Mission* mission, const MissionPlace* places, uint32_t count);

/* Releases the runtime and its Lua state. */
void missionDestroy(Mission* mission);

/* Starts the mission: the script's mission.onStart runs with a fresh budget. */
void missionStart(Mission* mission);

/*
 * Handles the events of the world's last tick: the entities removed and
 * the buildings finished in their order, then the units that entered the
 * watched areas, then the timers and intervals that are due. The budget is
 * refilled first, and every handler shares it.
 */
void missionTick(Mission* mission);

/* Returns what the mission shows the players. */
const MissionStatus* missionStatus(const Mission* mission);

/*
 * Returns the message of the latest error that a handler raised, or an
 * empty string. An error stops only the handler that raised it.
 */
const char* missionLastError(const Mission* mission);

/* Returns how many handlers have failed since the mission was created. */
uint32_t missionErrorCount(const Mission* mission);

/*
 * Writes the mission section of a saved game: the runtime's random
 * numbers, status, timers and areas, and the table mission.state. The table
 * may hold booleans, whole numbers, strings and tables whose keys are
 * booleans, whole numbers or strings, nested at most 32 deep; its keys are
 * written in sorted order, so the same state always gives the same bytes.
 * It returns false and writes the reason into the error buffer when the
 * state holds anything else or memory runs out.
 */
bool missionSave(Mission* mission, MissionBytes* saved, char* error, size_t errorCapacity);

/*
 * Restores a mission section into a mission that was created from the same
 * script but not started. It returns false and writes the reason into the
 * error buffer when the bytes are malformed, and the mission may then be
 * half restored.
 */
bool missionRestore(Mission* mission, const uint8_t* bytes, size_t size, char* error,
                    size_t errorCapacity);

/* Frees the bytes of a saved section. */
void missionFreeBytes(MissionBytes* saved);

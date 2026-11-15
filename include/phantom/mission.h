#pragma once

#include "phantom/export.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Missions written in C. A mission is a map whose map.lua names it, such
 * as `mission = "foothold"`, and a set of handlers that the game gives the
 * engine in its description. The engine calls the handlers inside the
 * simulation, after every tick, at the same point on every machine: first
 * for the units destroyed and the buildings finished during the tick, in
 * their order, then for the units that entered watched areas, then for the
 * timers and intervals that are due. The handlers ask about the world and
 * act on it through the functions below, so a replay needs only the same
 * game to play the same mission.
 *
 * A handler must follow the rules of deterministic code: no floating
 * point, random numbers only from phantomMissionRandom, and nothing that
 * depends on memory addresses, the clock or files.
 *
 * The mission keeps its own data in its state, a block of stateSize bytes
 * that the engine owns, fills with zeros at the start, passes to every
 * handler, and writes into saved games as it is. The block therefore may
 * not hold pointers.
 *
 * Players count from 1, as in map.lua, and 0 stands for every player
 * where a function allows it. Places are whole cells, counted from the
 * south-western corner of the map, and durations are whole seconds. A
 * function that refuses its arguments does nothing, returns false or a
 * count of zero, and records the reason as the mission's latest error,
 * which the engine prints; the handler goes on.
 */

/* A running mission, which the handlers pass back to the functions below. */
typedef struct PhantomMission PhantomMission;

/* A unit or a building as a mission sees it. */
typedef struct PhantomUnit {
    uint32_t id;
    /* The name of the unit's type, which lives as long as the match. */
    const char* type;
    int owner;
    int x;
    int y;
    int health;
    bool building;
    /* Whether a destroyed building was sold rather than destroyed. */
    bool sold;
} PhantomUnit;

/* The handlers of a mission. A handler that is NULL is not called. */
typedef struct PhantomMissionDefinition {
    /* The name that a map's mission field gives, at most 31 bytes. */
    const char* name;
    /* The size of the mission's state in bytes, which may be zero. */
    size_t stateSize;
    void (*onStart)(PhantomMission* mission, void* state);
    void (*onTimer)(PhantomMission* mission, void* state, const char* timer);
    void (*onInterval)(PhantomMission* mission, void* state, const char* interval);
    void (*onUnitDestroyed)(PhantomMission* mission, void* state, const PhantomUnit* unit);
    void (*onBuildingFinished)(PhantomMission* mission, void* state, const PhantomUnit* building);
    void (*onUnitEntersArea)(PhantomMission* mission, void* state, const char* area,
                             const PhantomUnit* unit);
} PhantomMissionDefinition;

/* Returns the number of the current tick and the game's ticks per second. */
PHANTOM_API uint32_t phantomMissionTick(const PhantomMission* mission);
PHANTOM_API uint32_t phantomMissionTicksPerSecond(const PhantomMission* mission);

/* Returns a whole number from low to high, both included, from the mission's own stream. */
PHANTOM_API int64_t phantomMissionRandom(PhantomMission* mission, int64_t low, int64_t high);

/*
 * Starts a timer, which calls onTimer once after the seconds, or an
 * interval, which calls onInterval every period. A timer or an interval
 * of the same name is replaced. Names have from 1 to 31 bytes, and a
 * mission runs at most 32 at once.
 */
PHANTOM_API bool phantomMissionStartTimer(PhantomMission* mission, const char* name, int seconds);
PHANTOM_API bool phantomMissionStartInterval(PhantomMission* mission, const char* name,
                                             int seconds);
PHANTOM_API bool phantomMissionStopTimer(PhantomMission* mission, const char* name);

/*
 * Watches a rectangle of cells, or the map's area of the name, and calls
 * onUnitEntersArea for every unit that comes in. At most 16 are watched.
 */
PHANTOM_API bool phantomMissionWatchArea(PhantomMission* mission, const char* name, int x, int y,
                                         int width, int height);
PHANTOM_API bool phantomMissionWatchMapArea(PhantomMission* mission, const char* name);

/* Shows the map's area of the name to the player, or to every one, for good under the fog. */
PHANTOM_API bool phantomMissionRevealArea(PhantomMission* mission, const char* name, int player);

/* Tells where the map's area of the name lies, or returns false when the map has none. */
PHANTOM_API bool phantomMissionMapArea(const PhantomMission* mission, const char* name, int* x,
                                       int* y, int* width, int* height);

/* Names the mission above its objectives. */
PHANTOM_API bool phantomMissionSetTitle(PhantomMission* mission, const char* text);

/* Shows a message for the seconds, or for six seconds when they are negative. */
PHANTOM_API bool phantomMissionShowMessage(PhantomMission* mission, const char* text, int seconds);

/* Adds an open objective or changes its text, and marks one as done or failed. */
PHANTOM_API bool phantomMissionSetObjective(PhantomMission* mission, const char* key,
                                            const char* text);
PHANTOM_API bool phantomMissionCompleteObjective(PhantomMission* mission, const char* key);
PHANTOM_API bool phantomMissionFailObjective(PhantomMission* mission, const char* key);

/* Decides that the player wins or loses, which ends the mission. A player's first outcome stays. */
PHANTOM_API bool phantomMissionWin(PhantomMission* mission, int player);
PHANTOM_API bool phantomMissionLose(PhantomMission* mission, int player);

/*
 * Plays a sound file of the game's data folder at the cell, or everywhere,
 * the piece of music of the name in audio.lua, a video of the folder
 * videos as a cut-scene that holds the game, or one in a frame over the
 * map. Video names hold only letters and digits.
 */
PHANTOM_API bool phantomMissionPlaySound(PhantomMission* mission, const char* path, int x, int y);
PHANTOM_API bool phantomMissionPlaySoundEverywhere(PhantomMission* mission, const char* path);
PHANTOM_API bool phantomMissionPlayMusic(PhantomMission* mission, const char* name);
PHANTOM_API bool phantomMissionPlayVideo(PhantomMission* mission, const char* name);
PHANTOM_API bool phantomMissionShowVideoPanel(PhantomMission* mission, const char* name);

/*
 * The questions that list units fill the array with at most capacity of
 * them, in the order of their slots, which is the same on every machine,
 * and return how many there are, which may be more than fit.
 */

/* Lists the units, not buildings, in the rectangle, of the player or of every one. */
PHANTOM_API size_t phantomMissionUnitsInArea(const PhantomMission* mission, int x, int y, int width,
                                             int height, int player, PhantomUnit* units,
                                             size_t capacity);

/* Lists the player's buildings. */
PHANTOM_API size_t phantomMissionBuildings(const PhantomMission* mission, int player,
                                           PhantomUnit* units, size_t capacity);

/* Describes the unit of the id, or returns false once it is gone. */
PHANTOM_API bool phantomMissionUnit(const PhantomMission* mission, uint32_t id, PhantomUnit* unit);

/* Returns the player's stock of the resource of the name, or zero. */
PHANTOM_API uint32_t phantomMissionResources(const PhantomMission* mission, int player,
                                             const char* resource);

/* What a cell of the map holds. The resource is NULL when the cell holds none. */
typedef struct PhantomCell {
    const char* terrain;
    bool buildable;
    bool occupied;
    const char* resource;
    uint32_t amount;
} PhantomCell;

PHANTOM_API bool phantomMissionCell(const PhantomMission* mission, int x, int y, PhantomCell* cell);

/*
 * Creates from 1 to 64 units of the type for the player in the free cells
 * nearest to the cell, facing the angle in whole degrees, and returns how
 * many found a free cell, whose ids fill the array as far as it reaches.
 */
PHANTOM_API size_t phantomMissionCreateUnits(PhantomMission* mission, int player, const char* type,
                                             int x, int y, int count, int degrees, uint32_t* ids,
                                             size_t capacity);

/*
 * How phantomMissionCreateBuilding puts a building on the map. A building
 * under construction rises from the ground as if a player had placed it
 * and brings its free unit; otherwise it stands at once, as the buildings
 * of a map do at the start. With checkRules the cells must be buildable
 * and the building must lie within the placement distance of one of the
 * player's buildings; without it only the map, other buildings, resources
 * and units on the ground can refuse the place.
 */
typedef struct PhantomBuildingOptions {
    bool underConstruction;
    bool checkRules;
} PhantomBuildingOptions;

/*
 * Creates a building of the type for the player whose footprint has its
 * south-western cell at the cell, as world.createBuildings does in Lua.
 * It returns the new building's id, or 0 when the place is refused or an
 * argument is wrong (the latter is reported as other refusals are).
 */
PHANTOM_API uint32_t phantomMissionCreateBuilding(PhantomMission* mission, int player,
                                                  const char* type, int x, int y,
                                                  PhantomBuildingOptions options);

/* Sends the units to the middle of the cell, or makes them attack the target. */
PHANTOM_API bool phantomMissionMove(PhantomMission* mission, const uint32_t* ids, size_t count,
                                    int x, int y);
PHANTOM_API bool phantomMissionAttack(PhantomMission* mission, const uint32_t* ids, size_t count,
                                      uint32_t target);

#pragma once

#include "strategy/mission/mission.h"
#include "strategy/mission/missionStatus.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The actions and questions of a mission, shared by the two ways of
 * writing one: the Lua interface of missionApi.c, which mods use, and the
 * C interface of include/phantom/mission.h, which games use. Each action
 * checks its arguments itself and returns NULL when it was done, or the
 * reason it was refused, which the Lua interface raises as an error and
 * the C interface records as the mission's last error.
 *
 * Players count from 1, as in map.lua, and 0 stands for every player
 * where an action allows it. Places are whole cells, counted from the
 * south-western corner, and durations are whole seconds.
 */

enum {
    /* A single call creates at most this many units. */
    MISSION_LARGEST_GROUP = 64,
    /* Durations reach at most a day of play, which keeps every tick count in range. */
    MISSION_LONGEST_SECONDS = 86400,
    /* A message shows this long when the mission gives no duration. */
    MISSION_DEFAULT_MESSAGE_SECONDS = 6,
};

/* A unit or a building as a mission sees it. A destroyed one also says whether it was sold. */
typedef struct MissionUnit {
    uint32_t id;
    uint16_t type;
    /* Counted from 1. */
    uint8_t owner;
    int32_t x;
    int32_t y;
    int32_t health;
    bool building;
    bool sold;
} MissionUnit;

/* What a cell of the map holds. The resource is -1 when the cell holds none. */
typedef struct MissionCell {
    uint8_t terrainClass;
    bool buildable;
    bool occupied;
    int32_t resource;
    uint32_t amount;
} MissionCell;

/* Receives the units that a question finds, one call each, in the order of their slots. */
typedef void (*MissionVisit)(void* context, const MissionUnit* unit);

/* Where a question hands its units. */
typedef struct MissionVisitor {
    MissionVisit visit;
    void* context;
} MissionVisitor;

/* Returns the world that the mission runs in. */
World* missionWorld(const Mission* mission);

/* Records a refusal of the C interface as the mission's latest error. */
void missionRecordRefusal(Mission* mission, const char* action, const char* reason);

/* Describes the live entity in the slot. */
MissionUnit missionDescribe(const Mission* mission, uint32_t index);

/* Turns a description into the one of the public interface, with the name of its type. */
PhantomUnit missionPublicUnit(const Mission* mission, const MissionUnit* unit);

/* Describes an entity at the moment of an event. */
MissionUnit missionDescribeEvent(const Mission* mission, const WorldEvent* event);

const char* missionRandomBetween(Mission* mission, int64_t low, int64_t high, int64_t* result);
const char* missionStartTimerFor(Mission* mission, const char* name, int64_t seconds,
                                 bool interval);
const char* missionStopTimerNamed(Mission* mission, const char* name);
const char* missionWatchRectangle(Mission* mission, const char* name, int64_t x, int64_t y,
                                  int64_t width, int64_t height);
const char* missionWatchPlace(Mission* mission, const char* name);
const char* missionRevealPlace(Mission* mission, const char* name, int64_t player);
const char* missionSetTitleText(Mission* mission, const char* text);
/* A negative number of seconds stands for the default duration. */
const char* missionShowMessageFor(Mission* mission, const char* text, int64_t seconds);
const char* missionSetObjectiveText(Mission* mission, const char* key, const char* text);
const char* missionSettleObjective(Mission* mission, const char* key, MissionObjectiveState state);
const char* missionDecide(Mission* mission, int64_t player, MissionOutcome outcome);
/* A sound without a place is heard everywhere. */
const char* missionPlaySoundAt(Mission* mission, const char* path, bool placed, int64_t x,
                               int64_t y);
const char* missionPlayMusicNamed(Mission* mission, const char* name);
const char* missionPlayVideoNamed(Mission* mission, const char* name);
const char* missionShowVideoPanelNamed(Mission* mission, const char* name);

/* Finds the map's area of the name, or returns NULL. */
const MissionPlace* missionFindPlace(const Mission* mission, const char* name);

/* Lists the units, not buildings, that stand in the rectangle, of one player or of every one. */
const char* missionUnitsInRectangle(const Mission* mission, int64_t x, int64_t y, int64_t width,
                                    int64_t height, int64_t player, MissionVisitor visitor);
/* Lists the player's buildings. */
const char* missionBuildingsOf(const Mission* mission, int64_t player, MissionVisitor visitor);
/* Describes the unit of the id, and tells whether it still lives. */
bool missionUnitById(const Mission* mission, int64_t id, MissionUnit* unit);
/* Gives the player's stock of the resource, counted from zero in the game's order. */
const char* missionStockOf(const Mission* mission, int64_t player, int64_t resource,
                           uint32_t* amount);
const char* missionCellAt(const Mission* mission, int64_t x, int64_t y, MissionCell* cell);

/* Finds an entity type by its name, or returns -1. */
int32_t missionFindType(const Mission* mission, const char* name);

/*
 * Creates units of a type for a player in the free cells nearest to the
 * cell, facing the angle in whole degrees, and hands over those that
 * found a free cell.
 */
const char* missionCreateUnits(Mission* mission, int64_t player, const char* type, int64_t x,
                               int64_t y, int64_t count, int64_t degrees, MissionVisitor visitor);

/*
 * Creates a building of a type for a player whose footprint has its
 * south-western cell at the cell, finished or under construction, and
 * with or without the rules of placement (worldCreateBuilding). It hands
 * over the new building, or nothing when the place is refused, which is
 * no error.
 */
const char* missionCreateBuildings(Mission* mission, int64_t player, const char* type, int64_t x,
                                   int64_t y, BuildingCreation creation, MissionVisitor visitor);

/*
 * Sends the units of the ids to the middle of the cell, or makes them
 * attack the target, as one command per owner and per COMMAND_MAX_ENTITIES
 * units. Ids of dead units are left out.
 */
const char* missionMoveUnits(Mission* mission, const uint32_t* ids, uint32_t count, int64_t x,
                             int64_t y);
const char* missionAttackWith(Mission* mission, const uint32_t* ids, uint32_t count,
                              int64_t target);

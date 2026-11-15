#include "strategy/data/luaInterface.h"
#include "strategy/mission/missionActions.h"
#include "strategy/mission/missionInternal.h"

#include "engine/script/scriptState.h"

#include <lauxlib.h>

#include <string.h>

/*
 * The Lua interface of mission scripts. The engine gives a script two
 * global tables. The table mission holds the script's state, its event
 * handlers and the functions that steer the mission; the table world holds
 * the questions about the world and the actions on it.
 *
 *   mission.state                         the table that saved games keep
 *   mission.ticksPerSecond                the tick rate of the game
 *   mission.interfaceVersion              the version of the Lua interfaces (luaInterface.h)
 *   mission.tick()                        the number of the current tick
 *   mission.random(low, high)             a whole number from low to high
 *   mission.startTimer(name, seconds)     calls mission.onTimer(name) once
 *   mission.startInterval(name, seconds)  calls mission.onInterval(name) every period
 *   mission.stopTimer(name)               stops a timer or an interval
 *   mission.watchArea(name, x, y, width, height)
 *                                         calls mission.onUnitEntersArea(name, unit); without
 *                                         a rectangle, the map's area of the name is watched
 *   mission.revealArea(name, player)      shows the map's area of the name to the player,
 *                                         counted from 1, or to every player without one,
 *                                         for good under the fog of war
 *   mission.setTitle(text)                names the mission above its objectives
 *   mission.showMessage(text, seconds)    shows a message, for six seconds by default
 *   mission.setObjective(key, text)       adds an open objective or changes its text
 *   mission.completeObjective(key)        marks an objective as done
 *   mission.failObjective(key)            marks an objective as failed
 *   mission.win(player)                   the player wins, which ends the mission
 *   mission.lose(player)                  the player loses, which ends the mission
 *   mission.playSound(path, x, y)         plays a sound file of the game folder at the
 *                                         cell, or everywhere without a cell
 *   mission.playMusic(name)               plays the piece of audio.lua's music of the name
 *   mission.playVideo(name)               plays videos/name.webm as a cut-scene, which
 *                                         holds the game until it ends or is skipped;
 *                                         the next tick calls mission.onVideoEnded(name)
 *   mission.showVideoPanel(name)          plays videos/name.webm in a frame over the map
 *
 *   world.unitsInArea(x, y, width, height, player)
 *                                         the units in the area, of one player if given
 *   world.unit(id)                        a unit or building, or nil once it is gone
 *   world.buildings(player)               the player's buildings
 *   world.resources(player)               the player's stock, by resource name
 *   world.cell(x, y)                      the terrain, resources and building of a cell
 *   world.area(name)                      the x, y, width and height of the map's area of the
 *                                         name, which the map editor placed, or nil
 *   world.createUnits(player, type, x, y, count, facing)
 *                                         new units near the cell; returns their ids
 *   world.createBuildings(player, type, x, y, options)
 *                                         a new building whose south-western cell is the
 *                                         cell; returns a list with its id, empty when the
 *                                         place is taken. options.underConstruction raises it
 *                                         from the ground as if placed, with its free unit;
 *                                         options.checkRules keeps the rules of placement
 *   world.move(units, x, y)               sends the units to the middle of the cell
 *   world.attack(units, target)           makes the units attack the target
 *
 * The script defines the handlers mission.onStart(), mission.onTimer(name),
 * mission.onInterval(name), mission.onUnitDestroyed(unit),
 * mission.onUnitEntersArea(area, unit), mission.onBuildingFinished(unit)
 * and mission.onVideoEnded(name). No tick runs while a cut-scene plays, so
 * onVideoEnded comes first on the tick after the one that asked for the
 * cut-scene, the same on every machine and in replays, whether the video
 * played to its end, was skipped or did not play at all, as in a headless
 * run; a mission that waits for a cut-scene goes on there (interface
 * version 3). Of several cut-scenes asked for on one tick, the last plays
 * and ends.
 *
 * Players count from 1, as in map.lua. Places are whole cells, counted
 * from the south-western corner, and durations are whole seconds. A unit is
 * described by a table with its id, its type's name, its owner, the cell
 * it stands in, its health in whole points and whether it is a building; a
 * destroyed unit also says whether it was sold. Lists are sequences in the
 * order of the entities' slots, so they are the same on every machine.
 */

static Mission* missionOf(lua_State* state) {
    return lua_touserdata(state, lua_upvalueindex(1));
}

/* Raises the refusal of an action as a Lua error, or returns when the action was done. */
static void refuseUnless(lua_State* state, const char* refusal) {
    if (refusal != NULL) {
        luaL_error(state, "%s", refusal);
    }
}

static void setField(lua_State* state, const char* key, lua_Integer value) {
    lua_pushinteger(state, value);
    lua_setfield(state, -2, key);
}

static void setBooleanField(lua_State* state, const char* key, bool value) {
    lua_pushboolean(state, value);
    lua_setfield(state, -2, key);
}

static void setTextField(lua_State* state, const char* key, const char* value) {
    lua_pushstring(state, value);
    lua_setfield(state, -2, key);
}

/* Pushes the table that describes a unit: its id, type, owner, cell and whether it is a building.
 */
static void pushUnit(lua_State* state, const Mission* mission, const MissionUnit* unit) {
    const World* world = missionWorld(mission);
    lua_createtable(state, 0, 8);
    setField(state, "id", unit->id);
    setTextField(state, "type", world->definitions.entityTypes[unit->type].name);
    setField(state, "owner", unit->owner);
    setField(state, "x", unit->x);
    setField(state, "y", unit->y);
    setBooleanField(state, "building", unit->building);
}

void missionPushEntity(Mission* mission, uint32_t index) {
    lua_State* state = scriptLuaState(mission->script);
    MissionUnit unit = missionDescribe(mission, index);
    pushUnit(state, mission, &unit);
    setField(state, "health", unit.health);
}

void missionPushEvent(Mission* mission, const WorldEvent* event) {
    lua_State* state = scriptLuaState(mission->script);
    MissionUnit unit = missionDescribeEvent(mission, event);
    pushUnit(state, mission, &unit);
    setBooleanField(state, "sold", unit.sold);
}

/* The list on the top of the stack that a question fills, and how long it is. */
typedef struct LuaList {
    lua_State* state;
    const Mission* mission;
    lua_Integer count;
} LuaList;

/* Appends a unit with its health to the list. */
static void appendUnit(void* context, const MissionUnit* unit) {
    LuaList* list = context;
    pushUnit(list->state, list->mission, unit);
    setField(list->state, "health", unit->health);
    lua_rawseti(list->state, -2, ++list->count);
}

/* Appends only the id of a unit to the list. */
static void appendId(void* context, const MissionUnit* unit) {
    LuaList* list = context;
    lua_pushinteger(list->state, unit->id);
    lua_rawseti(list->state, -2, ++list->count);
}

/* Reads an optional player, counted from 1, which is 0 for every player when it is missing. */
static lua_Integer optionalPlayer(lua_State* state, int argument) {
    return lua_isnoneornil(state, argument) ? 0 : luaL_checkinteger(state, argument);
}

static int missionTickNumber(lua_State* state) {
    lua_pushinteger(state, missionWorld(missionOf(state))->tick);
    return 1;
}

static int missionRandom(lua_State* state) {
    int64_t result = 0;
    refuseUnless(state, missionRandomBetween(missionOf(state), luaL_checkinteger(state, 1),
                                             luaL_checkinteger(state, 2), &result));
    lua_pushinteger(state, result);
    return 1;
}

static int missionStartTimer(lua_State* state) {
    refuseUnless(state, missionStartTimerFor(missionOf(state), luaL_checkstring(state, 1),
                                             luaL_checkinteger(state, 2), false));
    return 0;
}

static int missionStartInterval(lua_State* state) {
    refuseUnless(state, missionStartTimerFor(missionOf(state), luaL_checkstring(state, 1),
                                             luaL_checkinteger(state, 2), true));
    return 0;
}

static int missionStopTimer(lua_State* state) {
    refuseUnless(state, missionStopTimerNamed(missionOf(state), luaL_checkstring(state, 1)));
    return 0;
}

static int missionRevealArea(lua_State* state) {
    refuseUnless(state, missionRevealPlace(missionOf(state), luaL_checkstring(state, 1),
                                           optionalPlayer(state, 2)));
    return 0;
}

static int missionWatchArea(lua_State* state) {
    Mission* mission = missionOf(state);
    const char* name = luaL_checkstring(state, 1);
    if (lua_isnoneornil(state, 2)) {
        refuseUnless(state, missionWatchPlace(mission, name));
    } else {
        refuseUnless(state,
                     missionWatchRectangle(mission, name, luaL_checkinteger(state, 2),
                                           luaL_checkinteger(state, 3), luaL_checkinteger(state, 4),
                                           luaL_checkinteger(state, 5)));
    }
    return 0;
}

static int missionSetTitle(lua_State* state) {
    refuseUnless(state, missionSetTitleText(missionOf(state), luaL_checkstring(state, 1)));
    return 0;
}

static int missionShowMessage(lua_State* state) {
    /* A missing duration is the default one, which the action knows as a negative number. */
    lua_Integer seconds = lua_isnoneornil(state, 2) ? -1 : luaL_checkinteger(state, 2);
    if (!lua_isnoneornil(state, 2) && seconds < 0) {
        return luaL_error(state, "seconds must lie between 0 and a day");
    }
    refuseUnless(state,
                 missionShowMessageFor(missionOf(state), luaL_checkstring(state, 1), seconds));
    return 0;
}

static int missionSetObjective(lua_State* state) {
    refuseUnless(state, missionSetObjectiveText(missionOf(state), luaL_checkstring(state, 1),
                                                luaL_checkstring(state, 2)));
    return 0;
}

static int missionCompleteObjective(lua_State* state) {
    refuseUnless(state, missionSettleObjective(missionOf(state), luaL_checkstring(state, 1),
                                               MISSION_OBJECTIVE_DONE));
    return 0;
}

static int missionFailObjective(lua_State* state) {
    refuseUnless(state, missionSettleObjective(missionOf(state), luaL_checkstring(state, 1),
                                               MISSION_OBJECTIVE_FAILED));
    return 0;
}

static int missionWin(lua_State* state) {
    refuseUnless(state, missionDecide(missionOf(state), luaL_checkinteger(state, 1), MISSION_WON));
    return 0;
}

static int missionLose(lua_State* state) {
    refuseUnless(state, missionDecide(missionOf(state), luaL_checkinteger(state, 1), MISSION_LOST));
    return 0;
}

static int missionPlaySound(lua_State* state) {
    const char* path = luaL_checkstring(state, 1);
    bool placed = !lua_isnoneornil(state, 2);
    lua_Integer x = placed ? luaL_checkinteger(state, 2) : 0;
    lua_Integer y = placed ? luaL_checkinteger(state, 3) : 0;
    refuseUnless(state, missionPlaySoundAt(missionOf(state), path, placed, x, y));
    return 0;
}

static int missionPlayVideo(lua_State* state) {
    refuseUnless(state, missionPlayVideoNamed(missionOf(state), luaL_checkstring(state, 1)));
    return 0;
}

static int missionShowVideoPanel(lua_State* state) {
    refuseUnless(state, missionShowVideoPanelNamed(missionOf(state), luaL_checkstring(state, 1)));
    return 0;
}

static int missionPlayMusic(lua_State* state) {
    refuseUnless(state, missionPlayMusicNamed(missionOf(state), luaL_checkstring(state, 1)));
    return 0;
}

static int worldUnitsInArea(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer x = luaL_checkinteger(state, 1);
    lua_Integer y = luaL_checkinteger(state, 2);
    lua_Integer width = luaL_checkinteger(state, 3);
    lua_Integer height = luaL_checkinteger(state, 4);
    lua_Integer player = optionalPlayer(state, 5);
    lua_newtable(state);
    LuaList list = {state, mission, 0};
    refuseUnless(state, missionUnitsInRectangle(mission, x, y, width, height, player,
                                                (MissionVisitor){appendUnit, &list}));
    return 1;
}

static int worldUnit(lua_State* state) {
    Mission* mission = missionOf(state);
    MissionUnit unit = {0};
    if (!missionUnitById(mission, luaL_checkinteger(state, 1), &unit)) {
        lua_pushnil(state);
        return 1;
    }
    pushUnit(state, mission, &unit);
    setField(state, "health", unit.health);
    return 1;
}

static int worldBuildings(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer player = luaL_checkinteger(state, 1);
    lua_newtable(state);
    LuaList list = {state, mission, 0};
    refuseUnless(state, missionBuildingsOf(mission, player, (MissionVisitor){appendUnit, &list}));
    return 1;
}

static int worldResources(lua_State* state) {
    Mission* mission = missionOf(state);
    const World* world = missionWorld(mission);
    lua_Integer player = luaL_checkinteger(state, 1);
    lua_newtable(state);
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        uint32_t amount = 0;
        refuseUnless(state, missionStockOf(mission, player, resource, &amount));
        setField(state, world->definitions.resources[resource].name, amount);
    }
    return 1;
}

static int worldArea(lua_State* state) {
    const MissionPlace* place = missionFindPlace(missionOf(state), luaL_checkstring(state, 1));
    if (place == NULL) {
        lua_pushnil(state);
        return 1;
    }
    lua_pushinteger(state, place->x);
    lua_pushinteger(state, place->y);
    lua_pushinteger(state, place->width);
    lua_pushinteger(state, place->height);
    return 4;
}

static int worldCell(lua_State* state) {
    Mission* mission = missionOf(state);
    const World* world = missionWorld(mission);
    MissionCell cell = {0};
    refuseUnless(state, missionCellAt(mission, luaL_checkinteger(state, 1),
                                      luaL_checkinteger(state, 2), &cell));
    lua_createtable(state, 0, 5);
    setTextField(state, "terrain", world->definitions.terrainClasses[cell.terrainClass].name);
    setBooleanField(state, "buildable", cell.buildable);
    setBooleanField(state, "occupied", cell.occupied);
    if (cell.resource >= 0) {
        setTextField(state, "resource", world->definitions.resources[cell.resource].name);
        setField(state, "amount", cell.amount);
    }
    return 1;
}

static int worldCreateUnits(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer player = luaL_checkinteger(state, 1);
    const char* type = luaL_checkstring(state, 2);
    lua_Integer x = luaL_checkinteger(state, 3);
    lua_Integer y = luaL_checkinteger(state, 4);
    lua_Integer count = luaL_optinteger(state, 5, 1);
    lua_Integer degrees = luaL_optinteger(state, 6, 0);
    lua_newtable(state);
    LuaList list = {state, mission, 0};
    refuseUnless(state, missionCreateUnits(mission, player, type, x, y, count, degrees,
                                           (MissionVisitor){appendId, &list}));
    return 1;
}

/* Reads a boolean field of the options table at the argument, which is false when missing. */
static bool readOption(lua_State* state, int argument, const char* key) {
    if (lua_isnoneornil(state, argument)) {
        return false;
    }
    lua_getfield(state, argument, key);
    bool value = lua_toboolean(state, -1);
    lua_pop(state, 1);
    return value;
}

static int worldCreateBuildings(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer player = luaL_checkinteger(state, 1);
    const char* type = luaL_checkstring(state, 2);
    lua_Integer x = luaL_checkinteger(state, 3);
    lua_Integer y = luaL_checkinteger(state, 4);
    if (!lua_isnoneornil(state, 5)) {
        luaL_checktype(state, 5, LUA_TTABLE);
    }
    BuildingCreation creation = {
        .underConstruction = readOption(state, 5, "underConstruction"),
        .keepRules = readOption(state, 5, "checkRules"),
    };
    lua_newtable(state);
    LuaList list = {state, mission, 0};
    refuseUnless(state, missionCreateBuildings(mission, player, type, x, y, creation,
                                               (MissionVisitor){appendId, &list}));
    return 1;
}

/*
 * Reads a list of unit ids into a buffer that the state owns, so it is
 * freed even when an action raises an error. An entry that is not an id
 * raises one.
 */
static uint32_t* readIds(lua_State* state, int argument, uint32_t* count) {
    luaL_checktype(state, argument, LUA_TTABLE);
    lua_Unsigned length = lua_rawlen(state, argument);
    luaL_argcheck(state, length <= WORLD_MAX_ENTITIES, argument, "too many units");
    uint32_t* ids = lua_newuserdatauv(state, sizeof(uint32_t) * (length > 0 ? length : 1), 0);
    for (lua_Unsigned position = 1; position <= length; position++) {
        lua_rawgeti(state, argument, (lua_Integer)position);
        lua_Integer id = luaL_checkinteger(state, -1);
        luaL_argcheck(state, id > 0 && id <= (lua_Integer)UINT32_MAX, argument, "not an id");
        ids[position - 1] = (uint32_t)id;
        lua_pop(state, 1);
    }
    *count = (uint32_t)length;
    return ids;
}

static int worldMove(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer x = luaL_checkinteger(state, 2);
    lua_Integer y = luaL_checkinteger(state, 3);
    uint32_t count = 0;
    uint32_t* ids = readIds(state, 1, &count);
    refuseUnless(state, missionMoveUnits(mission, ids, count, x, y));
    return 0;
}

static int worldAttack(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer target = luaL_checkinteger(state, 2);
    luaL_argcheck(state, target > 0 && target <= (lua_Integer)UINT32_MAX, 2, "not an id");
    uint32_t count = 0;
    uint32_t* ids = readIds(state, 1, &count);
    refuseUnless(state, missionAttackWith(mission, ids, count, target));
    return 0;
}

/* Sets the functions of a table, each with the runtime as its upvalue. */
static void setFunctions(Mission* mission, const luaL_Reg* functions) {
    lua_State* state = scriptLuaState(mission->script);
    for (const luaL_Reg* entry = functions; entry->name != NULL; entry++) {
        lua_pushlightuserdata(state, mission);
        lua_pushcclosure(state, entry->func, 1);
        lua_setfield(state, -2, entry->name);
    }
}

static const luaL_Reg MISSION_FUNCTIONS[] = {
    {"tick", missionTickNumber},
    {"random", missionRandom},
    {"startTimer", missionStartTimer},
    {"startInterval", missionStartInterval},
    {"stopTimer", missionStopTimer},
    {"watchArea", missionWatchArea},
    {"revealArea", missionRevealArea},
    {"setTitle", missionSetTitle},
    {"showMessage", missionShowMessage},
    {"setObjective", missionSetObjective},
    {"completeObjective", missionCompleteObjective},
    {"failObjective", missionFailObjective},
    {"win", missionWin},
    {"lose", missionLose},
    {"playSound", missionPlaySound},
    {"playMusic", missionPlayMusic},
    {"playVideo", missionPlayVideo},
    {"showVideoPanel", missionShowVideoPanel},
    {NULL, NULL},
};

static const luaL_Reg WORLD_FUNCTIONS[] = {
    {"unitsInArea", worldUnitsInArea},
    {"unit", worldUnit},
    {"buildings", worldBuildings},
    {"resources", worldResources},
    {"cell", worldCell},
    {"area", worldArea},
    {"createUnits", worldCreateUnits},
    {"createBuildings", worldCreateBuildings},
    {"move", worldMove},
    {"attack", worldAttack},
    {NULL, NULL},
};

void missionOpenInterface(Mission* mission) {
    lua_State* state = scriptLuaState(mission->script);
    lua_newtable(state);
    setFunctions(mission, MISSION_FUNCTIONS);
    lua_newtable(state);
    lua_setfield(state, -2, "state");
    setField(state, "ticksPerSecond", mission->world->definitions.ticksPerSecond);
    setField(state, "interfaceVersion", LUA_INTERFACE_VERSION);
    lua_pushvalue(state, -1);
    mission->missionTable = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_setglobal(state, "mission");
    lua_newtable(state);
    setFunctions(mission, WORLD_FUNCTIONS);
    lua_setglobal(state, "world");
}

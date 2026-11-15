#include "strategy/data/luaInterface.h"
#include "strategy/opponent/opponentActions.h"
#include "strategy/opponent/opponentInternal.h"

#include "engine/script/scriptState.h"

#include <lauxlib.h>

#include <string.h>

/*
 * The Lua interface of computer opponents. The engine gives a script two
 * global tables. The table opponent holds the script's state, its handlers
 * and what it knows about itself; the table world holds the questions
 * about the world and the orders the script can give. An opponent never
 * changes the world itself: every order becomes a command for the next
 * tick, which the simulation checks like any player's command.
 *
 *   opponent.state                        the table that saved games keep
 *   opponent.player                       the player it plays, counted from 1
 *   opponent.difficulty                   "easy", "normal" or "hard"
 *   opponent.ticksPerSecond               the tick rate of the game
 *   opponent.interfaceVersion             the version of the Lua interfaces (luaInterface.h)
 *   opponent.tick()                       the number of the current tick
 *   opponent.random(low, high)            a whole number from low to high
 *
 *   world.mapSize()                       the width and height in cells
 *   world.explored(x, y)                  whether the player has ever seen the cell
 *   world.seen(x, y)                      whether the player sees the cell now
 *   world.typeInfo(type)                  what a type is, costs, needs and does,
 *                                         with its damage per second as firepower
 *   world.myUnits()                       the player's own units and buildings
 *   world.enemies()                       the enemy units and buildings it sees
 *   world.unit(id)                        an entity it sees, or nil
 *   world.resources()                     the player's stock, by resource name
 *   world.power()                         the power made and used
 *   world.factories()                     the player's factories and their queues
 *   world.canProduce(type)                whether a factory of the player can make it now
 *   world.findPlacement(type, x, y, reach)
 *                                         a footprint's south-western cell near (x, y), or nil
 *   world.nearestResource(x, y, resource) the nearest cell with resources left, and its amount
 *   world.threat(x, y, radius)            the enemy's damage per second around the cell
 *   world.routeDistance(type, fromX, fromY, toX, toY)
 *                                         the way's length in plain cells, or nil
 *
 *   world.produce(type)                   queues the type in a fitting factory
 *   world.place(type, x, y)               places a finished building with its footprint at (x, y)
 *   world.move(units, x, y)               sends the units to the middle of the cell
 *   world.attackMove(units, x, y)         sends the units to the cell, fighting on the way
 *                                         (interface version 2)
 *   world.attack(units, target)           makes the units attack the target
 *   world.harvest(units, x, y)            sends harvesters to the field nearest to the cell
 *   world.sell(building)                  sells a building
 *   world.repair(building)                starts or stops repairing a building
 *
 * The script defines the handlers opponent.onStart() and opponent.onThink(),
 * which runs every half second of play.
 *
 * Players count from 1 and places are whole cells, as for missions. An
 * entity is a table with its id, type, owner, cell, health and maximum
 * health in whole points and whether it is a building; the player's own
 * units also say whether they are moving and whether they have a target.
 * Lists follow the order of the entities' slots. Orders that name entities
 * of another player, or entities that are gone, are left out.
 */

static Opponent* opponentOf(lua_State* state) {
    return lua_touserdata(state, lua_upvalueindex(1));
}

/* Raises the refusal of a question or an order as a Lua error, or returns when it was done. */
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

/* Finds an entity type by its name and raises an error when there is none. */
static uint16_t checkType(lua_State* state, int argument, const Opponent* opponent) {
    int32_t type = opponentFindType(opponent, luaL_checkstring(state, argument));
    if (type < 0) {
        luaL_argerror(state, argument, "no entity type has this name");
    }
    return (uint16_t)type;
}

/* Pushes a table that describes an entity. */
static void pushUnit(lua_State* state, const World* world, const OpponentUnit* unit) {
    lua_createtable(state, 0, 10);
    setField(state, "id", unit->id);
    setTextField(state, "type", world->definitions.entityTypes[unit->type].name);
    setField(state, "owner", unit->owner);
    setField(state, "x", unit->x);
    setField(state, "y", unit->y);
    setField(state, "health", unit->health);
    setField(state, "maxHealth", unit->maxHealth);
    setBooleanField(state, "building", unit->building);
    if (unit->own) {
        setBooleanField(state, "moving", unit->moving);
        setBooleanField(state, "hasTarget", unit->hasTarget);
    }
}

/* The list on the top of the stack that a question fills, and how long it is. */
typedef struct LuaList {
    lua_State* state;
    const World* world;
    lua_Integer count;
} LuaList;

static void appendUnit(void* context, const OpponentUnit* unit) {
    LuaList* list = context;
    pushUnit(list->state, list->world, unit);
    lua_rawseti(list->state, -2, ++list->count);
}

static void appendFactory(void* context, const OpponentFactory* factory) {
    LuaList* list = context;
    lua_State* state = list->state;
    pushUnit(state, list->world, &factory->unit);
    lua_createtable(state, (int)factory->queueCount, 0);
    for (uint32_t position = 0; position < factory->queueCount; position++) {
        lua_pushstring(state, list->world->definitions.entityTypes[factory->queue[position]].name);
        lua_rawseti(state, -2, (lua_Integer)position + 1);
    }
    lua_setfield(state, -2, "queue");
    setBooleanField(state, "ready", factory->ready);
    setBooleanField(state, "primary", factory->primary);
    lua_rawseti(state, -2, ++list->count);
}

static int opponentTickNumber(lua_State* state) {
    lua_pushinteger(state, opponentWorld(opponentOf(state))->tick);
    return 1;
}

static int opponentRandom(lua_State* state) {
    int64_t result = 0;
    refuseUnless(state, opponentRandomBetween(opponentOf(state), luaL_checkinteger(state, 1),
                                              luaL_checkinteger(state, 2), &result));
    lua_pushinteger(state, result);
    return 1;
}

static int worldMapSize(lua_State* state) {
    const World* world = opponentWorld(opponentOf(state));
    lua_pushinteger(state, world->grid.width);
    lua_pushinteger(state, world->grid.height);
    return 2;
}

/*
 * Reads a coordinate of a cell from the argument. One beyond 32 bits lies
 * far off the map, so it becomes -1, which lies off the map too, rather
 * than the cell that its lower 32 bits would name.
 */
static int32_t checkCoordinate(lua_State* state, int argument) {
    lua_Integer value = luaL_checkinteger(state, argument);
    return value < INT32_MIN || value > INT32_MAX ? -1 : (int32_t)value;
}

/* Under the fog of war, whether the player has ever seen the cell; without it, always. */
static int worldExplored(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    int32_t x = checkCoordinate(state, 1);
    int32_t y = checkCoordinate(state, 2);
    lua_pushboolean(state,
                    worldCellExplored(opponentWorld(opponent), opponentPlayer(opponent), x, y));
    return 1;
}

/* Under the fog of war, whether the player sees the cell now; without it, always. */
static int worldSeen(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    int32_t x = checkCoordinate(state, 1);
    int32_t y = checkCoordinate(state, 2);
    lua_pushboolean(state, worldCellSeen(opponentWorld(opponent), opponentPlayer(opponent), x, y));
    return 1;
}

/* Pushes a list of the names of the types in the set, in the order of the definitions. */
static void pushTypeNames(lua_State* state, const World* world, EntityTypeSet types) {
    lua_newtable(state);
    lua_Integer count = 0;
    for (uint32_t type = 0; type < world->definitions.entityTypeCount; type++) {
        if (types & (EntityTypeSet)1 << type) {
            lua_pushstring(state, world->definitions.entityTypes[type].name);
            lua_rawseti(state, -2, ++count);
        }
    }
}

static int worldTypeInfo(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    const World* world = opponentWorld(opponent);
    uint16_t typeNumber = checkType(state, 1, opponent);
    const EntityDefinition* type = &world->definitions.entityTypes[typeNumber];
    uint32_t components = type->components;
    lua_createtable(state, 0, 16);
    setTextField(state, "name", type->name);
    setBooleanField(state, "building", (components & COMPONENT_BUILDING) != 0);
    setBooleanField(state, "factory", (components & COMPONENT_FACTORY) != 0);
    setBooleanField(state, "harvester", (components & COMPONENT_HARVESTER) != 0);
    setBooleanField(state, "refinery", (components & COMPONENT_REFINERY) != 0);
    setBooleanField(state, "armed", (components & COMPONENT_WEAPON) != 0);
    setBooleanField(state, "moves", (components & COMPONENT_MOVEMENT) != 0);
    setBooleanField(state, "buildable", type->buildable);
    setField(state, "health", fixedFloor(type->health.maximum));
    if (components & COMPONENT_BUILDING) {
        setField(state, "width", type->building.width);
        setField(state, "height", type->building.height);
        setField(state, "power", type->building.power);
    }
    if (components & COMPONENT_WEAPON) {
        setField(state, "range", fixedFloor(type->weapon.range));
    }
    setField(state, "firepower", worldTypeFirepower(world, typeNumber));
    lua_newtable(state);
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        setField(state, world->definitions.resources[resource].name, type->build.cost[resource]);
    }
    lua_setfield(state, -2, "cost");
    pushTypeNames(state, world, type->build.producers);
    lua_setfield(state, -2, "producedBy");
    pushTypeNames(state, world, type->build.prerequisites);
    lua_setfield(state, -2, "requires");
    return 1;
}

static int pushUnits(lua_State* state, bool own) {
    const Opponent* opponent = opponentOf(state);
    lua_newtable(state);
    LuaList list = {state, opponentWorld(opponent), 0};
    opponentListUnits(opponent, own, (OpponentVisitor){appendUnit, NULL, &list});
    return 1;
}

static int worldMyUnits(lua_State* state) {
    return pushUnits(state, true);
}

static int worldEnemies(lua_State* state) {
    return pushUnits(state, false);
}

static int worldUnit(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    OpponentUnit unit = {0};
    if (!opponentUnitById(opponent, luaL_checkinteger(state, 1), &unit)) {
        lua_pushnil(state);
    } else {
        pushUnit(state, opponentWorld(opponent), &unit);
    }
    return 1;
}

static int worldResources(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    const World* world = opponentWorld(opponent);
    lua_newtable(state);
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        setField(state, world->definitions.resources[resource].name,
                 world->players[opponentPlayer(opponent)].stock[resource]);
    }
    return 1;
}

static int worldPower(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    const PlayerEconomy* economy = &opponentWorld(opponent)->players[opponentPlayer(opponent)];
    lua_pushinteger(state, economy->powerMade);
    lua_pushinteger(state, economy->powerUsed);
    return 2;
}

static int worldFactories(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    lua_newtable(state);
    LuaList list = {state, opponentWorld(opponent), 0};
    opponentListFactories(opponent, (OpponentVisitor){NULL, appendFactory, &list});
    return 1;
}

static int worldCanProduce(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    lua_pushboolean(state, opponentCanProduce(opponent, checkType(state, 1, opponent)));
    return 1;
}

static int askPlacement(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    uint16_t type = checkType(state, 1, opponent);
    lua_Integer x = luaL_checkinteger(state, 2);
    lua_Integer y = luaL_checkinteger(state, 3);
    lua_Integer reach = luaL_optinteger(state, 4, OPPONENT_LONGEST_REACH / 2);
    bool found = false;
    int32_t footprintX = 0;
    int32_t footprintY = 0;
    refuseUnless(state, opponentFindPlacement(opponent, type, x, y, reach, &found, &footprintX,
                                              &footprintY));
    if (!found) {
        lua_pushnil(state);
        return 1;
    }
    lua_pushinteger(state, footprintX);
    lua_pushinteger(state, footprintY);
    return 2;
}

static int worldNearestResource(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    lua_Integer x = luaL_checkinteger(state, 1);
    lua_Integer y = luaL_checkinteger(state, 2);
    int32_t resource = -1;
    if (!lua_isnoneornil(state, 3)) {
        resource = opponentFindResource(opponent, luaL_checkstring(state, 3));
        luaL_argcheck(state, resource >= 0, 3, "no resource has this name");
    }
    bool found = false;
    int32_t cellX = 0;
    int32_t cellY = 0;
    uint32_t amount = 0;
    refuseUnless(
        state, opponentNearestResource(opponent, x, y, resource, &found, &cellX, &cellY, &amount));
    if (!found) {
        lua_pushnil(state);
        return 1;
    }
    lua_pushinteger(state, cellX);
    lua_pushinteger(state, cellY);
    lua_pushinteger(state, amount);
    return 3;
}

static int worldThreat(lua_State* state) {
    uint32_t threat = 0;
    refuseUnless(state, opponentThreatAt(opponentOf(state), luaL_checkinteger(state, 1),
                                         luaL_checkinteger(state, 2), luaL_checkinteger(state, 3),
                                         &threat));
    lua_pushinteger(state, threat);
    return 1;
}

static int askRouteDistance(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    uint16_t type = checkType(state, 1, opponent);
    int32_t distance = -1;
    refuseUnless(state,
                 opponentRouteDistance(opponent, type, luaL_checkinteger(state, 2),
                                       luaL_checkinteger(state, 3), luaL_checkinteger(state, 4),
                                       luaL_checkinteger(state, 5), &distance));
    if (distance < 0) {
        lua_pushnil(state);
    } else {
        lua_pushinteger(state, distance);
    }
    return 1;
}

static int worldProduce(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    lua_pushboolean(state, opponentProduce(opponent, checkType(state, 1, opponent)));
    return 1;
}

static int worldPlace(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    uint16_t type = checkType(state, 1, opponent);
    bool placed = false;
    refuseUnless(state, opponentPlace(opponent, type, luaL_checkinteger(state, 2),
                                      luaL_checkinteger(state, 3), &placed));
    lua_pushboolean(state, placed);
    return 1;
}

/*
 * Reads a list of unit ids into a buffer that the state owns, so it is
 * freed even when an order raises an error. An entry that is no id of an
 * entity is kept as 0, which names none and is left out.
 */
static uint32_t* readIds(lua_State* state, int argument, uint32_t* count) {
    luaL_checktype(state, argument, LUA_TTABLE);
    lua_Unsigned length = lua_rawlen(state, argument);
    luaL_argcheck(state, length <= WORLD_MAX_ENTITIES, argument, "too many units");
    uint32_t* ids = lua_newuserdatauv(state, sizeof(uint32_t) * (length > 0 ? length : 1), 0);
    for (lua_Unsigned position = 1; position <= length; position++) {
        lua_rawgeti(state, argument, (lua_Integer)position);
        lua_Integer id = luaL_checkinteger(state, -1);
        ids[position - 1] = id > 0 && id <= (lua_Integer)UINT32_MAX ? (uint32_t)id : 0;
        lua_pop(state, 1);
    }
    *count = (uint32_t)length;
    return ids;
}

static int worldMove(lua_State* state) {
    lua_Integer x = luaL_checkinteger(state, 2);
    lua_Integer y = luaL_checkinteger(state, 3);
    uint32_t count = 0;
    uint32_t* ids = readIds(state, 1, &count);
    refuseUnless(state, opponentMove(opponentOf(state), ids, count, x, y));
    return 0;
}

static int worldAttackMove(lua_State* state) {
    lua_Integer x = luaL_checkinteger(state, 2);
    lua_Integer y = luaL_checkinteger(state, 3);
    uint32_t count = 0;
    uint32_t* ids = readIds(state, 1, &count);
    refuseUnless(state, opponentAttackMove(opponentOf(state), ids, count, x, y));
    return 0;
}

static int worldAttack(lua_State* state) {
    lua_Integer target = luaL_checkinteger(state, 2);
    uint32_t count = 0;
    uint32_t* ids = readIds(state, 1, &count);
    opponentAttack(opponentOf(state), ids, count, target);
    return 0;
}

static int worldHarvest(lua_State* state) {
    lua_Integer x = luaL_checkinteger(state, 2);
    lua_Integer y = luaL_checkinteger(state, 3);
    uint32_t count = 0;
    uint32_t* ids = readIds(state, 1, &count);
    refuseUnless(state, opponentHarvest(opponentOf(state), ids, count, x, y));
    return 0;
}

static int worldSell(lua_State* state) {
    opponentSell(opponentOf(state), luaL_checkinteger(state, 1));
    return 0;
}

static int worldRepair(lua_State* state) {
    opponentRepair(opponentOf(state), luaL_checkinteger(state, 1));
    return 0;
}

/* Sets the functions of a table, each with the runtime as its upvalue. */
static void setFunctions(Opponent* opponent, const luaL_Reg* functions) {
    lua_State* state = scriptLuaState(opponent->script);
    for (const luaL_Reg* entry = functions; entry->name != NULL; entry++) {
        lua_pushlightuserdata(state, opponent);
        lua_pushcclosure(state, entry->func, 1);
        lua_setfield(state, -2, entry->name);
    }
}

static const luaL_Reg OPPONENT_FUNCTIONS[] = {
    {"tick", opponentTickNumber},
    {"random", opponentRandom},
    {NULL, NULL},
};

static const luaL_Reg WORLD_FUNCTIONS[] = {
    {"mapSize", worldMapSize},
    {"explored", worldExplored},
    {"seen", worldSeen},
    {"typeInfo", worldTypeInfo},
    {"myUnits", worldMyUnits},
    {"enemies", worldEnemies},
    {"unit", worldUnit},
    {"resources", worldResources},
    {"power", worldPower},
    {"factories", worldFactories},
    {"canProduce", worldCanProduce},
    {"findPlacement", askPlacement},
    {"nearestResource", worldNearestResource},
    {"threat", worldThreat},
    {"routeDistance", askRouteDistance},
    {"produce", worldProduce},
    {"place", worldPlace},
    {"move", worldMove},
    {"attackMove", worldAttackMove},
    {"attack", worldAttack},
    {"harvest", worldHarvest},
    {"sell", worldSell},
    {"repair", worldRepair},
    {NULL, NULL},
};

void opponentOpenInterface(Opponent* opponent) {
    lua_State* state = scriptLuaState(opponent->script);
    lua_newtable(state);
    setFunctions(opponent, OPPONENT_FUNCTIONS);
    lua_newtable(state);
    lua_setfield(state, -2, "state");
    setField(state, "player", opponent->player + 1);
    setTextField(state, "difficulty", opponentDifficultyName(opponent->difficulty));
    setField(state, "ticksPerSecond", opponent->world->definitions.ticksPerSecond);
    setField(state, "interfaceVersion", LUA_INTERFACE_VERSION);
    lua_pushvalue(state, -1);
    opponent->opponentTable = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_setglobal(state, "opponent");
    lua_newtable(state);
    setFunctions(opponent, WORLD_FUNCTIONS);
    lua_setglobal(state, "world");
}

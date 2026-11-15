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

enum {
    /* A placement is searched at most this many rings of cells around its middle. */
    LONGEST_REACH = 32,
    /* A route distance gives up after this many cells, so a question cannot take long. */
    ROUTE_BUDGET = 40000,
};

static Opponent* opponentOf(lua_State* state) {
    return lua_touserdata(state, lua_upvalueindex(1));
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

/* Reads a cell coordinate, which must lie within the size of the map. */
static int32_t checkCoordinate(lua_State* state, int argument, uint32_t edge) {
    lua_Integer value = luaL_checkinteger(state, argument);
    luaL_argcheck(state, value >= 0 && value < (lua_Integer)edge, argument,
                  "the cell lies outside the map");
    return (int32_t)value;
}

/* Finds an entity type by its name and raises an error when there is none. */
static uint16_t checkType(lua_State* state, int argument, const World* world) {
    const char* name = luaL_checkstring(state, argument);
    for (uint32_t type = 0; type < world->definitions.entityTypeCount; type++) {
        if (strcmp(world->definitions.entityTypes[type].name, name) == 0) {
            return (uint16_t)type;
        }
    }
    luaL_argerror(state, argument, "no entity type has this name");
    return 0;
}

/* Returns the record of a live entity in the slot that is not dying, or NULL. */
static const EntityRecord* livingRecord(const World* world, uint32_t index) {
    const EntityRecord* record = poolGet(&world->entities, poolHandleAt(&world->entities, index));
    return record != NULL && !record->dying ? record : NULL;
}

/* Returns the slot of a live entity that the player sees, or -1. */
static int32_t visibleEntity(const Opponent* opponent, lua_Integer id) {
    if (id <= 0 || id > (lua_Integer)UINT32_MAX) {
        return -1;
    }
    Handle handle = {(uint32_t)id};
    const EntityRecord* record = worldEntity(opponent->world, handle);
    uint32_t index = handleIndex(handle);
    bool seen = record != NULL && !record->dying && entitySetHas(&opponent->visible, index);
    return seen ? (int32_t)index : -1;
}

/* Pushes a table that describes the entity in the slot. */
static void pushEntity(const Opponent* opponent, lua_State* state, uint32_t index) {
    const World* world = opponent->world;
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
    lua_createtable(state, 0, 10);
    setField(state, "id", poolHandleAt(&world->entities, index).value);
    setTextField(state, "type", type->name);
    setField(state, "owner", world->owners[index] + 1);
    setField(state, "x", fixedFloor(world->positions[index].x));
    setField(state, "y", fixedFloor(world->positions[index].y));
    setField(state, "health", fixedFloor(world->healths[index]));
    setField(state, "maxHealth", fixedFloor(type->health.maximum));
    setBooleanField(state, "building", (type->components & COMPONENT_BUILDING) != 0);
    if (world->owners[index] == opponent->player) {
        setBooleanField(state, "moving", world->movements[index].state != MOVEMENT_IDLE);
        setBooleanField(state, "hasTarget",
                        worldEntity(world, world->weapons[index].target) != NULL);
    }
}

/* Pushes the list of live entities that the filter accepts, in the order of their slots. */
static void pushEntities(Opponent* opponent, lua_State* state, bool own) {
    const World* world = opponent->world;
    lua_newtable(state);
    lua_Integer count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (livingRecord(world, index) == NULL ||
            (world->owners[index] == opponent->player) != own ||
            (!own && !entitySetHas(&opponent->visible, index))) {
            continue;
        }
        pushEntity(opponent, state, index);
        lua_rawseti(state, -2, ++count);
    }
}

static int opponentTickNumber(lua_State* state) {
    lua_pushinteger(state, opponentOf(state)->world->tick);
    return 1;
}

static int opponentRandom(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    lua_Integer low = luaL_checkinteger(state, 1);
    lua_Integer high = luaL_checkinteger(state, 2);
    luaL_argcheck(state, low <= high && high - low < (lua_Integer)UINT32_MAX, 2,
                  "the range must hold from 1 to 4294967295 numbers");
    uint32_t offset = randomBelow(&opponent->random, (uint32_t)(high - low + 1));
    lua_pushinteger(state, low + (lua_Integer)offset);
    return 1;
}

static int worldMapSize(lua_State* state) {
    const World* world = opponentOf(state)->world;
    lua_pushinteger(state, world->grid.width);
    lua_pushinteger(state, world->grid.height);
    return 2;
}

/* Under the fog of war, whether the player has ever seen the cell; without it, always. */
static int worldExplored(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    lua_Integer x = luaL_checkinteger(state, 1);
    lua_Integer y = luaL_checkinteger(state, 2);
    lua_pushboolean(state,
                    worldCellExplored(opponent->world, opponent->player, (int32_t)x, (int32_t)y));
    return 1;
}

/* Under the fog of war, whether the player sees the cell now; without it, always. */
static int worldSeen(lua_State* state) {
    const Opponent* opponent = opponentOf(state);
    lua_Integer x = luaL_checkinteger(state, 1);
    lua_Integer y = luaL_checkinteger(state, 2);
    lua_pushboolean(state,
                    worldCellSeen(opponent->world, opponent->player, (int32_t)x, (int32_t)y));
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
    const World* world = opponentOf(state)->world;
    uint16_t typeNumber = checkType(state, 1, world);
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

static int worldMyUnits(lua_State* state) {
    pushEntities(opponentOf(state), state, true);
    return 1;
}

static int worldEnemies(lua_State* state) {
    pushEntities(opponentOf(state), state, false);
    return 1;
}

static int worldUnit(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    int32_t index = visibleEntity(opponent, luaL_checkinteger(state, 1));
    if (index < 0) {
        lua_pushnil(state);
    } else {
        pushEntity(opponent, state, (uint32_t)index);
    }
    return 1;
}

static int worldResources(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    lua_newtable(state);
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        setField(state, world->definitions.resources[resource].name,
                 world->players[opponent->player].stock[resource]);
    }
    return 1;
}

static int worldPower(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const PlayerEconomy* economy = &opponent->world->players[opponent->player];
    lua_pushinteger(state, economy->powerMade);
    lua_pushinteger(state, economy->powerUsed);
    return 2;
}

/* Tells whether the slot holds a live factory of the player. */
static bool isOwnFactory(const Opponent* opponent, uint32_t index) {
    const EntityRecord* record = livingRecord(opponent->world, index);
    return record != NULL && (record->components & COMPONENT_FACTORY) &&
           opponent->world->owners[index] == opponent->player;
}

static int worldFactories(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    lua_newtable(state);
    lua_Integer count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (!isOwnFactory(opponent, index)) {
            continue;
        }
        const Factory* factory = &world->factories[index];
        pushEntity(opponent, state, index);
        lua_createtable(state, factory->queueCount, 0);
        for (uint32_t position = 0; position < factory->queueCount; position++) {
            lua_pushstring(state, world->definitions.entityTypes[factory->queue[position]].name);
            lua_rawseti(state, -2, (lua_Integer)position + 1);
        }
        lua_setfield(state, -2, "queue");
        setBooleanField(state, "ready", factory->ready);
        setBooleanField(state, "primary", factory->primary);
        lua_rawseti(state, -2, ++count);
    }
    return 1;
}

/* Tells whether the factory in the slot can take an order of the type now, as the simulation
 * checks. */
static bool factoryCanTake(const Opponent* opponent, uint32_t index, uint16_t entityType) {
    const World* world = opponent->world;
    const EntityDefinition* type = &world->definitions.entityTypes[entityType];
    const EntityDefinition* factoryType =
        &world->definitions.entityTypes[world->entityTypes[index]];
    EntityTypeSet needed = type->build.prerequisites;
    return type->buildable &&
           (type->build.producers & (EntityTypeSet)1 << world->entityTypes[index]) &&
           (world->players[opponent->player].buildings & needed) == needed &&
           world->factories[index].queueCount < factoryType->factory.queueLength;
}

/*
 * Returns the factory that an order of the type goes to: the primary one
 * of its kind that can take it, or else the one with the fewest orders, as
 * the interface chooses for the local player; -1 when none can.
 */
static int32_t chooseFactory(const Opponent* opponent, uint16_t entityType) {
    int32_t chosen = -1;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (!isOwnFactory(opponent, index) || !factoryCanTake(opponent, index, entityType)) {
            continue;
        }
        const Factory* factory = &opponent->world->factories[index];
        if (factory->primary) {
            return (int32_t)index;
        }
        if (chosen < 0 || factory->queueCount < opponent->world->factories[chosen].queueCount) {
            chosen = (int32_t)index;
        }
    }
    return chosen;
}

static int worldCanProduce(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    lua_pushboolean(state, chooseFactory(opponent, checkType(state, 1, opponent->world)) >= 0);
    return 1;
}

static int askPlacement(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    uint16_t type = checkType(state, 1, world);
    int32_t x = checkCoordinate(state, 2, world->grid.width);
    int32_t y = checkCoordinate(state, 3, world->grid.height);
    lua_Integer reach = luaL_optinteger(state, 4, LONGEST_REACH / 2);
    luaL_argcheck(state, reach >= 0 && reach <= LONGEST_REACH, 4, "the reach is from 0 to 32");
    int32_t footprintX = 0;
    int32_t footprintY = 0;
    if (!worldFindPlacement(world, opponent->player, type, x, y, (uint32_t)reach, &footprintX,
                            &footprintY)) {
        lua_pushnil(state);
        return 1;
    }
    lua_pushinteger(state, footprintX);
    lua_pushinteger(state, footprintY);
    return 2;
}

/* Finds a resource type by its name and raises an error when there is none. */
static int32_t checkResource(lua_State* state, int argument, const World* world) {
    const char* name = luaL_checkstring(state, argument);
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        if (strcmp(world->definitions.resources[resource].name, name) == 0) {
            return (int32_t)resource;
        }
    }
    luaL_argerror(state, argument, "no resource has this name");
    return -1;
}

static int worldNearestResource(lua_State* state) {
    const World* world = opponentOf(state)->world;
    int32_t x = checkCoordinate(state, 1, world->grid.width);
    int32_t y = checkCoordinate(state, 2, world->grid.height);
    int32_t resource = lua_isnoneornil(state, 3) ? -1 : checkResource(state, 3, world);
    WorldPosition point = {fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
    int32_t field = worldNearestField(world, resource, point);
    if (field < 0) {
        lua_pushnil(state);
        return 1;
    }
    uint32_t cell = world->resources.cells[field];
    lua_pushinteger(state, cell % world->grid.width);
    lua_pushinteger(state, cell / world->grid.width);
    lua_pushinteger(state, world->resources.amounts[field]);
    return 3;
}

static int worldThreat(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    int32_t x = checkCoordinate(state, 1, world->grid.width);
    int32_t y = checkCoordinate(state, 2, world->grid.height);
    lua_Integer radius = luaL_checkinteger(state, 3);
    luaL_argcheck(state, radius >= 0 && radius <= (lua_Integer)world->grid.width, 3,
                  "the radius must lie within the map");
    if (!opponent->threatsBuilt) {
        threatMapBuild(&opponent->threats, world, opponent->player, &opponent->visible);
        opponent->threatsBuilt = true;
    }
    lua_pushinteger(state, threatMapAt(&opponent->threats, x, y, (uint32_t)radius));
    return 1;
}

static int askRouteDistance(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    const EntityDefinition* type = &world->definitions.entityTypes[checkType(state, 1, world)];
    luaL_argcheck(state, (type->components & COMPONENT_MOVEMENT) != 0, 1,
                  "the type must name a unit that moves");
    uint32_t from = gridCell(&world->grid, checkCoordinate(state, 2, world->grid.width),
                             checkCoordinate(state, 3, world->grid.height));
    uint32_t to = gridCell(&world->grid, checkCoordinate(state, 4, world->grid.width),
                           checkCoordinate(state, 5, world->grid.height));
    int32_t distance = worldRouteDistance(world, &opponent->finder, type->movement.movementClass,
                                          from, to, ROUTE_BUDGET);
    if (distance < 0) {
        lua_pushnil(state);
    } else {
        lua_pushinteger(state, distance);
    }
    return 1;
}

static int worldProduce(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    uint16_t type = checkType(state, 1, opponent->world);
    int32_t factory = chooseFactory(opponent, type);
    if (factory >= 0) {
        Command command = {.type = COMMAND_PRODUCE, .parameter = type, .entityCount = 1};
        command.entities[0] = poolHandleAt(&opponent->world->entities, (uint32_t)factory);
        opponentGive(opponent, command);
    }
    lua_pushboolean(state, factory >= 0);
    return 1;
}

/* Places the finished building of the type that waits in one of the player's factories. */
static int worldPlace(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    uint16_t type = checkType(state, 1, world);
    int32_t x = checkCoordinate(state, 2, world->grid.width);
    int32_t y = checkCoordinate(state, 3, world->grid.height);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const Factory* factory = &world->factories[index];
        if (isOwnFactory(opponent, index) && factory->ready && factory->queueCount > 0 &&
            factory->queue[0] == type) {
            Command command = {
                .type = COMMAND_PLACE,
                .parameter = type,
                .targetPosition = worldFootprintCentre(world, type, x, y),
                .entityCount = 1,
            };
            command.entities[0] = poolHandleAt(&world->entities, index);
            opponentGive(opponent, command);
            lua_pushboolean(state, true);
            return 1;
        }
    }
    lua_pushboolean(state, false);
    return 1;
}

/*
 * Reads a list of unit ids and gives the order to the player's own units
 * among them, as one command per COMMAND_MAX_ENTITIES units.
 */
static void orderUnits(lua_State* state, int argument, Command order) {
    Opponent* opponent = opponentOf(state);
    const World* world = opponent->world;
    luaL_checktype(state, argument, LUA_TTABLE);
    lua_Integer length = (lua_Integer)lua_rawlen(state, argument);
    order.entityCount = 0;
    for (lua_Integer position = 1; position <= length; position++) {
        lua_rawgeti(state, argument, position);
        lua_Integer id = luaL_checkinteger(state, -1);
        lua_pop(state, 1);
        int32_t index = visibleEntity(opponent, id);
        if (index < 0 || world->owners[index] != opponent->player) {
            continue;
        }
        order.entities[order.entityCount++] = poolHandleAt(&world->entities, (uint32_t)index);
        if (order.entityCount == COMMAND_MAX_ENTITIES) {
            opponentGive(opponent, order);
            order.entityCount = 0;
        }
    }
    if (order.entityCount > 0) {
        opponentGive(opponent, order);
    }
}

static WorldPosition cellMiddle(lua_State* state, int argument, const World* world) {
    int32_t x = checkCoordinate(state, argument, world->grid.width);
    int32_t y = checkCoordinate(state, argument + 1, world->grid.height);
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}

static int worldMove(lua_State* state) {
    Command order = {.type = COMMAND_MOVE,
                     .targetPosition = cellMiddle(state, 2, opponentOf(state)->world)};
    orderUnits(state, 1, order);
    return 0;
}

static int worldAttack(lua_State* state) {
    Opponent* opponent = opponentOf(state);
    int32_t target = visibleEntity(opponent, luaL_checkinteger(state, 2));
    if (target >= 0) {
        Command order = {.type = COMMAND_ATTACK,
                         .targetEntity =
                             poolHandleAt(&opponent->world->entities, (uint32_t)target)};
        orderUnits(state, 1, order);
    }
    return 0;
}

static int worldHarvest(lua_State* state) {
    Command order = {
        .type = COMMAND_USE_ABILITY,
        .parameter = ABILITY_HARVEST,
        .targetPosition = cellMiddle(state, 2, opponentOf(state)->world),
    };
    orderUnits(state, 1, order);
    return 0;
}

/* Gives an order that names one of the player's own buildings. */
static void orderBuilding(lua_State* state, CommandType type) {
    Opponent* opponent = opponentOf(state);
    int32_t index = visibleEntity(opponent, luaL_checkinteger(state, 1));
    if (index >= 0 && opponent->world->owners[index] == opponent->player) {
        Command command = {.type = (uint8_t)type, .entityCount = 1};
        command.entities[0] = poolHandleAt(&opponent->world->entities, (uint32_t)index);
        opponentGive(opponent, command);
    }
}

static int worldSell(lua_State* state) {
    orderBuilding(state, COMMAND_SELL);
    return 0;
}

static int worldRepair(lua_State* state) {
    orderBuilding(state, COMMAND_REPAIR);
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
    lua_pushvalue(state, -1);
    opponent->opponentTable = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_setglobal(state, "opponent");
    lua_newtable(state);
    setFunctions(opponent, WORLD_FUNCTIONS);
    lua_setglobal(state, "world");
}

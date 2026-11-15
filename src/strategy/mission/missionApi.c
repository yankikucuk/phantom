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
 *                                         holds the game until it ends or is skipped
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
 *   world.move(units, x, y)               sends the units to the middle of the cell
 *   world.attack(units, target)           makes the units attack the target
 *
 * The script defines the handlers mission.onStart(), mission.onTimer(name),
 * mission.onInterval(name), mission.onUnitDestroyed(unit),
 * mission.onUnitEntersArea(area, unit) and mission.onBuildingFinished(unit).
 *
 * Players count from 1, as in map.lua. Places are whole cells, counted
 * from the south-western corner, and durations are whole seconds. A unit is
 * described by a table with its id, its type's name, its owner, the cell
 * it stands in, its health in whole points and whether it is a building; a
 * destroyed unit also says whether it was sold. Lists are sequences in the
 * order of the entities' slots, so they are the same on every machine.
 */

enum {
    /* A message shows this long when the script gives no duration. */
    DEFAULT_MESSAGE_SECONDS = 6,
    /* Durations reach at most a day of play, which keeps every tick count in range. */
    LONGEST_SECONDS = 86400,
    /* A single call creates at most this many units. */
    LARGEST_GROUP = 64,
    DEGREES_PER_TURN = 360,
};

static Mission* missionOf(lua_State* state) {
    return lua_touserdata(state, lua_upvalueindex(1));
}

/* Reads a player's number, counted from 1, and returns it counted from 0. */
static uint8_t checkPlayer(lua_State* state, int argument, const Mission* mission) {
    lua_Integer player = luaL_checkinteger(state, argument);
    if (player < 1 || player > (lua_Integer)mission->world->playerCount ||
        player > WORLD_MAX_PLAYERS) {
        /* The error never returns; the zero only satisfies the compiler. */
        luaL_argerror(state, argument, "the player does not exist");
        return 0;
    }
    return (uint8_t)(player - 1);
}

/* Reads a whole number of seconds and returns it in ticks. */
static uint32_t checkSeconds(lua_State* state, int argument, const Mission* mission) {
    lua_Integer seconds = luaL_checkinteger(state, argument);
    luaL_argcheck(state, seconds >= 0 && seconds <= LONGEST_SECONDS, argument,
                  "seconds must lie between 0 and a day");
    return (uint32_t)seconds * mission->world->definitions.ticksPerSecond;
}

/* Reads a cell coordinate, which must lie within the size of the map. */
static int32_t checkCoordinate(lua_State* state, int argument, uint32_t edge) {
    lua_Integer value = luaL_checkinteger(state, argument);
    luaL_argcheck(state, value >= 0 && value < (lua_Integer)edge, argument,
                  "the cell lies outside the map");
    return (int32_t)value;
}

/* Reads a name, such as the name of a timer or an area, which must fit its capacity. */
static const char* checkName(lua_State* state, int argument) {
    size_t length = 0;
    const char* name = luaL_checklstring(state, argument, &length);
    luaL_argcheck(state, length > 0 && length < MISSION_NAME_CAPACITY, argument,
                  "a name must have from 1 to 31 bytes");
    return name;
}

/* Reads the id of an entity and returns its slot, or -1 when the entity no longer lives. */
static int32_t checkEntity(lua_State* state, int argument, const Mission* mission) {
    lua_Integer id = luaL_checkinteger(state, argument);
    luaL_argcheck(state, id > 0 && id <= (lua_Integer)UINT32_MAX, argument, "not an id");
    Handle handle = {(uint32_t)id};
    const EntityRecord* record = worldEntity(mission->world, handle);
    return record == NULL || record->dying ? -1 : (int32_t)handleIndex(handle);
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

/* Pushes the fields that every description of an entity has. */
static void pushDescription(Mission* mission, Handle entity, uint16_t entityType, uint8_t owner,
                            WorldPosition position) {
    lua_State* state = scriptLuaState(mission->script);
    const EntityDefinition* type = &mission->world->definitions.entityTypes[entityType];
    lua_createtable(state, 0, 8);
    setField(state, "id", entity.value);
    setTextField(state, "type", type->name);
    setField(state, "owner", owner + 1);
    setField(state, "x", fixedFloor(position.x));
    setField(state, "y", fixedFloor(position.y));
    setBooleanField(state, "building", (type->components & COMPONENT_BUILDING) != 0);
}

void missionPushEntity(Mission* mission, uint32_t index) {
    const World* world = mission->world;
    pushDescription(mission, poolHandleAt(&world->entities, index), world->entityTypes[index],
                    world->owners[index], world->positions[index]);
    setField(scriptLuaState(mission->script), "health", fixedFloor(world->healths[index]));
}

void missionPushEvent(Mission* mission, const WorldEvent* event) {
    pushDescription(mission, event->entity, event->entityType, event->owner, event->position);
    setBooleanField(scriptLuaState(mission->script), "sold", event->sold);
}

static int missionTickNumber(lua_State* state) {
    lua_pushinteger(state, missionOf(state)->world->tick);
    return 1;
}

static int missionRandom(lua_State* state) {
    Mission* mission = missionOf(state);
    lua_Integer low = luaL_checkinteger(state, 1);
    lua_Integer high = luaL_checkinteger(state, 2);
    luaL_argcheck(state, low <= high && high - low < (lua_Integer)UINT32_MAX, 2,
                  "the range must hold from 1 to 4294967295 numbers");
    uint32_t offset = randomBelow(&mission->random, (uint32_t)(high - low + 1));
    lua_pushinteger(state, low + (lua_Integer)offset);
    return 1;
}

/* Starts a timer, or an interval when the period is not zero, replacing one of the same name. */
static void startTimer(lua_State* state, uint32_t period) {
    Mission* mission = missionOf(state);
    const char* name = checkName(state, 1);
    uint32_t delay = checkSeconds(state, 2, mission);
    luaL_argcheck(state, period == 0 || delay > 0, 2, "an interval needs at least one second");
    uint32_t slot = 0;
    while (slot < mission->timerCount && strcmp(mission->timers[slot].name, name) != 0) {
        slot++;
    }
    if (slot == MISSION_MAX_TIMERS) {
        luaL_error(state, "a mission runs at most %d timers at once", MISSION_MAX_TIMERS);
    }
    MissionTimer* timer = &mission->timers[slot];
    missionCopyText(timer->name, sizeof timer->name, name);
    timer->dueTick = mission->world->tick + (delay > 0 ? delay : 1);
    timer->period = period > 0 ? delay : 0;
    mission->timerCount += slot == mission->timerCount;
}

static int missionStartTimer(lua_State* state) {
    startTimer(state, 0);
    return 0;
}

static int missionStartInterval(lua_State* state) {
    startTimer(state, 1);
    return 0;
}

static int missionStopTimer(lua_State* state) {
    Mission* mission = missionOf(state);
    const char* name = checkName(state, 1);
    uint32_t kept = 0;
    for (uint32_t slot = 0; slot < mission->timerCount; slot++) {
        if (strcmp(mission->timers[slot].name, name) != 0) {
            mission->timers[kept++] = mission->timers[slot];
        }
    }
    mission->timerCount = kept;
    return 0;
}

/* Watches an area of cells, replacing one of the same name, which forgets who stood inside. */
/* Returns the map's area of the name, or NULL. */
static const MissionPlace* findPlace(const Mission* mission, const char* name) {
    for (uint32_t number = 0; number < mission->placeCount; number++) {
        if (strcmp(mission->places[number].name, name) == 0) {
            return &mission->places[number];
        }
    }
    return NULL;
}

static int missionRevealArea(lua_State* state) {
    Mission* mission = missionOf(state);
    const MissionPlace* place = findPlace(mission, luaL_checkstring(state, 1));
    luaL_argcheck(state, place != NULL, 1, "the map has no area of this name");
    uint8_t player = WORLD_MAX_PLAYERS;
    if (!lua_isnoneornil(state, 2)) {
        lua_Integer number = luaL_checkinteger(state, 2);
        luaL_argcheck(state, number >= 1 && number <= (lua_Integer)mission->world->playerCount, 2,
                      "the map has no such player");
        player = (uint8_t)(number - 1);
    }
    worldReveal(mission->world, player, place->x, place->y, place->width, place->height);
    return 0;
}

static int missionWatchArea(lua_State* state) {
    Mission* mission = missionOf(state);
    const char* name = checkName(state, 1);
    MissionArea area = {0};
    if (lua_isnoneornil(state, 2)) {
        const MissionPlace* place = findPlace(mission, name);
        luaL_argcheck(state, place != NULL, 1, "the map has no area of this name");
        area = (MissionArea){
            .x = place->x, .y = place->y, .width = place->width, .height = place->height};
    } else {
        area = (MissionArea){
            .x = checkCoordinate(state, 2, mission->world->grid.width),
            .y = checkCoordinate(state, 3, mission->world->grid.height),
            .width = (int32_t)luaL_checkinteger(state, 4),
            .height = (int32_t)luaL_checkinteger(state, 5),
        };
    }
    luaL_argcheck(state, area.width > 0 && area.height > 0, 4, "an area needs a size");
    missionCopyText(area.name, sizeof area.name, name);
    uint32_t slot = 0;
    while (slot < mission->areaCount && strcmp(mission->areas[slot].name, name) != 0) {
        slot++;
    }
    if (slot == MISSION_MAX_AREAS) {
        return luaL_error(state, "a mission watches at most %d areas", MISSION_MAX_AREAS);
    }
    mission->areas[slot] = area;
    mission->areaCount += slot == mission->areaCount;
    return 0;
}

static int missionSetTitle(lua_State* state) {
    Mission* mission = missionOf(state);
    missionCopyText(mission->status.title, sizeof mission->status.title,
                    luaL_checkstring(state, 1));
    return 0;
}

/* Adds a message as the newest, and lets the oldest give way when the list is full. */
static int missionShowMessage(lua_State* state) {
    Mission* mission = missionOf(state);
    const char* text = luaL_checkstring(state, 1);
    uint32_t duration = DEFAULT_MESSAGE_SECONDS * mission->world->definitions.ticksPerSecond;
    if (!lua_isnoneornil(state, 2)) {
        duration = checkSeconds(state, 2, mission);
    }
    MissionStatus* status = &mission->status;
    if (status->messageCount == MISSION_MAX_MESSAGES) {
        memmove(&status->messages[0], &status->messages[1],
                sizeof status->messages[0] * (MISSION_MAX_MESSAGES - 1));
        status->messageCount--;
    }
    MissionMessage* message = &status->messages[status->messageCount++];
    missionCopyText(message->text, sizeof message->text, text);
    message->shownTick = mission->world->tick;
    message->endTick = mission->world->tick + duration;
    return 0;
}

/* Finds the objective of the key, or returns NULL. */
static MissionObjective* findObjective(Mission* mission, const char* key) {
    for (uint32_t number = 0; number < mission->status.objectiveCount; number++) {
        if (strcmp(mission->status.objectives[number].key, key) == 0) {
            return &mission->status.objectives[number];
        }
    }
    return NULL;
}

static int missionSetObjective(lua_State* state) {
    Mission* mission = missionOf(state);
    const char* key = checkName(state, 1);
    const char* text = luaL_checkstring(state, 2);
    MissionObjective* objective = findObjective(mission, key);
    if (objective == NULL) {
        if (mission->status.objectiveCount == MISSION_MAX_OBJECTIVES) {
            return luaL_error(state, "a mission has at most %d objectives", MISSION_MAX_OBJECTIVES);
        }
        objective = &mission->status.objectives[mission->status.objectiveCount++];
        *objective = (MissionObjective){.state = MISSION_OBJECTIVE_OPEN};
        missionCopyText(objective->key, sizeof objective->key, key);
    }
    missionCopyText(objective->text, sizeof objective->text, text);
    return 0;
}

static void settleObjective(lua_State* state, MissionObjectiveState settled) {
    MissionObjective* objective = findObjective(missionOf(state), checkName(state, 1));
    if (objective == NULL) {
        luaL_argerror(state, 1, "the objective does not exist");
        return;
    }
    objective->state = (uint8_t)settled;
}

static int missionCompleteObjective(lua_State* state) {
    settleObjective(state, MISSION_OBJECTIVE_DONE);
    return 0;
}

static int missionFailObjective(lua_State* state) {
    settleObjective(state, MISSION_OBJECTIVE_FAILED);
    return 0;
}

/* Decides the outcome of a player, unless it is already decided, and ends the mission. */
static void decide(lua_State* state, MissionOutcome outcome) {
    Mission* mission = missionOf(state);
    uint8_t player = checkPlayer(state, 1, mission);
    if (mission->status.outcomes[player] == MISSION_UNDECIDED) {
        mission->status.outcomes[player] = (uint8_t)outcome;
    }
    mission->status.over = true;
}

static int missionWin(lua_State* state) {
    decide(state, MISSION_WON);
    return 0;
}

static int missionLose(lua_State* state) {
    decide(state, MISSION_LOST);
    return 0;
}

/*
 * Asks the audio for a sound on this tick. The simulation never hears it,
 * so it cannot change the game; a sound for which the tick has no room is
 * dropped.
 */
static int missionPlaySound(lua_State* state) {
    Mission* mission = missionOf(state);
    size_t length = 0;
    const char* path = luaL_checklstring(state, 1, &length);
    luaL_argcheck(state,
                  length > 0 && length < MISSION_PATH_CAPACITY && path[0] != '/' &&
                      path[0] != '\\' && strstr(path, "..") == NULL && strchr(path, ':') == NULL,
                  1, "the path must lie inside the game folder");
    MissionStatus* status = &mission->status;
    if (status->soundTick != mission->world->tick) {
        status->soundTick = mission->world->tick;
        status->soundCount = 0;
    }
    if (status->soundCount == MISSION_MAX_SOUNDS) {
        return 0;
    }
    MissionSound* sound = &status->sounds[status->soundCount];
    *sound = (MissionSound){0};
    if (!lua_isnoneornil(state, 2)) {
        sound->placed = true;
        sound->x = checkCoordinate(state, 2, mission->world->grid.width);
        sound->y = checkCoordinate(state, 3, mission->world->grid.height);
    }
    missionCopyText(sound->path, sizeof sound->path, path);
    status->soundCount++;
    return 0;
}

/* Reads the name of a video, which may only hold letters and digits, so it stays in its folder. */
static const char* checkVideoName(lua_State* state, int argument) {
    const char* name = checkName(state, argument);
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        luaL_argcheck(state, plain, argument, "a video's name may only hold letters and digits");
    }
    return name;
}

static int missionPlayVideo(lua_State* state) {
    Mission* mission = missionOf(state);
    missionCopyText(mission->status.cutscene, sizeof mission->status.cutscene,
                    checkVideoName(state, 1));
    mission->status.cutsceneTick = mission->world->tick;
    return 0;
}

static int missionShowVideoPanel(lua_State* state) {
    Mission* mission = missionOf(state);
    missionCopyText(mission->status.panelVideo, sizeof mission->status.panelVideo,
                    checkVideoName(state, 1));
    mission->status.panelVideoTick = mission->world->tick;
    return 0;
}

static int missionPlayMusic(lua_State* state) {
    Mission* mission = missionOf(state);
    missionCopyText(mission->status.music, sizeof mission->status.music, checkName(state, 1));
    return 0;
}

/* Returns the record of a live entity in the slot that is not dying, or NULL. */
static const EntityRecord* livingRecord(const World* world, uint32_t index) {
    const EntityRecord* record = poolGet(&world->entities, poolHandleAt(&world->entities, index));
    return record != NULL && !record->dying ? record : NULL;
}

/* Appends the entity in the slot to the list on the top of the stack. */
static void appendEntity(Mission* mission, uint32_t index, lua_Integer* count) {
    lua_State* state = scriptLuaState(mission->script);
    missionPushEntity(mission, index);
    lua_rawseti(state, -2, ++*count);
}

static int worldUnitsInArea(lua_State* state) {
    Mission* mission = missionOf(state);
    const World* world = mission->world;
    MissionArea area = {
        .x = (int32_t)luaL_checkinteger(state, 1),
        .y = (int32_t)luaL_checkinteger(state, 2),
        .width = (int32_t)luaL_checkinteger(state, 3),
        .height = (int32_t)luaL_checkinteger(state, 4),
    };
    bool anyPlayer = lua_isnoneornil(state, 5);
    uint8_t player = anyPlayer ? 0 : checkPlayer(state, 5, mission);
    lua_newtable(state);
    lua_Integer count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = livingRecord(world, index);
        if (record == NULL || !(record->components & COMPONENT_MOVEMENT) ||
            (!anyPlayer && world->owners[index] != player)) {
            continue;
        }
        int32_t x = fixedFloor(world->positions[index].x);
        int32_t y = fixedFloor(world->positions[index].y);
        if (x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height) {
            appendEntity(mission, index, &count);
        }
    }
    return 1;
}

static int worldUnit(lua_State* state) {
    Mission* mission = missionOf(state);
    int32_t index = checkEntity(state, 1, mission);
    if (index < 0) {
        lua_pushnil(state);
    } else {
        missionPushEntity(mission, (uint32_t)index);
    }
    return 1;
}

static int worldBuildings(lua_State* state) {
    Mission* mission = missionOf(state);
    uint8_t player = checkPlayer(state, 1, mission);
    lua_newtable(state);
    lua_Integer count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = livingRecord(mission->world, index);
        if (record != NULL && (record->components & COMPONENT_BUILDING) &&
            mission->world->owners[index] == player) {
            appendEntity(mission, index, &count);
        }
    }
    return 1;
}

static int worldResources(lua_State* state) {
    Mission* mission = missionOf(state);
    const World* world = mission->world;
    uint8_t player = checkPlayer(state, 1, mission);
    lua_newtable(state);
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        setField(state, world->definitions.resources[resource].name,
                 world->players[player].stock[resource]);
    }
    return 1;
}

/* Returns the field in the cell, or -1, by a binary search of the fields' cells. */
static int32_t fieldOfCell(const ResourceFields* fields, uint32_t cell) {
    uint32_t low = 0;
    uint32_t high = fields->count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (fields->cells[middle] < cell) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low < fields->count && fields->cells[low] == cell ? (int32_t)low : -1;
}

static int worldArea(lua_State* state) {
    const MissionPlace* place = findPlace(missionOf(state), luaL_checkstring(state, 1));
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
    const World* world = mission->world;
    int32_t x = checkCoordinate(state, 1, world->grid.width);
    int32_t y = checkCoordinate(state, 2, world->grid.height);
    uint32_t cell = gridCell(&world->grid, x, y);
    const TerrainClass* terrain = &world->definitions.terrainClasses[world->grid.terrain[cell]];
    lua_createtable(state, 0, 5);
    setTextField(state, "terrain", terrain->name);
    setBooleanField(state, "buildable", terrain->buildable);
    setBooleanField(state, "occupied", world->grid.buildingCover[cell] != 0);
    int32_t field = fieldOfCell(&world->resources, cell);
    if (field >= 0 && world->resources.amounts[field] > 0) {
        uint8_t type = world->resources.types[field];
        setTextField(state, "resource", world->definitions.resources[type].name);
        setField(state, "amount", world->resources.amounts[field]);
    }
    return 1;
}

/* Finds an entity type by its name, or returns -1. */
static int32_t findType(const World* world, const char* name) {
    for (uint32_t type = 0; type < world->definitions.entityTypeCount; type++) {
        if (strcmp(world->definitions.entityTypes[type].name, name) == 0) {
            return (int32_t)type;
        }
    }
    return -1;
}

/*
 * Creates units of a type for a player in the free cells nearest to the
 * cell, and returns the list of their ids. A unit that finds no free cell
 * is left out of the list.
 */
static int worldCreateUnits(lua_State* state) {
    Mission* mission = missionOf(state);
    World* world = mission->world;
    uint8_t player = checkPlayer(state, 1, mission);
    int32_t type = findType(world, luaL_checkstring(state, 2));
    luaL_argcheck(
        state, type >= 0 && (world->definitions.entityTypes[type].components & COMPONENT_MOVEMENT),
        2, "the type must name a unit that moves");
    int32_t x = checkCoordinate(state, 3, world->grid.width);
    int32_t y = checkCoordinate(state, 4, world->grid.height);
    lua_Integer count = luaL_optinteger(state, 5, 1);
    luaL_argcheck(state, count >= 1 && count <= LARGEST_GROUP, 5, "from 1 to 64 units");
    lua_Integer degrees = luaL_optinteger(state, 6, 0) % DEGREES_PER_TURN;
    Angle facing =
        (Angle)((degrees + DEGREES_PER_TURN) % DEGREES_PER_TURN * 65536 / DEGREES_PER_TURN);
    lua_newtable(state);
    lua_Integer created = 0;
    for (lua_Integer number = 0; number < count; number++) {
        Handle unit = worldSpawnNear(world, (uint16_t)type, player, x, y, facing);
        if (!handleIsNone(unit)) {
            lua_pushinteger(state, unit.value);
            lua_rawseti(state, -2, ++created);
        }
    }
    return 1;
}

/*
 * Reads a list of unit ids and applies the order to them, as one command
 * per owner and per COMMAND_MAX_ENTITIES units, because a command may only
 * name the entities of its own player. Dead units are left out.
 */
static void orderUnits(lua_State* state, int argument, Command order) {
    Mission* mission = missionOf(state);
    luaL_checktype(state, argument, LUA_TTABLE);
    lua_Integer length = (lua_Integer)lua_rawlen(state, argument);
    for (uint32_t player = 0; player < mission->world->playerCount; player++) {
        order.player = (uint8_t)player;
        order.entityCount = 0;
        for (lua_Integer position = 1; position <= length; position++) {
            lua_rawgeti(state, argument, position);
            int32_t index = checkEntity(state, lua_gettop(state), mission);
            lua_pop(state, 1);
            if (index < 0 || mission->world->owners[index] != player) {
                continue;
            }
            order.entities[order.entityCount++] =
                poolHandleAt(&mission->world->entities, (uint32_t)index);
            if (order.entityCount == COMMAND_MAX_ENTITIES) {
                worldApplyCommand(mission->world, &order);
                order.entityCount = 0;
            }
        }
        if (order.entityCount > 0) {
            worldApplyCommand(mission->world, &order);
        }
    }
}

static int worldMove(lua_State* state) {
    Mission* mission = missionOf(state);
    int32_t x = checkCoordinate(state, 2, mission->world->grid.width);
    int32_t y = checkCoordinate(state, 3, mission->world->grid.height);
    Command order = {
        .type = COMMAND_MOVE,
        .targetPosition = {fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0},
    };
    orderUnits(state, 1, order);
    return 0;
}

static int worldAttack(lua_State* state) {
    Mission* mission = missionOf(state);
    int32_t target = checkEntity(state, 2, mission);
    if (target >= 0) {
        Command order = {.type = COMMAND_ATTACK,
                         .targetEntity = poolHandleAt(&mission->world->entities, (uint32_t)target)};
        orderUnits(state, 1, order);
    }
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
    lua_pushvalue(state, -1);
    mission->missionTable = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_setglobal(state, "mission");
    lua_newtable(state);
    setFunctions(mission, WORLD_FUNCTIONS);
    lua_setglobal(state, "world");
}

#include "strategy/mission/missionActions.h"

#include "strategy/mission/missionInternal.h"

#include <stdio.h>
#include <string.h>

enum {
    DEGREES_PER_TURN = 360,
};

World* missionWorld(const Mission* mission) {
    return mission->world;
}

/* Tells whether the player, counted from 1, plays on the map. */
static bool isPlayer(const Mission* mission, int64_t player) {
    return player >= 1 && player <= (int64_t)mission->world->playerCount &&
           player <= WORLD_MAX_PLAYERS;
}

/* Tells whether the number of seconds lies between none and a day. */
static bool isDuration(int64_t seconds) {
    return seconds >= 0 && seconds <= MISSION_LONGEST_SECONDS;
}

static uint32_t ticksOf(const Mission* mission, int64_t seconds) {
    return (uint32_t)seconds * mission->world->definitions.ticksPerSecond;
}

/* Tells whether the cell lies on the map. */
static bool isCell(const Mission* mission, int64_t x, int64_t y) {
    return x >= 0 && x < (int64_t)mission->world->grid.width && y >= 0 &&
           y < (int64_t)mission->world->grid.height;
}

/* Tells whether a name, such as the name of a timer or an area, fits its capacity. */
static bool isName(const char* name) {
    size_t length = name != NULL ? strlen(name) : 0;
    return length > 0 && length < MISSION_NAME_CAPACITY;
}

static const char* const NOT_A_PLAYER = "the player does not exist";
static const char* const NOT_A_CELL = "the cell lies outside the map";
static const char* const NOT_A_NAME = "a name must have from 1 to 31 bytes";
static const char* const NOT_A_DURATION = "seconds must lie between 0 and a day";
static const char* const NO_SUCH_PLACE = "the map has no area of this name";

void missionRecordRefusal(Mission* mission, const char* action, const char* reason) {
    char message[MISSION_TEXT_CAPACITY * 2];
    snprintf(message, sizeof message, "%s: %s", action, reason);
    missionRecordError(mission, message);
}

/* Returns the slot of the live entity of the id that is not dying, or -1. */
static int32_t livingSlot(const Mission* mission, int64_t id) {
    if (id <= 0 || id > (int64_t)UINT32_MAX) {
        return -1;
    }
    Handle handle = {(uint32_t)id};
    const EntityRecord* record = worldEntity(mission->world, handle);
    return record == NULL || record->dying ? -1 : (int32_t)handleIndex(handle);
}

/* Returns the record of a live entity in the slot that is not dying, or NULL. */
static const EntityRecord* livingRecord(const World* world, uint32_t index) {
    const EntityRecord* record = poolGet(&world->entities, poolHandleAt(&world->entities, index));
    return record != NULL && !record->dying ? record : NULL;
}

static bool isBuildingType(const World* world, uint16_t type) {
    return (world->definitions.entityTypes[type].components & COMPONENT_BUILDING) != 0;
}

MissionUnit missionDescribe(const Mission* mission, uint32_t index) {
    const World* world = mission->world;
    return (MissionUnit){
        .id = poolHandleAt(&world->entities, index).value,
        .type = world->entityTypes[index],
        .owner = (uint8_t)(world->owners[index] + 1),
        .x = fixedFloor(world->positions[index].x),
        .y = fixedFloor(world->positions[index].y),
        .health = fixedFloor(world->healths[index]),
        .building = isBuildingType(world, world->entityTypes[index]),
    };
}

PhantomUnit missionPublicUnit(const Mission* mission, const MissionUnit* unit) {
    return (PhantomUnit){
        .id = unit->id,
        .type = mission->world->definitions.entityTypes[unit->type].name,
        .owner = unit->owner,
        .x = unit->x,
        .y = unit->y,
        .health = unit->health,
        .building = unit->building,
        .sold = unit->sold,
    };
}

MissionUnit missionDescribeEvent(const Mission* mission, const WorldEvent* event) {
    return (MissionUnit){
        .id = event->entity.value,
        .type = event->entityType,
        .owner = (uint8_t)(event->owner + 1),
        .x = fixedFloor(event->position.x),
        .y = fixedFloor(event->position.y),
        .building = isBuildingType(mission->world, event->entityType),
        .sold = event->sold,
    };
}

const char* missionRandomBetween(Mission* mission, int64_t low, int64_t high, int64_t* result) {
    /* The span is taken unsigned, because high - low overflows for the widest ranges. */
    uint64_t span = (uint64_t)high - (uint64_t)low;
    if (low > high || span >= UINT32_MAX) {
        return "the range must hold from 1 to 4294967295 numbers";
    }
    *result = low + (int64_t)randomBelow(&mission->random, (uint32_t)span + 1);
    return NULL;
}

const char* missionStartTimerFor(Mission* mission, const char* name, int64_t seconds,
                                 bool interval) {
    if (!isName(name)) {
        return NOT_A_NAME;
    }
    if (!isDuration(seconds)) {
        return NOT_A_DURATION;
    }
    if (interval && seconds == 0) {
        return "an interval needs at least one second";
    }
    uint32_t slot = 0;
    while (slot < mission->timerCount && strcmp(mission->timers[slot].name, name) != 0) {
        slot++;
    }
    if (slot == MISSION_MAX_TIMERS) {
        return "a mission runs at most 32 timers at once";
    }
    uint32_t delay = ticksOf(mission, seconds);
    MissionTimer* timer = &mission->timers[slot];
    missionCopyText(timer->name, sizeof timer->name, name);
    timer->dueTick = mission->world->tick + (delay > 0 ? delay : 1);
    timer->period = interval ? delay : 0;
    mission->timerCount += slot == mission->timerCount;
    return NULL;
}

const char* missionStopTimerNamed(Mission* mission, const char* name) {
    if (!isName(name)) {
        return NOT_A_NAME;
    }
    uint32_t kept = 0;
    for (uint32_t slot = 0; slot < mission->timerCount; slot++) {
        if (strcmp(mission->timers[slot].name, name) != 0) {
            mission->timers[kept++] = mission->timers[slot];
        }
    }
    mission->timerCount = kept;
    return NULL;
}

const MissionPlace* missionFindPlace(const Mission* mission, const char* name) {
    for (uint32_t number = 0; name != NULL && number < mission->placeCount; number++) {
        if (strcmp(mission->places[number].name, name) == 0) {
            return &mission->places[number];
        }
    }
    return NULL;
}

/* Watches an area of cells, replacing one of the same name, which forgets who stood inside. */
static const char* watch(Mission* mission, const char* name, MissionArea area) {
    if (area.width <= 0 || area.height <= 0) {
        return "an area needs a size";
    }
    missionCopyText(area.name, sizeof area.name, name);
    uint32_t slot = 0;
    while (slot < mission->areaCount && strcmp(mission->areas[slot].name, name) != 0) {
        slot++;
    }
    if (slot == MISSION_MAX_AREAS) {
        return "a mission watches at most 16 areas";
    }
    mission->areas[slot] = area;
    mission->areaCount += slot == mission->areaCount;
    return NULL;
}

const char* missionWatchRectangle(Mission* mission, const char* name, int64_t x, int64_t y,
                                  int64_t width, int64_t height) {
    if (!isName(name)) {
        return NOT_A_NAME;
    }
    if (!isCell(mission, x, y)) {
        return NOT_A_CELL;
    }
    if (width <= 0 || height <= 0 || width > INT32_MAX || height > INT32_MAX) {
        return "an area needs a size";
    }
    MissionArea area = {
        .x = (int32_t)x, .y = (int32_t)y, .width = (int32_t)width, .height = (int32_t)height};
    return watch(mission, name, area);
}

const char* missionWatchPlace(Mission* mission, const char* name) {
    if (!isName(name)) {
        return NOT_A_NAME;
    }
    const MissionPlace* place = missionFindPlace(mission, name);
    if (place == NULL) {
        return NO_SUCH_PLACE;
    }
    MissionArea area = {
        .x = place->x, .y = place->y, .width = place->width, .height = place->height};
    return watch(mission, name, area);
}

const char* missionRevealPlace(Mission* mission, const char* name, int64_t player) {
    const MissionPlace* place = missionFindPlace(mission, name);
    if (place == NULL) {
        return NO_SUCH_PLACE;
    }
    if (player != 0 && !isPlayer(mission, player)) {
        return "the map has no such player";
    }
    uint8_t seer = player == 0 ? WORLD_MAX_PLAYERS : (uint8_t)(player - 1);
    worldReveal(mission->world, seer, place->x, place->y, place->width, place->height);
    return NULL;
}

const char* missionSetTitleText(Mission* mission, const char* text) {
    if (text == NULL) {
        return "the title needs a text";
    }
    missionCopyText(mission->status.title, sizeof mission->status.title, text);
    return NULL;
}

/* Adds a message as the newest, and lets the oldest give way when the list is full. */
const char* missionShowMessageFor(Mission* mission, const char* text, int64_t seconds) {
    if (text == NULL) {
        return "a message needs a text";
    }
    if (seconds >= 0 && !isDuration(seconds)) {
        return NOT_A_DURATION;
    }
    uint32_t duration = ticksOf(mission, seconds >= 0 ? seconds : MISSION_DEFAULT_MESSAGE_SECONDS);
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
    return NULL;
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

const char* missionSetObjectiveText(Mission* mission, const char* key, const char* text) {
    if (!isName(key)) {
        return NOT_A_NAME;
    }
    if (text == NULL) {
        return "an objective needs a text";
    }
    MissionObjective* objective = findObjective(mission, key);
    if (objective == NULL) {
        if (mission->status.objectiveCount == MISSION_MAX_OBJECTIVES) {
            return "a mission has at most 8 objectives";
        }
        objective = &mission->status.objectives[mission->status.objectiveCount++];
        *objective = (MissionObjective){.state = MISSION_OBJECTIVE_OPEN};
        missionCopyText(objective->key, sizeof objective->key, key);
    }
    missionCopyText(objective->text, sizeof objective->text, text);
    return NULL;
}

const char* missionSettleObjective(Mission* mission, const char* key, MissionObjectiveState state) {
    if (!isName(key)) {
        return NOT_A_NAME;
    }
    MissionObjective* objective = findObjective(mission, key);
    if (objective == NULL) {
        return "the objective does not exist";
    }
    objective->state = (uint8_t)state;
    return NULL;
}

/* Decides the outcome of a player, unless it is already decided, and ends the mission. */
const char* missionDecide(Mission* mission, int64_t player, MissionOutcome outcome) {
    if (!isPlayer(mission, player)) {
        return NOT_A_PLAYER;
    }
    uint8_t slot = (uint8_t)(player - 1);
    if (mission->status.outcomes[slot] == MISSION_UNDECIDED) {
        mission->status.outcomes[slot] = (uint8_t)outcome;
    }
    mission->status.over = true;
    return NULL;
}

/* Tells whether a path stays inside the game folder. */
static bool staysInside(const char* path) {
    size_t length = path != NULL ? strlen(path) : 0;
    return length > 0 && length < MISSION_PATH_CAPACITY && path[0] != '/' && path[0] != '\\' &&
           strstr(path, "..") == NULL && strchr(path, ':') == NULL;
}

/*
 * Asks the audio for a sound on this tick. The simulation never hears it,
 * so it cannot change the game; a sound for which the tick has no room is
 * dropped.
 */
const char* missionPlaySoundAt(Mission* mission, const char* path, bool placed, int64_t x,
                               int64_t y) {
    if (!staysInside(path)) {
        return "the path must lie inside the game folder";
    }
    if (placed && !isCell(mission, x, y)) {
        return NOT_A_CELL;
    }
    MissionStatus* status = &mission->status;
    if (status->soundTick != mission->world->tick) {
        status->soundTick = mission->world->tick;
        status->soundCount = 0;
    }
    if (status->soundCount == MISSION_MAX_SOUNDS) {
        return NULL;
    }
    MissionSound* sound = &status->sounds[status->soundCount++];
    *sound = (MissionSound){.placed = placed};
    if (placed) {
        sound->x = (int32_t)x;
        sound->y = (int32_t)y;
    }
    missionCopyText(sound->path, sizeof sound->path, path);
    return NULL;
}

const char* missionPlayMusicNamed(Mission* mission, const char* name) {
    if (!isName(name)) {
        return NOT_A_NAME;
    }
    missionCopyText(mission->status.music, sizeof mission->status.music, name);
    return NULL;
}

/* Tells whether a video's name holds only letters and digits, so it stays in its folder. */
static const char* checkVideoName(const char* name) {
    if (!isName(name)) {
        return NOT_A_NAME;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return "a video's name may only hold letters and digits";
        }
    }
    return NULL;
}

const char* missionPlayVideoNamed(Mission* mission, const char* name) {
    const char* refusal = checkVideoName(name);
    if (refusal == NULL) {
        missionCopyText(mission->status.cutscene, sizeof mission->status.cutscene, name);
        mission->status.cutsceneTick = mission->world->tick;
        missionCopyText(mission->awaitedCutscene, sizeof mission->awaitedCutscene, name);
        mission->awaitedCutsceneTick = mission->world->tick;
    }
    return refusal;
}

const char* missionShowVideoPanelNamed(Mission* mission, const char* name) {
    const char* refusal = checkVideoName(name);
    if (refusal == NULL) {
        missionCopyText(mission->status.panelVideo, sizeof mission->status.panelVideo, name);
        mission->status.panelVideoTick = mission->world->tick;
    }
    return refusal;
}

static void hand(MissionVisitor visitor, const MissionUnit* unit) {
    if (visitor.visit != NULL) {
        visitor.visit(visitor.context, unit);
    }
}

/*
 * Tells whether the coordinate lies in the span from the start over the
 * size. The distance from the start is taken unsigned, because the start
 * plus the size, as a script may give them, can overflow 64 bits.
 */
static bool spanHolds(int64_t start, int64_t size, int64_t coordinate) {
    return coordinate >= start && size > 0 &&
           (uint64_t)coordinate - (uint64_t)start < (uint64_t)size;
}

const char* missionUnitsInRectangle(const Mission* mission, int64_t x, int64_t y, int64_t width,
                                    int64_t height, int64_t player, MissionVisitor visitor) {
    if (player != 0 && !isPlayer(mission, player)) {
        return NOT_A_PLAYER;
    }
    const World* world = mission->world;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = livingRecord(world, index);
        if (record == NULL || !(record->components & COMPONENT_MOVEMENT) ||
            (player != 0 && world->owners[index] != player - 1)) {
            continue;
        }
        int64_t cellX = fixedFloor(world->positions[index].x);
        int64_t cellY = fixedFloor(world->positions[index].y);
        if (spanHolds(x, width, cellX) && spanHolds(y, height, cellY)) {
            MissionUnit unit = missionDescribe(mission, index);
            hand(visitor, &unit);
        }
    }
    return NULL;
}

const char* missionBuildingsOf(const Mission* mission, int64_t player, MissionVisitor visitor) {
    if (!isPlayer(mission, player)) {
        return NOT_A_PLAYER;
    }
    const World* world = mission->world;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = livingRecord(world, index);
        if (record != NULL && (record->components & COMPONENT_BUILDING) &&
            world->owners[index] == player - 1) {
            MissionUnit unit = missionDescribe(mission, index);
            hand(visitor, &unit);
        }
    }
    return NULL;
}

bool missionUnitById(const Mission* mission, int64_t id, MissionUnit* unit) {
    int32_t index = livingSlot(mission, id);
    if (index < 0) {
        return false;
    }
    *unit = missionDescribe(mission, (uint32_t)index);
    return true;
}

const char* missionStockOf(const Mission* mission, int64_t player, int64_t resource,
                           uint32_t* amount) {
    if (!isPlayer(mission, player)) {
        return NOT_A_PLAYER;
    }
    const World* world = mission->world;
    if (resource < 0 || resource >= (int64_t)world->definitions.resourceCount) {
        return "the game has no such resource";
    }
    *amount = world->players[player - 1].stock[resource];
    return NULL;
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

const char* missionCellAt(const Mission* mission, int64_t x, int64_t y, MissionCell* cell) {
    if (!isCell(mission, x, y)) {
        return NOT_A_CELL;
    }
    const World* world = mission->world;
    uint32_t index = gridCell(&world->grid, (int32_t)x, (int32_t)y);
    uint8_t terrainClass = world->grid.terrain[index];
    *cell = (MissionCell){
        .terrainClass = terrainClass,
        .buildable = world->definitions.terrainClasses[terrainClass].buildable,
        .occupied = world->grid.buildingCover[index] != 0,
        .resource = -1,
    };
    int32_t field = fieldOfCell(&world->resources, index);
    if (field >= 0 && world->resources.amounts[field] > 0) {
        cell->resource = world->resources.types[field];
        cell->amount = world->resources.amounts[field];
    }
    return NULL;
}

int32_t missionFindType(const Mission* mission, const char* name) {
    const World* world = mission->world;
    for (uint32_t type = 0; name != NULL && type < world->definitions.entityTypeCount; type++) {
        if (strcmp(world->definitions.entityTypes[type].name, name) == 0) {
            return (int32_t)type;
        }
    }
    return -1;
}

const char* missionCreateUnits(Mission* mission, int64_t player, const char* type, int64_t x,
                               int64_t y, int64_t count, int64_t degrees, MissionVisitor visitor) {
    World* world = mission->world;
    if (!isPlayer(mission, player)) {
        return NOT_A_PLAYER;
    }
    int32_t typeIndex = missionFindType(mission, type);
    if (typeIndex < 0 ||
        !(world->definitions.entityTypes[typeIndex].components & COMPONENT_MOVEMENT)) {
        return "the type must name a unit that moves";
    }
    if (!isCell(mission, x, y)) {
        return NOT_A_CELL;
    }
    if (count < 1 || count > MISSION_LARGEST_GROUP) {
        return "from 1 to 64 units";
    }
    int64_t turn = (degrees % DEGREES_PER_TURN + DEGREES_PER_TURN) % DEGREES_PER_TURN;
    Angle facing = (Angle)(turn * 65536 / DEGREES_PER_TURN);
    for (int64_t number = 0; number < count; number++) {
        Handle unit = worldSpawnNear(world, (uint16_t)typeIndex, (uint8_t)(player - 1), (int32_t)x,
                                     (int32_t)y, facing);
        if (!handleIsNone(unit)) {
            MissionUnit description = missionDescribe(mission, handleIndex(unit));
            hand(visitor, &description);
        }
    }
    return NULL;
}

const char* missionCreateBuildings(Mission* mission, int64_t player, const char* type, int64_t x,
                                   int64_t y, BuildingCreation creation, MissionVisitor visitor) {
    World* world = mission->world;
    if (!isPlayer(mission, player)) {
        return NOT_A_PLAYER;
    }
    int32_t typeIndex = missionFindType(mission, type);
    if (typeIndex < 0 ||
        !(world->definitions.entityTypes[typeIndex].components & COMPONENT_BUILDING)) {
        return "the type must name a building";
    }
    if (!isCell(mission, x, y)) {
        return NOT_A_CELL;
    }
    Handle building = worldCreateBuilding(world, (uint16_t)typeIndex, (uint8_t)(player - 1),
                                          (int32_t)x, (int32_t)y, creation);
    if (!handleIsNone(building)) {
        MissionUnit description = missionDescribe(mission, handleIndex(building));
        hand(visitor, &description);
    }
    return NULL;
}

/*
 * Applies the order to the units of the ids, as one command per owner and
 * per COMMAND_MAX_ENTITIES units, because a command may only name the
 * entities of its own player. Dead units are left out.
 */
static void orderUnits(Mission* mission, const uint32_t* ids, uint32_t count, Command order) {
    World* world = mission->world;
    for (uint32_t player = 0; player < world->playerCount; player++) {
        order.player = (uint8_t)player;
        order.entityCount = 0;
        for (uint32_t position = 0; position < count; position++) {
            int32_t index = livingSlot(mission, ids[position]);
            if (index < 0 || world->owners[index] != player) {
                continue;
            }
            order.entities[order.entityCount++] = poolHandleAt(&world->entities, (uint32_t)index);
            if (order.entityCount == COMMAND_MAX_ENTITIES) {
                worldApplyCommand(world, &order);
                order.entityCount = 0;
            }
        }
        if (order.entityCount > 0) {
            worldApplyCommand(world, &order);
        }
    }
}

const char* missionMoveUnits(Mission* mission, const uint32_t* ids, uint32_t count, int64_t x,
                             int64_t y) {
    if (!isCell(mission, x, y)) {
        return NOT_A_CELL;
    }
    Command order = {
        .type = COMMAND_MOVE,
        .targetPosition = {fixedFromInt((int32_t)x) + FIXED_ONE / 2,
                           fixedFromInt((int32_t)y) + FIXED_ONE / 2, 0},
    };
    orderUnits(mission, ids, count, order);
    return NULL;
}

const char* missionAttackWith(Mission* mission, const uint32_t* ids, uint32_t count,
                              int64_t target) {
    int32_t index = livingSlot(mission, target);
    if (index >= 0) {
        Command order = {.type = COMMAND_ATTACK,
                         .targetEntity = poolHandleAt(&mission->world->entities, (uint32_t)index)};
        orderUnits(mission, ids, count, order);
    }
    return NULL;
}

#include "strategy/opponent/opponentActions.h"

#include "strategy/opponent/opponentInternal.h"

#include <stdio.h>
#include <string.h>

enum {
    /* A route distance gives up after this many cells, so a question cannot take long. */
    ROUTE_BUDGET = 40000,
};

static const char* const NOT_A_CELL = "the cell lies outside the map";

const World* opponentWorld(const Opponent* opponent) {
    return opponent->world;
}

OpponentDifficulty opponentDifficulty(const Opponent* opponent) {
    return opponent->difficulty;
}

void opponentRecordRefusal(Opponent* opponent, const char* action, const char* reason) {
    char message[OPPONENT_ERROR_CAPACITY];
    snprintf(message, sizeof message, "%s: %s", action, reason);
    opponentRecordError(opponent, message);
}

static bool isCell(const World* world, int64_t x, int64_t y) {
    return x >= 0 && x < (int64_t)world->grid.width && y >= 0 && y < (int64_t)world->grid.height;
}

static WorldPosition cellMiddle(int64_t x, int64_t y) {
    return (WorldPosition){fixedFromInt((int32_t)x) + FIXED_ONE / 2,
                           fixedFromInt((int32_t)y) + FIXED_ONE / 2, 0};
}

int32_t opponentFindType(const Opponent* opponent, const char* name) {
    const World* world = opponent->world;
    for (uint32_t type = 0; name != NULL && type < world->definitions.entityTypeCount; type++) {
        if (strcmp(world->definitions.entityTypes[type].name, name) == 0) {
            return (int32_t)type;
        }
    }
    return -1;
}

int32_t opponentFindResource(const Opponent* opponent, const char* name) {
    const World* world = opponent->world;
    for (uint32_t resource = 0; name != NULL && resource < world->definitions.resourceCount;
         resource++) {
        if (strcmp(world->definitions.resources[resource].name, name) == 0) {
            return (int32_t)resource;
        }
    }
    return -1;
}

const char* opponentRandomBetween(Opponent* opponent, int64_t low, int64_t high, int64_t* result) {
    /* The span is taken unsigned, because high - low overflows for the widest ranges. */
    uint64_t span = (uint64_t)high - (uint64_t)low;
    if (low > high || span >= UINT32_MAX) {
        return "the range must hold from 1 to 4294967295 numbers";
    }
    *result = low + (int64_t)randomBelow(&opponent->random, (uint32_t)span + 1);
    return NULL;
}

/* Returns the record of a live entity in the slot that is not dying, or NULL. */
static const EntityRecord* livingRecord(const World* world, uint32_t index) {
    const EntityRecord* record = poolGet(&world->entities, poolHandleAt(&world->entities, index));
    return record != NULL && !record->dying ? record : NULL;
}

/* Returns the slot of a live entity that the player sees, or -1. */
static int32_t visibleEntity(const Opponent* opponent, int64_t id) {
    if (id <= 0 || id > (int64_t)UINT32_MAX) {
        return -1;
    }
    Handle handle = {(uint32_t)id};
    const EntityRecord* record = worldEntity(opponent->world, handle);
    uint32_t index = handleIndex(handle);
    bool seen = record != NULL && !record->dying && entitySetHas(&opponent->visible, index);
    return seen ? (int32_t)index : -1;
}

static OpponentUnit describe(const Opponent* opponent, uint32_t index) {
    const World* world = opponent->world;
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
    OpponentUnit unit = {
        .id = poolHandleAt(&world->entities, index).value,
        .type = world->entityTypes[index],
        .owner = (uint8_t)(world->owners[index] + 1),
        .x = fixedFloor(world->positions[index].x),
        .y = fixedFloor(world->positions[index].y),
        .health = fixedFloor(world->healths[index]),
        .maxHealth = fixedFloor(type->health.maximum),
        .building = (type->components & COMPONENT_BUILDING) != 0,
        .own = world->owners[index] == opponent->player,
    };
    if (unit.own) {
        unit.moving = world->movements[index].state != MOVEMENT_IDLE;
        unit.hasTarget = worldEntity(world, world->weapons[index].target) != NULL;
    }
    return unit;
}

void opponentListUnits(const Opponent* opponent, bool own, OpponentVisitor visitor) {
    const World* world = opponent->world;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (livingRecord(world, index) == NULL ||
            (world->owners[index] == opponent->player) != own ||
            (!own && !entitySetHas(&opponent->visible, index))) {
            continue;
        }
        OpponentUnit unit = describe(opponent, index);
        if (visitor.visitUnit != NULL) {
            visitor.visitUnit(visitor.context, &unit);
        }
    }
}

bool opponentUnitById(const Opponent* opponent, int64_t id, OpponentUnit* unit) {
    int32_t index = visibleEntity(opponent, id);
    if (index < 0) {
        return false;
    }
    *unit = describe(opponent, (uint32_t)index);
    return true;
}

/* Tells whether the slot holds a live factory of the player. */
static bool isOwnFactory(const Opponent* opponent, uint32_t index) {
    const EntityRecord* record = livingRecord(opponent->world, index);
    return record != NULL && (record->components & COMPONENT_FACTORY) &&
           opponent->world->owners[index] == opponent->player;
}

void opponentListFactories(const Opponent* opponent, OpponentVisitor visitor) {
    const World* world = opponent->world;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (!isOwnFactory(opponent, index)) {
            continue;
        }
        const Factory* factory = &world->factories[index];
        OpponentFactory listed = {
            .unit = describe(opponent, index),
            .queueCount = factory->queueCount,
            .ready = factory->ready,
            .primary = factory->primary,
        };
        memcpy(listed.queue, factory->queue, sizeof listed.queue);
        if (visitor.visitFactory != NULL) {
            visitor.visitFactory(visitor.context, &listed);
        }
    }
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

bool opponentCanProduce(const Opponent* opponent, uint16_t type) {
    return chooseFactory(opponent, type) >= 0;
}

const char* opponentFindPlacement(const Opponent* opponent, uint16_t type, int64_t x, int64_t y,
                                  int64_t reach, bool* found, int32_t* footprintX,
                                  int32_t* footprintY) {
    const World* world = opponent->world;
    if (!isCell(world, x, y)) {
        return NOT_A_CELL;
    }
    if (reach < 0 || reach > OPPONENT_LONGEST_REACH) {
        return "the reach is from 0 to 32";
    }
    *found = worldFindPlacement(world, opponent->player, type, (int32_t)x, (int32_t)y,
                                (uint32_t)reach, footprintX, footprintY);
    return NULL;
}

const char* opponentNearestResource(const Opponent* opponent, int64_t x, int64_t y,
                                    int32_t resource, bool* found, int32_t* cellX, int32_t* cellY,
                                    uint32_t* amount) {
    const World* world = opponent->world;
    if (!isCell(world, x, y)) {
        return NOT_A_CELL;
    }
    int32_t field = worldNearestField(world, resource, cellMiddle(x, y));
    *found = field >= 0;
    if (*found) {
        uint32_t cell = world->resources.cells[field];
        *cellX = (int32_t)(cell % world->grid.width);
        *cellY = (int32_t)(cell / world->grid.width);
        *amount = world->resources.amounts[field];
    }
    return NULL;
}

const char* opponentThreatAt(Opponent* opponent, int64_t x, int64_t y, int64_t radius,
                             uint32_t* threat) {
    const World* world = opponent->world;
    if (!isCell(world, x, y)) {
        return NOT_A_CELL;
    }
    if (radius < 0 || radius > (int64_t)world->grid.width) {
        return "the radius must lie within the map";
    }
    if (!opponent->threatsBuilt) {
        threatMapBuild(&opponent->threats, world, opponent->player, &opponent->visible);
        opponent->threatsBuilt = true;
    }
    *threat = threatMapAt(&opponent->threats, (int32_t)x, (int32_t)y, (uint32_t)radius);
    return NULL;
}

const char* opponentRouteDistance(Opponent* opponent, uint16_t type, int64_t fromX, int64_t fromY,
                                  int64_t toX, int64_t toY, int32_t* distance) {
    const World* world = opponent->world;
    const EntityDefinition* definition = &world->definitions.entityTypes[type];
    if ((definition->components & COMPONENT_MOVEMENT) == 0) {
        return "the type must name a unit that moves";
    }
    if (!isCell(world, fromX, fromY) || !isCell(world, toX, toY)) {
        return NOT_A_CELL;
    }
    uint32_t from = gridCell(&world->grid, (int32_t)fromX, (int32_t)fromY);
    uint32_t to = gridCell(&world->grid, (int32_t)toX, (int32_t)toY);
    *distance = worldRouteDistance(world, &opponent->finder, definition->movement.movementClass,
                                   from, to, ROUTE_BUDGET);
    return NULL;
}

bool opponentProduce(Opponent* opponent, uint16_t type) {
    int32_t factory = chooseFactory(opponent, type);
    if (factory >= 0) {
        Command command = {.type = COMMAND_PRODUCE, .parameter = type, .entityCount = 1};
        command.entities[0] = poolHandleAt(&opponent->world->entities, (uint32_t)factory);
        opponentGive(opponent, command);
    }
    return factory >= 0;
}

/* Places the finished building of the type that waits in one of the player's factories. */
const char* opponentPlace(Opponent* opponent, uint16_t type, int64_t x, int64_t y, bool* placed) {
    const World* world = opponent->world;
    if (!isCell(world, x, y)) {
        return NOT_A_CELL;
    }
    *placed = false;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES && !*placed; index++) {
        const Factory* factory = &world->factories[index];
        if (isOwnFactory(opponent, index) && factory->ready && factory->queueCount > 0 &&
            factory->queue[0] == type) {
            Command command = {
                .type = COMMAND_PLACE,
                .parameter = type,
                .targetPosition = worldFootprintCentre(world, type, (int32_t)x, (int32_t)y),
                .entityCount = 1,
            };
            command.entities[0] = poolHandleAt(&world->entities, index);
            opponentGive(opponent, command);
            *placed = true;
        }
    }
    return NULL;
}

/* Gives the order to the player's own units among the ids, per COMMAND_MAX_ENTITIES units. */
static void orderUnits(Opponent* opponent, const uint32_t* ids, uint32_t count, Command order) {
    const World* world = opponent->world;
    order.entityCount = 0;
    for (uint32_t position = 0; position < count; position++) {
        int32_t index = visibleEntity(opponent, ids[position]);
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

const char* opponentMove(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t x,
                         int64_t y) {
    if (!isCell(opponent->world, x, y)) {
        return NOT_A_CELL;
    }
    Command order = {.type = COMMAND_MOVE, .targetPosition = cellMiddle(x, y)};
    orderUnits(opponent, ids, count, order);
    return NULL;
}

const char* opponentAttackMove(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t x,
                               int64_t y) {
    if (!isCell(opponent->world, x, y)) {
        return NOT_A_CELL;
    }
    Command order = {.type = COMMAND_MOVE,
                     .flags = COMMAND_FLAG_ATTACK_MOVE,
                     .targetPosition = cellMiddle(x, y)};
    orderUnits(opponent, ids, count, order);
    return NULL;
}

void opponentAttack(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t target) {
    int32_t index = visibleEntity(opponent, target);
    if (index >= 0) {
        Command order = {.type = COMMAND_ATTACK,
                         .targetEntity = poolHandleAt(&opponent->world->entities, (uint32_t)index)};
        orderUnits(opponent, ids, count, order);
    }
}

const char* opponentHarvest(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t x,
                            int64_t y) {
    if (!isCell(opponent->world, x, y)) {
        return NOT_A_CELL;
    }
    Command order = {
        .type = COMMAND_USE_ABILITY,
        .parameter = ABILITY_HARVEST,
        .targetPosition = cellMiddle(x, y),
    };
    orderUnits(opponent, ids, count, order);
    return NULL;
}

/* Gives an order that names one of the player's own buildings. */
static void orderBuilding(Opponent* opponent, int64_t building, CommandType type) {
    int32_t index = visibleEntity(opponent, building);
    if (index >= 0 && opponent->world->owners[index] == opponent->player) {
        Command command = {.type = (uint8_t)type, .entityCount = 1};
        command.entities[0] = poolHandleAt(&opponent->world->entities, (uint32_t)index);
        opponentGive(opponent, command);
    }
}

void opponentSell(Opponent* opponent, int64_t building) {
    orderBuilding(opponent, building, COMMAND_SELL);
}

void opponentRepair(Opponent* opponent, int64_t building) {
    orderBuilding(opponent, building, COMMAND_REPAIR);
}

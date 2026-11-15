#pragma once

#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"

#include <stddef.h>

/*
 * A scripted game on the test map, shared by the replay and determinism
 * tests. The map lists its starting units in a fixed order, so the unit
 * numbers below are the order of map.lua: number 0 is the first player's
 * outpost, numbers 1 to 8 its riflemen, 9 to 11 its scouts and 12 and 13
 * its tanks, and the second player's units follow as numbers 14 to 27 in
 * the same order. The buildings of the economy come last: numbers 28 to 30
 * are the first player's construction yard, refinery and harvester, and
 * 31 to 33 the second player's.
 */

enum {
    SCRIPTED_FIRST_YARD = 28,
    SCRIPTED_SECOND_YARD = 31,
    SCRIPTED_SECOND_HARVESTER = 33,
};

/*
 * A scripted order says who gives it on which tick, to which units and
 * with what target. An attack names its target unit, and a move, a rally
 * or a placement names its target cell. The parameter names the entity
 * type to produce or place, or is NULL. An order with a factory type is
 * given to the first entity of that type that the player has, which
 * serves the buildings that the game itself places.
 */
typedef struct ScriptedOrder {
    uint32_t tick;
    uint8_t player;
    uint8_t type;
    uint32_t firstUnit;
    uint32_t unitCount;
    uint32_t targetUnit;
    int32_t targetX;
    int32_t targetY;
    const char* parameter;
    const char* factory;
} ScriptedOrder;

/*
 * The riflemen of the first player climb over the rock ridge, its scouts
 * drive through the pass, and the second player answers with attacks, so
 * the game covers route finding, avoidance and combat. Meanwhile both
 * players harvest, the first builds a power plant and a barracks, places
 * them, trains riflemen with a rally point and asks to repair its yard,
 * which has nothing to repair, and the second
 * builds a power plant, cancels a barracks and sends its harvester to the
 * rich field in the pass, so the game covers the economy and production.
 */
static const ScriptedOrder SCRIPTED_ORDERS[] = {
    {5, 0, COMMAND_MOVE, 1, 8, 0, 30, 25, NULL, NULL},
    {5, 0, COMMAND_MOVE, 9, 3, 0, 32, 16, NULL, NULL},
    {10, 0, COMMAND_PRODUCE, SCRIPTED_FIRST_YARD, 1, 0, 0, 0, "powerPlant", NULL},
    {20, 1, COMMAND_PRODUCE, SCRIPTED_SECOND_YARD, 1, 0, 0, 0, "powerPlant", NULL},
    {40, 1, COMMAND_ATTACK, 21, 3, 10, 0, 0, NULL, NULL},
    {200, 1, COMMAND_MOVE, 15, 8, 0, 30, 20, NULL, NULL},
    {320, 0, COMMAND_ATTACK, 1, 8, 15, 0, 0, NULL, NULL},
    {330, 0, COMMAND_PLACE, SCRIPTED_FIRST_YARD, 1, 0, 2, 26, "powerPlant", NULL},
    {340, 0, COMMAND_PRODUCE, SCRIPTED_FIRST_YARD, 1, 0, 0, 0, "barracks", NULL},
    {345, 1, COMMAND_PLACE, SCRIPTED_SECOND_YARD, 1, 0, 46, 6, "powerPlant", NULL},
    {350, 1, COMMAND_PRODUCE, SCRIPTED_SECOND_YARD, 1, 0, 0, 0, "barracks", NULL},
    {420, 1, COMMAND_CANCEL, SCRIPTED_SECOND_YARD, 1, 0, 0, 0, "barracks", NULL},
    {500, 1, COMMAND_ATTACK, 15, 8, 0, 0, 0, NULL, NULL},
    {600, 1, COMMAND_USE_ABILITY, SCRIPTED_SECOND_HARVESTER, 1, 0, 23, 16, NULL, NULL},
    {700, 0, COMMAND_MOVE, 9, 3, 0, 40, 4, NULL, NULL},
    {720, 0, COMMAND_PLACE, SCRIPTED_FIRST_YARD, 1, 0, 2, 23, "barracks", NULL},
    {730, 0, COMMAND_RALLY, 0, 1, 0, 6, 20, NULL, "barracks"},
    {731, 0, COMMAND_PRODUCE, 0, 1, 0, 0, 0, "rifleman", "barracks"},
    {732, 0, COMMAND_PRODUCE, 0, 1, 0, 0, 0, "rifleman", "barracks"},
    {900, 0, COMMAND_REPAIR, SCRIPTED_FIRST_YARD, 1, 0, 0, 0, NULL, NULL},
};

static inline Handle scriptedUnit(const Match* match, uint32_t number) {
    return poolHandleAt(&match->world.entities, number);
}

/* Returns the first entity of the named type that the player has, or HANDLE_NONE. */
static inline Handle scriptedFactory(const Match* match, uint8_t player, const char* typeName) {
    int32_t type = definitionsFindEntityType(&match->definitions, typeName);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&match->world.entities, index);
        if (worldEntity(&match->world, entity) != NULL && match->world.entityTypes[index] == type &&
            match->world.owners[index] == player) {
            return entity;
        }
    }
    return HANDLE_NONE;
}

/* Makes the command of a scripted order for the given tick. */
static inline Command scriptedCommand(const Match* match, const ScriptedOrder* order,
                                      uint32_t tick) {
    Command command = {
        .tick = tick,
        .type = order->type,
        .player = order->player,
        .targetEntity = scriptedUnit(match, order->targetUnit),
        .targetPosition = {fixedFromInt(order->targetX), fixedFromInt(order->targetY), 0},
        .entityCount = (uint16_t)order->unitCount,
    };
    if (order->parameter != NULL) {
        command.parameter =
            (uint16_t)definitionsFindEntityType(&match->definitions, order->parameter);
    }
    for (uint32_t unit = 0; unit < order->unitCount; unit++) {
        command.entities[unit] = scriptedUnit(match, order->firstUnit + unit);
    }
    if (order->factory != NULL) {
        command.entities[0] = scriptedFactory(match, order->player, order->factory);
    }
    return command;
}

/* Puts the orders given on the coming tick into the match's queue. */
static inline void queueScriptedOrders(Match* match, uint32_t* sequence) {
    uint32_t tick = match->world.tick + 1;
    for (size_t index = 0; index < sizeof SCRIPTED_ORDERS / sizeof SCRIPTED_ORDERS[0]; index++) {
        if (SCRIPTED_ORDERS[index].tick != tick) {
            continue;
        }
        Command command = scriptedCommand(match, &SCRIPTED_ORDERS[index], tick);
        command.sequence = (*sequence)++;
        commandQueuePush(&match->queue, &command);
    }
}

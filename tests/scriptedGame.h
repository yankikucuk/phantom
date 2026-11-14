#pragma once

#include "match/match.h"

/*
 * A scripted game on the test map, shared by the replay and determinism
 * tests. The map lists its starting units in a fixed order, so the unit
 * numbers below are the order of map.lua: number 0 is the first player's
 * outpost, numbers 1 to 8 its riflemen and 9 to 11 its scouts, and the
 * second player's units follow as numbers 12 to 23 in the same order.
 */

/* A scripted order says who gives it on which tick, to which units and with what target. */
typedef struct ScriptedOrder {
    uint32_t tick;
    uint8_t player;
    uint8_t type;
    uint32_t firstUnit;
    uint32_t unitCount;
    /* An attack names its target unit, and a move names its target cell. */
    uint32_t targetUnit;
    int32_t targetX;
    int32_t targetY;
} ScriptedOrder;

/*
 * The riflemen of the first player climb over the rock ridge, its scouts
 * drive through the pass, and the second player answers with attacks, so
 * the game covers route finding, avoidance and combat.
 */
static const ScriptedOrder SCRIPTED_ORDERS[] = {
    {5, 0, COMMAND_MOVE, 1, 8, 0, 30, 25},    {5, 0, COMMAND_MOVE, 9, 3, 0, 32, 16},
    {40, 1, COMMAND_ATTACK, 21, 3, 10, 0, 0}, {200, 1, COMMAND_MOVE, 13, 8, 0, 30, 20},
    {320, 0, COMMAND_ATTACK, 1, 8, 13, 0, 0}, {500, 1, COMMAND_ATTACK, 13, 8, 0, 0, 0},
    {700, 0, COMMAND_MOVE, 9, 3, 0, 40, 4},
};

static inline Handle scriptedUnit(const Match* match, uint32_t number) {
    return poolHandleAt(&match->world.entities, number);
}

/* Puts the orders given on the coming tick into the match's queue. */
static inline void queueScriptedOrders(Match* match, uint32_t* sequence) {
    uint32_t tick = match->world.tick + 1;
    for (size_t index = 0; index < sizeof SCRIPTED_ORDERS / sizeof SCRIPTED_ORDERS[0]; index++) {
        const ScriptedOrder* order = &SCRIPTED_ORDERS[index];
        if (order->tick != tick) {
            continue;
        }
        Command command = {
            .tick = tick,
            .sequence = (*sequence)++,
            .type = order->type,
            .player = order->player,
            .targetEntity = scriptedUnit(match, order->targetUnit),
            .targetPosition = {fixedFromInt(order->targetX), fixedFromInt(order->targetY), 0},
            .entityCount = (uint16_t)order->unitCount,
        };
        for (uint32_t unit = 0; unit < order->unitCount; unit++) {
            command.entities[unit] = scriptedUnit(match, order->firstUnit + unit);
        }
        commandQueuePush(&match->queue, &command);
    }
}

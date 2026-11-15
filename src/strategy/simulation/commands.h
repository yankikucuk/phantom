#pragma once

#include "engine/core/handle.h"
#include "strategy/simulation/position.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Commands are the only input that changes the simulation, as
 * inputAndCommands.md decides. The interface of the local player, a
 * replay and later the network and the computer opponent all produce the
 * same commands, and every command has one binary form for replays and
 * the network alike.
 */

typedef enum CommandType {
    /* The move command sends the entities to the target position. */
    COMMAND_MOVE = 1,
    /* The attack command makes the entities attack the target and follow it if they can. */
    COMMAND_ATTACK = 2,
    /* The produce command adds the entity type in the parameter to the queue of one factory. */
    COMMAND_PRODUCE = 3,
    /*
     * The cancel command takes the last order for the entity type in the
     * parameter out of the queue of one factory and refunds what it paid.
     */
    COMMAND_CANCEL = 4,
    /*
     * The place command puts the finished building of the type in the
     * parameter, which waits in the queue of one factory, onto the map with
     * the centre of its footprint at the target position.
     */
    COMMAND_PLACE = 5,
    /* The sell command removes the entities, which must be buildings, and refunds a share. */
    COMMAND_SELL = 6,
    /* The repair command starts repairing the damaged buildings, or stops a running repair. */
    COMMAND_REPAIR = 7,
    /* The rally command sends the units that the factories finish to the target position. */
    COMMAND_RALLY = 8,
    /*
     * The ability command makes the entities use the ability whose number is
     * the parameter, as inputAndCommands.md describes, at the target.
     */
    COMMAND_USE_ABILITY = 9,
    /*
     * The primary command makes each named factory the primary factory of
     * its kind, which is its entity type, for its owner. The interface sends
     * the orders of that kind to the primary factory, as classic games do.
     */
    COMMAND_PRIMARY = 10,
} CommandType;

/*
 * The flags of a move command. An attack move fights every enemy met on
 * the way; a formation move keeps the group's shape, every member going to
 * the target plus its offset from the group's middle at the speed of the
 * slowest member. Other commands take no flags.
 */
typedef enum CommandFlag {
    COMMAND_FLAG_ATTACK_MOVE = 1 << 0,
    COMMAND_FLAG_FORMATION = 1 << 1,
} CommandFlag;

/*
 * The abilities of the command COMMAND_USE_ABILITY. Each names a behaviour
 * of the engine, and the components that a game's definitions give an
 * entity decide whether it has the ability.
 */
typedef enum Ability {
    /* A harvester gathers from the field nearest to the target position. */
    ABILITY_HARVEST = 1,
} Ability;

enum {
    /* A larger selection is split into several commands. */
    COMMAND_MAX_ENTITIES = 64,
    /* The fixed part of the binary form has this many bytes. */
    COMMAND_HEADER_SIZE = 32,
    COMMAND_MAX_ENCODED_SIZE = COMMAND_HEADER_SIZE + 4 * COMMAND_MAX_ENTITIES,
    /* The queue holds the commands of the coming ticks. */
    COMMAND_QUEUE_CAPACITY = 256,
};

/*
 * One command. The tick is the tick on which it takes effect, numbered
 * like World.tick after that tick has run. Commands of the same tick are
 * applied in the order of the player number and then of the sequence
 * number, which each player counts up on its own. The flags are those of
 * CommandFlag for a move command and zero for every other command. The
 * parameter is a number whose meaning depends on the type, such as the
 * entity type to produce or the ability to use, and zero for the others.
 */
typedef struct Command {
    uint32_t tick;
    uint32_t sequence;
    uint8_t type;
    uint8_t player;
    uint16_t flags;
    Handle targetEntity;
    WorldPosition targetPosition;
    uint16_t entityCount;
    uint16_t parameter;
    Handle entities[COMMAND_MAX_ENTITIES];
} Command;

/*
 * Writes the binary form of a command into a buffer that holds at least
 * COMMAND_MAX_ENCODED_SIZE bytes and returns the number of bytes written.
 * All numbers are little-endian.
 */
size_t commandEncode(const Command* command, uint8_t* buffer);

/*
 * Reads a command from its binary form. It returns the number of bytes
 * used, or zero when the bytes are too few or the entity count is too
 * large. The command's contents are checked later by the simulation.
 */
size_t commandDecode(const uint8_t* bytes, size_t size, Command* command);

/* The queue holds the commands that wait for the tick on which they take effect. */
typedef struct CommandQueue {
    uint32_t count;
    Command commands[COMMAND_QUEUE_CAPACITY];
} CommandQueue;

/* Adds a command to the queue. It returns false when the queue is full. */
bool commandQueuePush(CommandQueue* queue, const Command* command);

/*
 * Removes the commands whose tick has come, which are those with a tick no
 * later than the given one, and writes them in the order of application.
 * When more commands are due than the output can hold, the rest stay in
 * the queue for the next tick. It returns the number written.
 */
uint32_t commandQueueTake(CommandQueue* queue, uint32_t tick, Command* commands, uint32_t capacity);

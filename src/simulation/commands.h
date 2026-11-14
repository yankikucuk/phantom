#pragma once

#include "core/handle.h"
#include "simulation/position.h"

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
} CommandType;

enum {
    /* A larger selection is split into several commands. */
    COMMAND_MAX_ENTITIES = 64,
    /* The fixed part of the binary form has this many bytes. */
    COMMAND_HEADER_SIZE = 30,
    COMMAND_MAX_ENCODED_SIZE = COMMAND_HEADER_SIZE + 4 * COMMAND_MAX_ENTITIES,
    /* The queue holds the commands of the coming ticks. */
    COMMAND_QUEUE_CAPACITY = 256,
};

/*
 * One command. The tick is the tick on which it takes effect, numbered
 * like World.tick after that tick has run. Commands of the same tick are
 * applied in the order of the player number and then of the sequence
 * number, which each player counts up on its own. The flags are reserved
 * for queued orders and attack moves and must be zero for now.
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

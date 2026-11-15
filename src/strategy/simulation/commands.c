#include "strategy/simulation/commands.h"

static uint8_t* writeUint16(uint8_t* bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    return bytes + 2;
}

static uint8_t* writeUint32(uint8_t* bytes, uint32_t value) {
    for (int index = 0; index < 4; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
    return bytes + 4;
}

static uint16_t readUint16(const uint8_t* bytes) {
    return (uint16_t)(bytes[0] | bytes[1] << 8);
}

static uint32_t readUint32(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 |
           (uint32_t)bytes[3] << 24;
}

size_t commandEncode(const Command* command, uint8_t* buffer) {
    uint8_t* end = buffer;
    *end++ = command->type;
    *end++ = command->player;
    end = writeUint16(end, command->flags);
    end = writeUint16(end, command->parameter);
    end = writeUint32(end, command->tick);
    end = writeUint32(end, command->sequence);
    end = writeUint32(end, command->targetEntity.value);
    end = writeUint32(end, (uint32_t)command->targetPosition.x);
    end = writeUint32(end, (uint32_t)command->targetPosition.y);
    end = writeUint32(end, (uint32_t)command->targetPosition.z);
    uint16_t count = command->entityCount;
    if (count > COMMAND_MAX_ENTITIES) {
        count = COMMAND_MAX_ENTITIES;
    }
    end = writeUint16(end, count);
    for (uint16_t index = 0; index < count; index++) {
        end = writeUint32(end, command->entities[index].value);
    }
    return (size_t)(end - buffer);
}

size_t commandDecode(const uint8_t* bytes, size_t size, Command* command) {
    if (size < COMMAND_HEADER_SIZE) {
        return 0;
    }
    uint16_t count = readUint16(bytes + 30);
    size_t total = COMMAND_HEADER_SIZE + (size_t)count * 4;
    if (count > COMMAND_MAX_ENTITIES || size < total) {
        return 0;
    }
    *command = (Command){
        .type = bytes[0],
        .player = bytes[1],
        .flags = readUint16(bytes + 2),
        .parameter = readUint16(bytes + 4),
        .tick = readUint32(bytes + 6),
        .sequence = readUint32(bytes + 10),
        .targetEntity = {readUint32(bytes + 14)},
        .targetPosition = {(Fixed)readUint32(bytes + 18), (Fixed)readUint32(bytes + 22),
                           (Fixed)readUint32(bytes + 26)},
        .entityCount = count,
    };
    for (uint16_t index = 0; index < count; index++) {
        command->entities[index].value =
            readUint32(bytes + COMMAND_HEADER_SIZE + (size_t)4 * index);
    }
    return total;
}

bool commandQueuePush(CommandQueue* queue, const Command* command) {
    if (queue->count == COMMAND_QUEUE_CAPACITY) {
        return false;
    }
    queue->commands[queue->count++] = *command;
    return true;
}

static bool appliesBefore(const Command* first, const Command* second) {
    if (first->player != second->player) {
        return first->player < second->player;
    }
    return first->sequence < second->sequence;
}

/* Finds the due command that is applied first, or returns the count when none is due. */
static uint32_t firstDue(const CommandQueue* queue, uint32_t tick) {
    uint32_t best = queue->count;
    for (uint32_t index = 0; index < queue->count; index++) {
        const Command* candidate = &queue->commands[index];
        if (candidate->tick <= tick &&
            (best == queue->count || appliesBefore(candidate, &queue->commands[best]))) {
            best = index;
        }
    }
    return best;
}

uint32_t commandQueueTake(CommandQueue* queue, uint32_t tick, Command* commands,
                          uint32_t capacity) {
    uint32_t taken = 0;
    while (taken < capacity) {
        uint32_t index = firstDue(queue, tick);
        if (index == queue->count) {
            break;
        }
        commands[taken++] = queue->commands[index];
        /* The last command fills the gap, because the order inside the queue does not matter. */
        queue->count--;
        queue->commands[index] = queue->commands[queue->count];
    }
    return taken;
}

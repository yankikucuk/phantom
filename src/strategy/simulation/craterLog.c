#include "strategy/simulation/craterLog.h"

#include <string.h>

/*
 * A crater in the section is its place (i32 each), its turn (u16), the
 * type of its shooter (u16) and the players who saw it (u8), so a section
 * holds a count (u32) and that many records of 13 bytes, the oldest first.
 */

/* Returns a turn for a crater from its place and tick. */
static Angle craterAngle(WorldPosition position, uint32_t tick) {
    uint32_t mixed = (uint32_t)position.x * 2654435761U ^ (uint32_t)position.y * 2246822519U ^
                     tick * 3266489917U;
    return (Angle)(mixed >> 16);
}

/* Returns the players who see the cell of the place now, one bit each. */
static uint8_t seersOf(const World* world, WorldPosition position) {
    uint8_t seers = 0;
    int32_t x = fixedFloor(position.x);
    int32_t y = fixedFloor(position.y);
    for (uint32_t player = 0; player < world->playerCount; player++) {
        if (worldCellSeen(world, (uint8_t)player, x, y)) {
            seers |= (uint8_t)(1U << player);
        }
    }
    return seers;
}

static void add(CraterLog* log, Crater crater) {
    log->craters[log->next] = crater;
    log->next = (log->next + 1) % CRATER_LOG_CAPACITY;
    if (log->count < CRATER_LOG_CAPACITY) {
        log->count++;
    }
}

void craterLogRecord(CraterLog* log, const World* world) {
    for (uint32_t number = 0; number < world->eventCount; number++) {
        const WorldEvent* event = &world->events[number];
        if (event->kind != WORLD_EVENT_IMPACT ||
            event->entityType >= world->definitions.entityTypeCount ||
            world->definitions.entityTypes[event->entityType].weapon.projectile.crater[0] == '\0') {
            continue;
        }
        add(log, (Crater){
                     .x = event->position.x,
                     .y = event->position.y,
                     .angle = craterAngle(event->position, world->tick),
                     .shooterType = event->entityType,
                     .seenBy = seersOf(world, event->position),
                 });
    }
}

const Crater* craterLogAt(const CraterLog* log, uint32_t position) {
    uint32_t oldest = log->count < CRATER_LOG_CAPACITY ? 0 : log->next;
    return &log->craters[(oldest + position) % CRATER_LOG_CAPACITY];
}

void craterLogSave(const CraterLog* log, ByteWriter* writer) {
    byteWriteNumber(writer, log->count, 4);
    for (uint32_t position = 0; position < log->count; position++) {
        const Crater* crater = craterLogAt(log, position);
        byteWriteNumber(writer, (uint32_t)crater->x, 4);
        byteWriteNumber(writer, (uint32_t)crater->y, 4);
        byteWriteNumber(writer, crater->angle, 2);
        byteWriteNumber(writer, crater->shooterType, 2);
        byteWriteNumber(writer, crater->seenBy, 1);
    }
}

bool craterLogRestore(CraterLog* log, const World* world, ByteReader* reader) {
    *log = (CraterLog){0};
    uint64_t count = byteReadNumber(reader, 4);
    if (reader->broken || count > CRATER_LOG_CAPACITY) {
        return false;
    }
    for (uint64_t position = 0; position < count; position++) {
        Crater crater = {
            .x = (Fixed)byteReadNumber(reader, 4),
            .y = (Fixed)byteReadNumber(reader, 4),
            .angle = (Angle)byteReadNumber(reader, 2),
            .shooterType = (uint16_t)byteReadNumber(reader, 2),
            .seenBy = (uint8_t)byteReadNumber(reader, 1),
        };
        if (reader->broken || crater.shooterType >= world->definitions.entityTypeCount) {
            *log = (CraterLog){0};
            return false;
        }
        add(log, crater);
    }
    if (byteReaderRemaining(reader) != 0) {
        *log = (CraterLog){0};
        return false;
    }
    return true;
}

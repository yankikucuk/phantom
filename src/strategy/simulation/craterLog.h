#pragma once

#include "engine/core/byteStream.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The craters that landed projectiles left, as docs/decisions/projectiles.md
 * and decision 56 of the project describe. A projectile whose definition
 * names a crater leaves one where it lands. The log is made from the
 * world's events after every tick, so it is the same on every machine,
 * but it belongs to the picture: it never enters the world's hash or its
 * section of saved games. Saved games keep it in a section of its own,
 * and a player who joins a running game gets it with the game's state.
 *
 * Every crater remembers which players saw it land, so a renderer shows a
 * player only the craters that player saw, and the fog of war never shows
 * where shots fell out of sight.
 */

enum {
    /* The log keeps this many of the newest craters, forgetting the oldest. */
    CRATER_LOG_CAPACITY = 128,
    /* The version of the section that craterLogSave writes. */
    CRATER_LOG_VERSION = 1,
};

typedef struct Crater {
    Fixed x;
    Fixed y;
    /* The turn of the crater's decal, from its place and tick, so craters do not lie alike. */
    Angle angle;
    /* The entity type whose projectile left the crater. */
    uint16_t shooterType;
    /* One bit for every player who saw the crater land, from bit 0 for the first player. */
    uint8_t seenBy;
} Crater;

typedef struct CraterLog {
    uint32_t count;
    /* The slot that the next crater takes, which holds the oldest once the log is full. */
    uint32_t next;
    Crater craters[CRATER_LOG_CAPACITY];
} CraterLog;

/* Adds the craters of the world's last tick, from its impact events in their order. */
void craterLogRecord(CraterLog* log, const World* world);

/* Returns the crater of the position, counted from the oldest kept, which must be below count. */
const Crater* craterLogAt(const CraterLog* log, uint32_t position);

/* Writes the log: its count (u32) and every crater from the oldest, as craterLog.c lists. */
void craterLogSave(const CraterLog* log, ByteWriter* writer);

/* Reads what craterLogSave wrote. It returns false, and leaves the log empty, on bad bytes. */
bool craterLogRestore(CraterLog* log, const World* world, ByteReader* reader);

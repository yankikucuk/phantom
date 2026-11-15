#pragma once

#include "strategy/simulation/commands.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * Replay files with the extension .phr, as fileFormats.md describes. The
 * simulation is deterministic, so a replay stores only how the game
 * started and the commands of every tick, together with a state hash at
 * regular intervals that reveals a replay drifting away from the game.
 *
 * The file starts with a header and continues with records. All numbers
 * are little-endian.
 *
 *   header    "PHANTOMR", format version (u32), ticks per second (u32),
 *             seed (u64), definitions hash (u64), map hash (u64),
 *             hash interval (u32), whether the map's mission runs (u8),
 *             hash of the mission script (u64), whether the fog of war is
 *             on (u8), map name length (u16), map name bytes, and from
 *             the sixth version the size of the saved game the replay
 *             starts from (u32), zero for a game recorded from its start,
 *             and that saved game's bytes, a whole .phs file
 *   commands  kind 1 (u8), tick (u32), count (u16), the commands in their
 *             binary form
 *   hash      kind 2 (u8), tick (u32), state hash after the tick (u64)
 *   end       kind 3 (u8), last tick (u32), state hash after it (u64)
 */

enum {
    /*
     * The second version gave every command its parameter, the third
     * records whether the map's mission script runs, and which script, the
     * fourth whether the fog of war was on, the fifth, with the same
     * layout, is played with hills hiding what lies behind them, the
     * sixth may start from a saved game, and the seventh, with the same
     * layout, is played with waiting units walking toward their goals.
     */
    REPLAY_FORMAT_VERSION = 7,
    REPLAY_MAP_NAME_CAPACITY = 64,
};

/* The header tells how a recorded game started. */
typedef struct ReplayHeader {
    uint32_t ticksPerSecond;
    uint64_t seed;
    uint64_t definitionsHash;
    uint64_t mapHash;
    /* A state hash is stored after every tick whose number is a multiple of this. */
    uint32_t hashInterval;
    /*
     * A game played as a mission runs the map's mission script, whose text
     * has this hash, because the script acts inside the simulation.
     */
    bool mission;
    uint64_t missionHash;
    /* Whether each player saw only what its entities saw; the third version had none. */
    bool fogOfWar;
    /* Whether hills hid what lay behind them, which the versions before the fifth did not. */
    bool heightsBlockSight;
    /* Whether waiting units walked toward their goals, which the versions before the seventh did
     * not. */
    bool waitingUnitsWalk;
    char mapName[REPLAY_MAP_NAME_CAPACITY];
    /*
     * The saved game, a whole .phs file, that a replay of a loaded game
     * starts from, or NULL for one recorded from the game's start. A read
     * header's bytes belong to the reader.
     */
    const uint8_t* startState;
    uint32_t startStateSize;
} ReplayHeader;

/* The writer writes a replay while a game is played. */
typedef struct ReplayWriter {
    FILE* file;
    bool failed;
} ReplayWriter;

/*
 * Creates the file and writes the header. It returns false when that
 * fails, with the file closed and removed.
 */
bool replayWriterOpen(ReplayWriter* writer, const char* path, const ReplayHeader* header);

/* Writes the commands that the given tick applied. */
void replayWriteCommands(ReplayWriter* writer, uint32_t tick, const Command* commands,
                         uint32_t count);

/* Writes the state hash after the given tick. */
void replayWriteHash(ReplayWriter* writer, uint32_t tick, uint64_t hash);

/*
 * Writes the end record and closes the file. It returns false when any
 * write since the opening has failed.
 */
bool replayWriterClose(ReplayWriter* writer, uint32_t lastTick, uint64_t lastHash);

/*
 * Reads a replay tick by tick. The whole file is loaded when it is opened,
 * and the reader owns that memory until replayReaderClose.
 */
typedef struct ReplayReader {
    uint8_t* bytes;
    size_t size;
    size_t offset;
    ReplayHeader header;
    bool ended;
    bool broken;
} ReplayReader;

/*
 * Opens a replay and reads its header. It returns false and writes the
 * reason into the error buffer when the file cannot be read or is not a
 * replay of this format.
 */
bool replayReaderOpen(ReplayReader* reader, const char* path, char* error, size_t errorCapacity);

/* Frees the memory of the reader. */
void replayReaderClose(ReplayReader* reader);

/*
 * Reads the commands that the given tick applies, when the next record
 * holds them, and returns their number. A record that cannot be decoded
 * marks the reader as broken.
 */
uint32_t replayReadCommands(ReplayReader* reader, uint32_t tick, Command* commands,
                            uint32_t capacity);

/*
 * Reads the state hash stored after the given tick, when the next record
 * holds it. The end record counts as well, and reading it marks the end of
 * the replay. It returns false when no hash is stored for the tick.
 */
bool replayReadHash(ReplayReader* reader, uint32_t tick, uint64_t* hash);

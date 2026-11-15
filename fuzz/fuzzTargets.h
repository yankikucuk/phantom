#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The fuzz targets of Phantom: each feeds arbitrary bytes to one reader of
 * outside data and must neither crash nor read or write out of bounds,
 * whatever the bytes are. A target may refuse its input; refusing is the
 * reader's job. The readers that take a file are given the bytes through a
 * scratch file, so their public interfaces stay as they are.
 *
 * The same targets serve two drivers: fuzzSmokeTest in the tests, which
 * runs them over generated seeds and their mutations on every build, and
 * the libFuzzer programs of the fuzz build, described in fuzz/README.md.
 */

typedef void (*FuzzTarget)(const uint8_t* bytes, size_t size);

typedef struct FuzzTargetInfo {
    const char* name;
    FuzzTarget target;
} FuzzTargetInfo;

enum {
    FUZZ_TARGET_COUNT = 7,
};

/* The targets by name, in the order the smoke test runs them. */
extern const FuzzTargetInfo FUZZ_TARGETS[FUZZ_TARGET_COUNT];

/*
 * Loads what the targets need once: the game's definitions and its map
 * crossing, and the folder for scratch files. It returns false when the
 * game cannot be read.
 */
bool fuzzTargetsPrepare(const char* gameFolder, const char* scratchFolder);

/* Releases what fuzzTargetsPrepare loaded. */
void fuzzTargetsRelease(void);

/* Returns the target of the name, or NULL. */
FuzzTarget fuzzTargetNamed(const char* name);

/*
 * Writes valid inputs of a target, the seeds that mutations start from:
 * calls the function for each. The seeds of replays, saved games and
 * world states come from a game played briefly on the map. It returns
 * false when the seeds cannot be made.
 */
typedef void (*FuzzSeedSink)(const uint8_t* bytes, size_t size, void* context);
bool fuzzTargetSeeds(const char* name, FuzzSeedSink sink, void* context);

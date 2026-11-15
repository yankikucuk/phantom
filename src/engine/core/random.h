#pragma once

#include <stdint.h>

/*
 * The engine's random number generator, which is the PCG32 generator by
 * Melissa O'Neill. Its whole state lives in this structure, so every
 * simulation owns its generator, and saving the structure saves the
 * sequence. The C library's rand() is never used, because its sequence
 * differs between platforms.
 */
typedef struct Random {
    uint64_t state;
    uint64_t increment;
} Random;

/*
 * Starts a sequence. Generators with the same seed but different streams
 * produce independent sequences.
 */
void randomSeed(Random* random, uint64_t seed, uint64_t stream);

/* Returns the next 32-bit number of the sequence. */
uint32_t randomNext(Random* random);

/*
 * Returns a number from 0 up to, but not including, the bound, with every
 * value equally likely. The bound must not be zero.
 */
uint32_t randomBelow(Random* random, uint32_t bound);

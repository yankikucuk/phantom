#include "engine/core/random.h"

/* The multiplier of the 64-bit linear congruential step used by PCG32. */
static const uint64_t PCG_MULTIPLIER = 6364136223846793005ULL;

void randomSeed(Random* random, uint64_t seed, uint64_t stream) {
    /* This is the reference seeding procedure, so known sequences match. */
    random->state = 0;
    random->increment = (stream << 1) | 1;
    randomNext(random);
    random->state += seed;
    randomNext(random);
}

uint32_t randomNext(Random* random) {
    uint64_t previous = random->state;
    random->state = previous * PCG_MULTIPLIER + random->increment;
    uint32_t shuffled = (uint32_t)(((previous >> 18) ^ previous) >> 27);
    uint32_t rotation = (uint32_t)(previous >> 59);
    return (shuffled >> rotation) | (shuffled << ((32 - rotation) & 31));
}

uint32_t randomBelow(Random* random, uint32_t bound) {
    /*
     * Numbers below the threshold are rejected, because the range above it
     * is an exact multiple of the bound and so yields every value equally
     * often.
     */
    uint32_t threshold = (0U - bound) % bound;
    for (;;) {
        uint32_t value = randomNext(random);
        if (value >= threshold) {
            return value % bound;
        }
    }
}

bool randomBetween(Random* random, int64_t low, int64_t high, int64_t* result) {
    uint64_t span = (uint64_t)high - (uint64_t)low;
    if (low > high || span >= UINT32_MAX) {
        return false;
    }
    /* low + span is high, so the sum stays in range. */
    *result = low + (int64_t)randomBelow(random, (uint32_t)span + 1);
    return true;
}

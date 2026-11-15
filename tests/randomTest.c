#include "engine/core/random.h"
#include "check.h"

#include <stdint.h>

/*
 * These are the first six numbers that the reference implementation of
 * PCG32 (pcg32-demo from pcg-c-basic) prints for seed 42 and stream 54.
 */
static void testReferenceSequence(void) {
    static const uint32_t expected[] = {0xa15c02b7, 0x7b47f409, 0xba1d3330,
                                        0x83d2f293, 0xbfa4784b, 0xcbed606e};
    Random random;
    randomSeed(&random, 42, 54);
    for (int index = 0; index < 6; index++) {
        CHECK(randomNext(&random) == expected[index]);
    }
}

static void testSameSeedGivesSameSequence(void) {
    Random first;
    Random second;
    Random otherStream;
    randomSeed(&first, 7, 1);
    randomSeed(&second, 7, 1);
    randomSeed(&otherStream, 7, 2);
    int differences = 0;
    for (int index = 0; index < 1000; index++) {
        uint32_t value = randomNext(&first);
        CHECK(value == randomNext(&second));
        differences += value != randomNext(&otherStream);
    }
    CHECK(differences > 990);
}

static void testBelowStaysInRangeAndCoversIt(void) {
    Random random;
    randomSeed(&random, 3, 1);
    int counts[6] = {0};
    for (int index = 0; index < 6000; index++) {
        uint32_t value = randomBelow(&random, 6);
        CHECK(value < 6);
        counts[value]++;
    }
    for (int value = 0; value < 6; value++) {
        CHECK(counts[value] > 800 && counts[value] < 1200);
    }
    CHECK(randomBelow(&random, 1) == 0);
}

/*
 * A range keeps its numbers between its ends, a single number is drawn
 * exactly, and the widest ranges, whose span overflows in signed numbers,
 * are refused without drawing.
 */
static void testBetween(void) {
    Random random;
    randomSeed(&random, 7, 1);
    int64_t result = 0;
    for (int draw = 0; draw < 1000; draw++) {
        CHECK(randomBetween(&random, -3, 4, &result) && result >= -3 && result <= 4);
    }
    CHECK(randomBetween(&random, INT64_MAX, INT64_MAX, &result) && result == INT64_MAX);
    CHECK(randomBetween(&random, INT64_MIN, INT64_MIN + 4294967294LL, &result) &&
          result >= INT64_MIN && result <= INT64_MIN + 4294967294LL);
    Random before = random;
    result = 42;
    CHECK(!randomBetween(&random, INT64_MIN, INT64_MAX, &result) && result == 42);
    CHECK(!randomBetween(&random, 0, 4294967295LL, &result));
    CHECK(!randomBetween(&random, 5, 4, &result));
    CHECK(randomNext(&random) == randomNext(&before));
}

int main(void) {
    testReferenceSequence();
    testBetween();
    testSameSeedGivesSameSequence();
    testBelowStaysInRangeAndCoversIt();
    return EXIT_SUCCESS;
}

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

int main(void) {
    testReferenceSequence();
    testSameSeedGivesSameSequence();
    testBelowStaysInRangeAndCoversIt();
    return EXIT_SUCCESS;
}

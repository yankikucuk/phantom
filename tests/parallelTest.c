/*
 * Tests the parallel jobs of the platform layer: every index of a run must
 * be done exactly once, whatever the number of jobs against the number of
 * cores, and the run must return only once all are done. The loaders of
 * sprite sheets and terrain materials rely on both, since each job writes
 * the image of its own index and the main thread uploads them afterwards.
 */

#include "engine/platform/parallel.h"
#include "check.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    MOST_JOBS = 1000,
};

/* How often each index ran, and a sum that only work done before the return can give. */
typedef struct Counts {
    atomic_uint runs[MOST_JOBS];
    atomic_ullong total;
} Counts;

static void countJob(void* context, uint32_t index) {
    Counts* counts = context;
    atomic_fetch_add(&counts->runs[index], 1);
    /* A little work, so that the threads overlap. */
    unsigned long long value = index;
    for (int step = 0; step < 1000; step++) {
        value = value * 6364136223846793005ULL + 1442695040888963407ULL;
    }
    atomic_fetch_add(&counts->total, (value & 1U) + index);
}

static void checkRun(uint32_t jobCount) {
    static Counts counts;
    unsigned long long expectedFloor = 0;
    for (uint32_t index = 0; index < MOST_JOBS; index++) {
        atomic_store(&counts.runs[index], 0);
        expectedFloor += index < jobCount ? index : 0;
    }
    atomic_store(&counts.total, 0);
    platformRunInParallel(countJob, &counts, jobCount);
    for (uint32_t index = 0; index < MOST_JOBS; index++) {
        CHECK(atomic_load(&counts.runs[index]) == (index < jobCount ? 1U : 0U));
    }
    /* Every job added its index and at most one more, so the sum is complete on return. */
    unsigned long long total = atomic_load(&counts.total);
    CHECK(total >= expectedFloor && total <= expectedFloor + jobCount);
}

int main(void) {
    checkRun(0);
    checkRun(1);
    checkRun(2);
    checkRun(7);
    checkRun(64);
    checkRun(MOST_JOBS);
    puts("parallelTest: every job ran once");
    return EXIT_SUCCESS;
}

/*
 * The libFuzzer driver of one fuzz target, which the fuzz build compiles
 * once per target with FUZZ_TARGET_NAME set to its name. Scratch files go
 * to the folder in the PHANTOM_FUZZ_SCRATCH environment variable, or the
 * current folder.
 */

#include "fuzzTargets.h"

#include <stdio.h>
#include <stdlib.h>

static FuzzTarget target;

/* libFuzzer calls these two functions by these names, so they cannot follow Phantom's naming. */
// NOLINTNEXTLINE(readability-identifier-naming)
int LLVMFuzzerInitialize(int* argumentCount, char*** arguments);
// NOLINTNEXTLINE(readability-identifier-naming)
int LLVMFuzzerTestOneInput(const uint8_t* bytes, size_t size);

// NOLINTNEXTLINE(readability-identifier-naming)
int LLVMFuzzerInitialize(int* argumentCount, char*** arguments) {
    (void)argumentCount;
    (void)arguments;
    const char* scratch = getenv("PHANTOM_FUZZ_SCRATCH");
    target = fuzzTargetNamed(FUZZ_TARGET_NAME);
    if (target == NULL || !fuzzTargetsPrepare(FUZZ_GAME_FOLDER, scratch != NULL ? scratch : ".")) {
        fprintf(stderr, "fuzz: the target %s cannot start\n", FUZZ_TARGET_NAME);
        exit(EXIT_FAILURE);
    }
    return 0;
}

// NOLINTNEXTLINE(readability-identifier-naming)
int LLVMFuzzerTestOneInput(const uint8_t* bytes, size_t size) {
    target(bytes, size);
    return 0;
}

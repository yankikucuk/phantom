#pragma once

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * A tiny assertion helper for the tests. CHECK reports a failed condition
 * with its file and line and ends the test with a failing exit status,
 * which CTest reads. Stopping at the first failure means that later checks
 * never run on top of a broken result, such as a NULL pointer.
 */
#define CHECK(condition) checkCondition((condition), #condition, __FILE__, __LINE__)

static inline void checkCondition(bool passed, const char* text, const char* file, int line) {
    if (!passed) {
        fprintf(stderr, "%s:%d: check failed: %s\n", file, line, text);
        exit(EXIT_FAILURE);
    }
}

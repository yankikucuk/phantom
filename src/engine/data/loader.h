#pragma once

#include "engine/core/fixedPoint.h"
#include "engine/script/script.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The shared helpers of the definition and map loaders. A loader runs Lua
 * files in one sandboxed loading state and reads their tables. Every
 * reading helper reports a missing or malformed value as an error that
 * names the place, such as "unit 'scout': movement.speed must be a
 * positive number", and returns false, so the callers can stop at the
 * first problem.
 */
typedef struct Loader {
    Script* script;
    char* error;
    size_t errorCapacity;
} Loader;

/*
 * Creates the loading state. The error buffer receives the message of the
 * first failure and must outlive the loader. It returns false when the
 * state cannot be created.
 */
bool loaderBegin(Loader* loader, char* error, size_t errorCapacity);

/* Closes the loading state. */
void loaderEnd(Loader* loader);

/* Runs the file at folder/file in the loading state. */
bool loaderRun(Loader* loader, const char* folder, const char* file);

/* Runs Lua source text under the chunk name, such as a file read from a package. */
bool loaderRunText(Loader* loader, const char* chunkName, const char* text);

/* Writes a formatted error message and returns false. */
bool loaderFail(Loader* loader, const char* format, ...);

/* Opens a table that must exist under the key of the innermost table. */
bool loaderOpenTable(Loader* loader, const char* place, const char* key);

/* Opens a global table that must exist. */
bool loaderOpenGlobal(Loader* loader, const char* name);

/* Reads a string that must exist. */
bool loaderText(Loader* loader, const char* place, const char* key, char* buffer, size_t capacity);

/* Reads a string under the key, which leaves the buffer empty when the key is absent. */
bool loaderOptionalText(Loader* loader, const char* place, const char* key, char* buffer,
                        size_t capacity);

/* Reads a whole number that must exist and lie between the two limits. */
bool loaderInteger(Loader* loader, const char* place, const char* key, int64_t minimum,
                   int64_t maximum, int64_t* value);

/* Reads true or false under the key, which leaves the fallback when the key is absent. */
bool loaderOptionalBoolean(Loader* loader, const char* place, const char* key, bool fallback,
                           bool* value);

/* Reads a number that must exist and be greater than zero. */
bool loaderPositive(Loader* loader, const char* place, const char* key, Fixed* value);

/* Reads a number greater than zero under the key, which leaves the fallback when the key is absent.
 */
bool loaderOptionalPositive(Loader* loader, const char* place, const char* key, Fixed fallback,
                            Fixed* value);

/* Reads a number that must exist, of any sign. */
bool loaderNumber(Loader* loader, const char* place, const char* key, Fixed* value);

/* Reads a share that must exist and lie between zero and one, both included. */
bool loaderShare(Loader* loader, const char* place, const char* key, Fixed* value);

/* Converts seconds to whole ticks, rounding to the nearest tick but at least one. */
uint32_t loaderSecondsToTicks(Fixed seconds, uint32_t ticksPerSecond);

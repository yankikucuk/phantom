#include "engine/data/loader.h"

#include <stdarg.h>
#include <stdio.h>

enum {
    PATH_CAPACITY = 1024,
};

/*
 * Definitions and maps are small, so these limits only stop a broken file
 * that would otherwise fill the memory or never finish.
 */
static const ScriptLimits LOADING_LIMITS = {
    .memoryBytes = (size_t)64 * 1024 * 1024,
    .instructions = 200000000,
};

bool loaderBegin(Loader* loader, char* error, size_t errorCapacity) {
    *loader = (Loader){.error = error, .errorCapacity = errorCapacity};
    error[0] = '\0';
    loader->script = scriptCreate(SCRIPT_FOR_LOADING, LOADING_LIMITS);
    if (loader->script == NULL) {
        return loaderFail(loader, "the loading state could not be created");
    }
    return true;
}

void loaderEnd(Loader* loader) {
    scriptDestroy(loader->script);
    loader->script = NULL;
}

bool loaderFail(Loader* loader, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(loader->error, loader->errorCapacity, format, arguments);
    va_end(arguments);
    return false;
}

bool loaderRun(Loader* loader, const char* folder, const char* file) {
    char path[PATH_CAPACITY];
    if (snprintf(path, sizeof path, "%s/%s", folder, file) >= (int)sizeof path) {
        return loaderFail(loader, "the path %s/%s is too long", folder, file);
    }
    if (!scriptRunFile(loader->script, path)) {
        return loaderFail(loader, "%s", scriptError(loader->script));
    }
    return true;
}

bool loaderRunText(Loader* loader, const char* chunkName, const char* text) {
    if (!scriptRunText(loader->script, chunkName, text)) {
        return loaderFail(loader, "%s", scriptError(loader->script));
    }
    return true;
}

bool loaderOpenTable(Loader* loader, const char* place, const char* key) {
    if (!scriptOpenField(loader->script, key)) {
        return loaderFail(loader, "%s: %s must be a table", place, key);
    }
    return true;
}

bool loaderOpenGlobal(Loader* loader, const char* name) {
    if (!scriptOpenGlobal(loader->script, name)) {
        return loaderFail(loader, "the global table %s is missing", name);
    }
    return true;
}

bool loaderText(Loader* loader, const char* place, const char* key, char* buffer, size_t capacity) {
    if (scriptReadText(loader->script, key, buffer, capacity) != SCRIPT_READ_FOUND) {
        return loaderFail(loader, "%s: %s must be a string shorter than %zu characters", place, key,
                          capacity);
    }
    return true;
}

bool loaderOptionalText(Loader* loader, const char* place, const char* key, char* buffer,
                        size_t capacity) {
    buffer[0] = '\0';
    ScriptRead read = scriptReadText(loader->script, key, buffer, capacity);
    if (read == SCRIPT_READ_WRONG_TYPE) {
        return loaderFail(loader, "%s: %s must be a string shorter than %zu characters", place, key,
                          capacity);
    }
    if (read != SCRIPT_READ_FOUND) {
        buffer[0] = '\0';
    }
    return true;
}

bool loaderOptionalBoolean(Loader* loader, const char* place, const char* key, bool fallback,
                           bool* value) {
    *value = fallback;
    ScriptRead read = scriptReadBoolean(loader->script, key, value);
    if (read == SCRIPT_READ_WRONG_TYPE) {
        return loaderFail(loader, "%s: %s must be true or false", place, key);
    }
    return true;
}

bool loaderInteger(Loader* loader, const char* place, const char* key, int64_t minimum,
                   int64_t maximum, int64_t* value) {
    if (scriptReadInteger(loader->script, key, value) != SCRIPT_READ_FOUND || *value < minimum ||
        *value > maximum) {
        return loaderFail(loader, "%s: %s must be a whole number from %lld to %lld", place, key,
                          (long long)minimum, (long long)maximum);
    }
    return true;
}

bool loaderPositive(Loader* loader, const char* place, const char* key, Fixed* value) {
    if (scriptReadFixed(loader->script, key, value) != SCRIPT_READ_FOUND || *value <= 0) {
        return loaderFail(loader, "%s: %s must be a positive number", place, key);
    }
    return true;
}

bool loaderOptionalPositive(Loader* loader, const char* place, const char* key, Fixed fallback,
                            Fixed* value) {
    *value = fallback;
    ScriptRead read = scriptReadFixed(loader->script, key, value);
    if (read == SCRIPT_READ_WRONG_TYPE || (read == SCRIPT_READ_FOUND && *value <= 0)) {
        return loaderFail(loader, "%s: %s must be a positive number", place, key);
    }
    return true;
}

bool loaderNumber(Loader* loader, const char* place, const char* key, Fixed* value) {
    if (scriptReadFixed(loader->script, key, value) != SCRIPT_READ_FOUND) {
        return loaderFail(loader, "%s: %s must be a number between -32768 and 32768", place, key);
    }
    return true;
}

bool loaderShare(Loader* loader, const char* place, const char* key, Fixed* value) {
    if (scriptReadFixed(loader->script, key, value) != SCRIPT_READ_FOUND || *value < 0 ||
        *value > FIXED_ONE) {
        return loaderFail(loader, "%s: %s must be a number from 0 to 1", place, key);
    }
    return true;
}

uint32_t loaderSecondsToTicks(Fixed seconds, uint32_t ticksPerSecond) {
    int64_t ticks = ((int64_t)seconds * ticksPerSecond + FIXED_ONE / 2) / FIXED_ONE;
    return ticks < 1 ? 1 : (uint32_t)ticks;
}

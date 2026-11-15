#include "phantom/component.h"

#include "engine/data/loader.h"
#include "engine/script/script.h"
#include "strategy/data/componentParameters.h"

/*
 * The readers of the tables of a game's components. Each one reads a key
 * of the component's table through the definitions' loader, so a wrong
 * value is reported like any other value of the definitions, with the
 * type and the component it belongs to.
 */

/* Tells whether the component's table holds the key, so the fallback stays when it does not. */
static bool holds(PhantomParameters* reader, const char* key) {
    return key != NULL && scriptHasField(reader->loader->script, key);
}

bool phantomParameterInteger(PhantomParameters* reader, const char* key, int64_t minimum,
                             int64_t maximum, int64_t fallback, int64_t* value) {
    *value = fallback;
    return !holds(reader, key) ||
           loaderInteger(reader->loader, reader->place, key, minimum, maximum, value);
}

bool phantomParameterNumber(PhantomParameters* reader, const char* key, PhantomFixed fallback,
                            PhantomFixed* value) {
    *value = fallback;
    return !holds(reader, key) || loaderNumber(reader->loader, reader->place, key, value);
}

bool phantomParameterBoolean(PhantomParameters* reader, const char* key, bool fallback,
                             bool* value) {
    return loaderOptionalBoolean(reader->loader, reader->place, key, fallback, value);
}

bool phantomParameterTicks(PhantomParameters* reader, const char* key, PhantomFixed fallbackSeconds,
                           uint32_t* ticks) {
    Fixed seconds = fallbackSeconds;
    bool valid =
        !holds(reader, key) || loaderPositive(reader->loader, reader->place, key, &seconds);
    *ticks = loaderSecondsToTicks(seconds, reader->ticksPerSecond);
    return valid;
}

bool phantomParameterFail(PhantomParameters* reader, const char* message) {
    return loaderFail(reader->loader, "%s: %s", reader->place, message != NULL ? message : "");
}

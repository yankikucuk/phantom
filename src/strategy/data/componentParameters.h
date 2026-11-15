#pragma once

#include "engine/data/loader.h"
#include "phantom/component.h"

#include <stdint.h>

/*
 * The reader that a game's component gets for its table in a definition,
 * which the public functions of phantom/component.h read through. The
 * innermost table of the loader is the component's table.
 */
struct PhantomParameters {
    Loader* loader;
    /* The entity type and the component, such as "medic.heal", for messages. */
    char place[96];
    uint32_t ticksPerSecond;
};

#pragma once

#include "phantom/export.h"
#include "phantom/fixed.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Components and systems that a game writes in C, beside the toolkit's
 * own components such as movement, weapons and harvesting.
 *
 * A component has parameters per entity type and a state per entity. An
 * entity type has the component when its table in the definitions holds
 * a table under the component's name, such as
 *
 *     { name = "medic", ..., heal = { amount = 5, radius = 3, every = 2 } }
 *
 * whose values the component's readParameters reads once, while the game
 * loads, into a block of parametersSize bytes. Every entity of such a type
 * gets a block of stateSize bytes, filled with zeros when the entity
 * appears and then by onCreate. Parameters enter the hash of the
 * definitions, and states enter saved games and the world's state hash,
 * both as their bytes, so neither may hold pointers, and a reader or a
 * system writes the fields of a block directly rather than copying a
 * structure whose padding holds whatever lay in memory.
 *
 * A system runs in one of the fixed slots of every tick, or of every
 * interval-th tick, and calls update for every entity that has its
 * component and is not dying, in the order of the entities' slots, which
 * is the same on every machine. Systems of the same slot run in the order
 * of the game's description. An update follows the rules of deterministic
 * code: no floating point, random numbers only from phantomWorldRandom,
 * and nothing that depends on memory addresses, the clock or files.
 */

enum {
    /* A game defines at most this many components and systems. */
    PHANTOM_MAX_COMPONENTS = 16,
    PHANTOM_MAX_SYSTEMS = 16,
    /* The parameters of all of an entity type's components, and their states, fit these sizes. */
    PHANTOM_MAX_PARAMETER_BYTES = 256,
    PHANTOM_MAX_STATE_BYTES = 256,
};

/* Reads the values of a component's table while the game loads. */
typedef struct PhantomParameters PhantomParameters;

/* A running world, which systems pass back to the functions of phantom/world.h. */
typedef struct PhantomWorld PhantomWorld;

typedef struct PhantomComponentDefinition {
    /* The key of the component's table in a definition, from 1 to 31 letters and digits. */
    const char* name;
    /* The parameters of an entity type, which may be NULL when parametersSize is zero. */
    size_t parametersSize;
    bool (*readParameters)(PhantomParameters* reader, void* parameters);
    /* The state of an entity, and what it starts with besides zeros, which may be NULL. */
    size_t stateSize;
    void (*onCreate)(const void* parameters, void* state);
} PhantomComponentDefinition;

/* The moments of a tick at which the game's systems run. */
typedef enum PhantomSlot {
    /* After the tick's commands were applied, before routes are found and entities move. */
    PHANTOM_AFTER_COMMANDS,
    /* After entities moved and were pushed apart, before weapons fire. */
    PHANTOM_AFTER_MOVEMENT,
    /* After the damage of the tick was subtracted, before harvesting and production. */
    PHANTOM_AFTER_COMBAT,
    /* Before the dead entities are removed, at the end of the tick. */
    PHANTOM_BEFORE_REMOVAL,
} PhantomSlot;

typedef struct PhantomSystemDefinition {
    const char* name;
    /* The name of the component whose entities the system visits. */
    const char* component;
    PhantomSlot slot;
    /* The system runs on ticks that this divides; zero and one mean every tick. */
    uint32_t interval;
    void (*update)(PhantomWorld* world, uint32_t entity, const void* parameters, void* state);
} PhantomSystemDefinition;

/*
 * The readers of a component's table. Each reads the value of the key, or
 * keeps the fallback when the key is absent, and returns false after it
 * reported a value of the wrong kind or out of range; readParameters then
 * returns false as well, and the game does not load.
 */
PHANTOM_API bool phantomParameterInteger(PhantomParameters* reader, const char* key,
                                         int64_t minimum, int64_t maximum, int64_t fallback,
                                         int64_t* value);
PHANTOM_API bool phantomParameterNumber(PhantomParameters* reader, const char* key,
                                        PhantomFixed fallback, PhantomFixed* value);
PHANTOM_API bool phantomParameterBoolean(PhantomParameters* reader, const char* key, bool fallback,
                                         bool* value);

/* Reads a duration in seconds and gives it in whole ticks, rounded to the nearest, at least one. */
PHANTOM_API bool phantomParameterTicks(PhantomParameters* reader, const char* key,
                                       PhantomFixed fallbackSeconds, uint32_t* ticks);

/* Reports a problem of the component's own, such as two values that do not fit together. */
PHANTOM_API bool phantomParameterFail(PhantomParameters* reader, const char* message);

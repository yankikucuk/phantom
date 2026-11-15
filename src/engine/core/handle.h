#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * A handle refers to an object in a pool without using a pointer. It packs
 * the slot index into the low 20 bits and a generation counter into the
 * high 12 bits. The pool changes the generation whenever a slot is
 * released, so a handle kept after its object was released no longer
 * matches and is detected as stale.
 */
typedef struct Handle {
    uint32_t value;
} Handle;

enum {
    HANDLE_INDEX_BITS = 20,
    HANDLE_MAX_INDEX = (1 << HANDLE_INDEX_BITS) - 1,
    HANDLE_MAX_GENERATION = (1 << (32 - HANDLE_INDEX_BITS)) - 1,
};

/* The handle with the value zero never refers to an object. */
static const Handle HANDLE_NONE = {0};

/*
 * The accessors below are defined here, inline, because the simulation
 * calls them for every entity on every tick from many files; as calls into
 * another file they were a large share of a tick.
 */

/*
 * Combines an index and a generation into a handle. The generation must
 * lie between 1 and HANDLE_MAX_GENERATION, which keeps every real handle
 * different from HANDLE_NONE.
 */
static inline Handle handleMake(uint32_t index, uint32_t generation) {
    return (Handle){(generation << HANDLE_INDEX_BITS) | (index & HANDLE_MAX_INDEX)};
}

/* Returns the slot index stored in a handle. */
static inline uint32_t handleIndex(Handle handle) {
    return handle.value & HANDLE_MAX_INDEX;
}

/* Returns the generation stored in a handle. */
static inline uint32_t handleGeneration(Handle handle) {
    return handle.value >> HANDLE_INDEX_BITS;
}

/* Tells whether a handle is HANDLE_NONE. */
static inline bool handleIsNone(Handle handle) {
    return handle.value == 0;
}

/* Tells whether two handles are the same. */
static inline bool handleEquals(Handle first, Handle second) {
    return first.value == second.value;
}

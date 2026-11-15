#pragma once

#include "engine/core/stateHash.h"
#include "phantom/component.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The components and systems that a game writes in C, as
 * docs/decisions/engineSdk.md decides. The simulation keeps a component's
 * parameters in its entity types and its states in a block per entity
 * slot, and runs the game's systems at fixed slots of the tick. A game
 * without them simulates, hashes and saves exactly as before.
 */

/* The components and systems of a game's code, which outlive every world that uses them. */
typedef struct SimulationCode {
    const PhantomComponentDefinition* components;
    uint32_t componentCount;
    const PhantomSystemDefinition* systems;
    uint32_t systemCount;
    /*
     * What the toolkit's own systems among them need, such as the runtime
     * of the Lua behaviours of mods, which their updates find here; games
     * leave it NULL.
     */
    void* context;
} SimulationCode;

/*
 * Where every component's parameters lie in an entity type's block and
 * its state in an entity's block, and which component every system
 * visits. The definitions keep it, so a world copies it with them.
 */
typedef struct ComponentLayout {
    uint32_t componentCount;
    uint16_t parameterOffsets[PHANTOM_MAX_COMPONENTS];
    uint16_t stateOffsets[PHANTOM_MAX_COMPONENTS];
    /* The bytes of the states of one entity slot, zero when the game has no states. */
    uint32_t stateStride;
    uint32_t systemCount;
    uint8_t systemComponents[PHANTOM_MAX_SYSTEMS];
} ComponentLayout;

/*
 * Checks the code and lays its components out: names are plain and their
 * own, sizes fit, and every system names a component and a slot. It
 * returns false and writes the reason otherwise. The code may be NULL,
 * which gives an empty layout.
 */
bool gameComponentsLayOut(const SimulationCode* code, ComponentLayout* layout, char* error,
                          size_t errorCapacity);

/* Finds a component of the code by its name; without one it returns -1 */
int32_t gameComponentFind(const SimulationCode* code, const char* name);

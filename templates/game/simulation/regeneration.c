#include "regeneration.h"

#include "phantom/world.h"

/*
 * A component of the game's own: an entity whose type has a table
 * regeneration = { amount = 2, every = 1 } heals itself by the amount once
 * in every period. Its code is simulation code, so it computes with the
 * engine's fixed-point numbers and never with floating point.
 */

typedef struct RegenerationParameters {
    PhantomFixed amount;
    uint32_t every;
} RegenerationParameters;

typedef struct RegenerationState {
    uint32_t wait;
} RegenerationState;

static bool readRegeneration(PhantomParameters* reader, void* parameters) {
    RegenerationParameters* regeneration = parameters;
    return phantomParameterNumber(reader, "amount", PHANTOM_FIXED_ONE, &regeneration->amount) &&
           phantomParameterTicks(reader, "every", PHANTOM_FIXED_ONE, &regeneration->every);
}

static void startRegeneration(const void* parameters, void* state) {
    ((RegenerationState*)state)->wait = ((const RegenerationParameters*)parameters)->every;
}

static void regenerate(PhantomWorld* world, uint32_t entity, const void* parameters, void* state) {
    const RegenerationParameters* regeneration = parameters;
    RegenerationState* waiting = state;
    if (--waiting->wait == 0) {
        waiting->wait = regeneration->every;
        phantomEntityHeal(world, entity, regeneration->amount);
    }
}

const PhantomComponentDefinition REGENERATION_COMPONENT = {
    .name = "regeneration",
    .parametersSize = sizeof(RegenerationParameters),
    .readParameters = readRegeneration,
    .stateSize = sizeof(RegenerationState),
    .onCreate = startRegeneration,
};

const PhantomSystemDefinition REGENERATION_SYSTEM = {
    .name = "regeneration",
    .component = "regeneration",
    .slot = PHANTOM_AFTER_COMBAT,
    .update = regenerate,
};

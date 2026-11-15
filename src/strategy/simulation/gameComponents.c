#include "strategy/simulation/gameComponents.h"

#include <stdio.h>
#include <string.h>

enum {
    /* Every block starts on a multiple of this, so a game's structures keep their alignment. */
    BLOCK_ALIGNMENT = 8,
    NAME_CAPACITY = 32,
};

static size_t alignUp(size_t size) {
    return (size + BLOCK_ALIGNMENT - 1) / BLOCK_ALIGNMENT * BLOCK_ALIGNMENT;
}

/* Tells whether a name holds from 1 to 31 letters and digits and starts with a small letter. */
static bool isPlainName(const char* name) {
    if (name == NULL || name[0] < 'a' || name[0] > 'z' || strlen(name) >= NAME_CAPACITY) {
        return false;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return false;
        }
    }
    return true;
}

int32_t gameComponentFind(const SimulationCode* code, const char* name) {
    for (uint32_t number = 0; code != NULL && name != NULL && number < code->componentCount;
         number++) {
        if (strcmp(code->components[number].name, name) == 0) {
            return (int32_t)number;
        }
    }
    return -1;
}

static bool layOutComponents(const SimulationCode* code, ComponentLayout* layout, char* error,
                             size_t errorCapacity) {
    size_t parameters = 0;
    size_t states = 0;
    for (uint32_t number = 0; number < code->componentCount; number++) {
        const PhantomComponentDefinition* component = &code->components[number];
        if (!isPlainName(component->name)) {
            snprintf(error, errorCapacity,
                     "component %u needs a name of 1 to 31 letters and digits that starts with a "
                     "small letter",
                     number + 1);
            return false;
        }
        if (gameComponentFind(code, component->name) != (int32_t)number) {
            snprintf(error, errorCapacity, "two components are named %s", component->name);
            return false;
        }
        if (component->parametersSize > 0 && component->readParameters == NULL) {
            snprintf(error, errorCapacity, "the component %s has parameters but no reader",
                     component->name);
            return false;
        }
        layout->parameterOffsets[number] = (uint16_t)parameters;
        layout->stateOffsets[number] = (uint16_t)states;
        parameters = alignUp(parameters + component->parametersSize);
        states = alignUp(states + component->stateSize);
        if (parameters > PHANTOM_MAX_PARAMETER_BYTES || states > PHANTOM_MAX_STATE_BYTES) {
            snprintf(error, errorCapacity,
                     "the components' parameters or states exceed %d bytes, from %s on",
                     PHANTOM_MAX_STATE_BYTES, component->name);
            return false;
        }
    }
    layout->componentCount = code->componentCount;
    layout->stateStride = (uint32_t)states;
    return true;
}

static bool layOutSystems(const SimulationCode* code, ComponentLayout* layout, char* error,
                          size_t errorCapacity) {
    for (uint32_t number = 0; number < code->systemCount; number++) {
        const PhantomSystemDefinition* system = &code->systems[number];
        int32_t component = gameComponentFind(code, system->component);
        if (component < 0 || system->update == NULL) {
            snprintf(error, errorCapacity,
                     "system %u needs an update and the name of one of the game's components",
                     number + 1);
            return false;
        }
        if (system->slot > PHANTOM_BEFORE_REMOVAL) {
            snprintf(error, errorCapacity, "system %u runs in a slot that does not exist",
                     number + 1);
            return false;
        }
        layout->systemComponents[number] = (uint8_t)component;
    }
    layout->systemCount = code->systemCount;
    return true;
}

bool gameComponentsLayOut(const SimulationCode* code, ComponentLayout* layout, char* error,
                          size_t errorCapacity) {
    *layout = (ComponentLayout){0};
    if (code == NULL) {
        return true;
    }
    if (code->componentCount > PHANTOM_MAX_COMPONENTS || code->systemCount > PHANTOM_MAX_SYSTEMS ||
        (code->componentCount > 0 && code->components == NULL) ||
        (code->systemCount > 0 && code->systems == NULL)) {
        snprintf(error, errorCapacity, "a game has at most %d components and %d systems",
                 PHANTOM_MAX_COMPONENTS, PHANTOM_MAX_SYSTEMS);
        return false;
    }
    return layOutComponents(code, layout, error, errorCapacity) &&
           layOutSystems(code, layout, error, errorCapacity);
}

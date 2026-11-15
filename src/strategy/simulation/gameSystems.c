#include "strategy/simulation/gameSystems.h"

#include "strategy/simulation/systems.h"

#include <string.h>

uint8_t* gameStateOf(const World* world, uint32_t index, uint32_t component) {
    const ComponentLayout* layout = &world->definitions.componentLayout;
    return world->gameStates + (size_t)index * layout->stateStride +
           layout->stateOffsets[component];
}

const uint8_t* gameParametersOf(const GameDefinitions* definitions, uint16_t type,
                                uint32_t component) {
    return definitions->entityTypes[type].gameParameters +
           definitions->componentLayout.parameterOffsets[component];
}

bool gameHasComponent(const World* world, uint32_t index, uint32_t component) {
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
    return (type->gameComponents & 1U << component) != 0;
}

void gameStartEntity(World* world, uint32_t index) {
    const ComponentLayout* layout = &world->definitions.componentLayout;
    if (layout->stateStride == 0) {
        return;
    }
    memset(world->gameStates + (size_t)index * layout->stateStride, 0, layout->stateStride);
    const SimulationCode* code = world->definitions.code;
    for (uint32_t component = 0; component < layout->componentCount; component++) {
        const PhantomComponentDefinition* definition = &code->components[component];
        if (definition->onCreate != NULL && gameHasComponent(world, index, component)) {
            definition->onCreate(
                gameParametersOf(&world->definitions, world->entityTypes[index], component),
                gameStateOf(world, index, component));
        }
    }
}

/* Lets the system update every entity with its component that is not dying, in slot order. */
static void runSystem(World* world, uint32_t number) {
    const PhantomSystemDefinition* system = &world->definitions.code->systems[number];
    if (system->interval > 1 && world->tick % system->interval != 0) {
        return;
    }
    uint32_t component = world->definitions.componentLayout.systemComponents[number];
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || record->dying || !gameHasComponent(world, index, component)) {
            continue;
        }
        Handle entity = poolHandleAt(&world->entities, index);
        system->update((PhantomWorld*)world, entity.value,
                       gameParametersOf(&world->definitions, world->entityTypes[index], component),
                       gameStateOf(world, index, component));
    }
}

void runGameSystems(World* world, PhantomSlot slot) {
    const SimulationCode* code = world->definitions.code;
    for (uint32_t number = 0; code != NULL && number < code->systemCount; number++) {
        if (code->systems[number].slot == slot) {
            runSystem(world, number);
        }
    }
}

void hashGameStates(StateHash* hash, const World* world, uint32_t index) {
    uint32_t stride = world->definitions.componentLayout.stateStride;
    if (stride > 0) {
        stateHashBytes(hash, world->gameStates + (size_t)index * stride, stride);
    }
}

bool gameEntityDamage(World* world, Handle entity, Fixed amount) {
    int32_t index = livingIndex(world, entity);
    if (index < 0 || amount <= 0) {
        return false;
    }
    Fixed* pending = &world->pendingDamage[index];
    *pending = *pending > FIXED_MAX - amount ? FIXED_MAX : *pending + amount;
    return true;
}

bool gameEntityHeal(World* world, Handle entity, Fixed amount) {
    int32_t index = livingIndex(world, entity);
    if (index < 0 || amount <= 0) {
        return false;
    }
    Fixed maximum = world->definitions.entityTypes[world->entityTypes[index]].health.maximum;
    Fixed* health = &world->healths[index];
    *health = *health > maximum - amount ? maximum : *health + amount;
    return true;
}

size_t gameEntitiesNear(const World* world, Fixed x, Fixed y, Fixed radius, uint32_t* ids,
                        size_t capacity) {
    size_t count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || record->dying) {
            continue;
        }
        WorldPosition position = world->positions[index];
        if (fixedLength(position.x - x, position.y - y) > radius) {
            continue;
        }
        if (ids != NULL && count < capacity) {
            ids[count] = poolHandleAt(&world->entities, index).value;
        }
        count++;
    }
    return count;
}

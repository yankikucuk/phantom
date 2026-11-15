#include "phantom/world.h"

#include "strategy/simulation/gameSystems.h"
#include "strategy/simulation/systems.h"

/*
 * The public functions that a game's systems use on the world while a tick
 * runs. The world is the simulation's own, so every function works in the
 * simulation's fixed-point numbers and leaves out dying entities.
 */

static World* runtimeOf(PhantomWorld* world) {
    return (World*)world;
}

static const World* readRuntimeOf(const PhantomWorld* world) {
    return (const World*)world;
}

/* Returns the slot of the living entity that is not dying, or -1. */
static int32_t slotOf(const PhantomWorld* world, uint32_t entity) {
    return livingIndex(readRuntimeOf(world), (Handle){entity});
}

uint32_t phantomWorldTick(const PhantomWorld* world) {
    return readRuntimeOf(world)->tick;
}

uint32_t phantomWorldTicksPerSecond(const PhantomWorld* world) {
    return readRuntimeOf(world)->definitions.ticksPerSecond;
}

int64_t phantomWorldRandom(PhantomWorld* world, int64_t low, int64_t high) {
    if (low > high || high - low >= (int64_t)UINT32_MAX) {
        return low;
    }
    return low + (int64_t)randomBelow(&runtimeOf(world)->random, (uint32_t)(high - low + 1));
}

bool phantomEntityAlive(const PhantomWorld* world, uint32_t entity) {
    return slotOf(world, entity) >= 0;
}

const char* phantomEntityType(const PhantomWorld* world, uint32_t entity) {
    int32_t index = slotOf(world, entity);
    const World* runtime = readRuntimeOf(world);
    return index < 0 ? NULL : runtime->definitions.entityTypes[runtime->entityTypes[index]].name;
}

int phantomEntityOwner(const PhantomWorld* world, uint32_t entity) {
    int32_t index = slotOf(world, entity);
    return index < 0 ? 0 : readRuntimeOf(world)->owners[index] + 1;
}

bool phantomEntityIsBuilding(const PhantomWorld* world, uint32_t entity) {
    const EntityRecord* record = worldEntity(readRuntimeOf(world), (Handle){entity});
    return slotOf(world, entity) >= 0 && (record->components & COMPONENT_BUILDING) != 0;
}

bool phantomEntityPosition(const PhantomWorld* world, uint32_t entity, PhantomFixed* x,
                           PhantomFixed* y) {
    int32_t index = slotOf(world, entity);
    if (index < 0) {
        return false;
    }
    WorldPosition position = readRuntimeOf(world)->positions[index];
    *x = position.x;
    *y = position.y;
    return true;
}

PhantomFixed phantomEntityHealth(const PhantomWorld* world, uint32_t entity) {
    int32_t index = slotOf(world, entity);
    return index < 0 ? 0 : readRuntimeOf(world)->healths[index];
}

PhantomFixed phantomEntityMaxHealth(const PhantomWorld* world, uint32_t entity) {
    int32_t index = slotOf(world, entity);
    const World* runtime = readRuntimeOf(world);
    return index < 0 ? 0
                     : runtime->definitions.entityTypes[runtime->entityTypes[index]].health.maximum;
}

bool phantomEntityDamage(PhantomWorld* world, uint32_t entity, PhantomFixed amount) {
    int32_t index = slotOf(world, entity);
    if (index < 0 || amount <= 0) {
        return false;
    }
    Fixed* pending = &runtimeOf(world)->pendingDamage[index];
    *pending = *pending > FIXED_MAX - amount ? FIXED_MAX : *pending + amount;
    return true;
}

bool phantomEntityHeal(PhantomWorld* world, uint32_t entity, PhantomFixed amount) {
    int32_t index = slotOf(world, entity);
    if (index < 0 || amount <= 0) {
        return false;
    }
    Fixed maximum = phantomEntityMaxHealth(world, entity);
    Fixed* health = &runtimeOf(world)->healths[index];
    *health = *health > maximum - amount ? maximum : *health + amount;
    return true;
}

size_t phantomWorldEntitiesNear(const PhantomWorld* world, PhantomFixed x, PhantomFixed y,
                                PhantomFixed radius, uint32_t* entities, size_t capacity) {
    const World* runtime = readRuntimeOf(world);
    size_t count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(runtime, index);
        if (record == NULL || record->dying) {
            continue;
        }
        WorldPosition position = runtime->positions[index];
        if (fixedLength(position.x - x, position.y - y) > radius) {
            continue;
        }
        if (entities != NULL && count < capacity) {
            entities[count] = poolHandleAt(&runtime->entities, index).value;
        }
        count++;
    }
    return count;
}

/* Finds the component of the name that the entity has, and gives its slot, or returns -1. */
static int32_t componentOf(const PhantomWorld* world, uint32_t entity, const char* name,
                           int32_t* index) {
    const World* runtime = readRuntimeOf(world);
    *index = slotOf(world, entity);
    int32_t component = gameComponentFind(runtime->definitions.code, name);
    if (*index < 0 || component < 0 ||
        !gameHasComponent(runtime, (uint32_t)*index, (uint32_t)component)) {
        return -1;
    }
    return component;
}

const void* phantomEntityParameters(const PhantomWorld* world, uint32_t entity,
                                    const char* component) {
    int32_t index = -1;
    int32_t number = componentOf(world, entity, component, &index);
    const World* runtime = readRuntimeOf(world);
    return number < 0 ? NULL
                      : gameParametersOf(&runtime->definitions, runtime->entityTypes[index],
                                         (uint32_t)number);
}

void* phantomEntityState(PhantomWorld* world, uint32_t entity, const char* component) {
    int32_t index = -1;
    int32_t number = componentOf(world, entity, component, &index);
    return number < 0 ? NULL : gameStateOf(readRuntimeOf(world), (uint32_t)index, (uint32_t)number);
}

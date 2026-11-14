#include "simulation/world.h"

#include "core/stateHash.h"

#include <stdalign.h>
#include <stddef.h>

typedef struct Entity {
    WorldPosition position;
    WorldPosition target;
} Entity;

/*
 * The arena is sized for the entity pool and its bookkeeping, with room to
 * spare for the alignment of each array.
 */
static const size_t ARENA_CAPACITY =
    WORLD_MAX_ENTITIES * (sizeof(Entity) + sizeof(uint16_t) + sizeof(bool) + sizeof(uint32_t)) +
    4 * alignof(max_align_t);

/* The generator stream of the world, so that later systems can use others. */
static const uint64_t WORLD_RANDOM_STREAM = 1;

bool worldCreate(World* world, uint64_t seed, uint32_t ticksPerSecond) {
    *world = (World){0};
    if (ticksPerSecond == 0 || !arenaCreate(&world->arena, ARENA_CAPACITY)) {
        return false;
    }
    if (!poolCreate(&world->entities, &world->arena, sizeof(Entity), WORLD_MAX_ENTITIES)) {
        arenaDestroy(&world->arena);
        return false;
    }
    randomSeed(&world->random, seed, WORLD_RANDOM_STREAM);
    world->stepPerTick = fixedFromRatio(WORLD_WALKING_SPEED, (int32_t)ticksPerSecond);
    return true;
}

void worldDestroy(World* world) {
    arenaDestroy(&world->arena);
    *world = (World){0};
}

static Fixed clampToWorld(Fixed value) {
    if (value < 0) {
        return 0;
    }
    if (value > fixedFromInt(WORLD_SIZE)) {
        return fixedFromInt(WORLD_SIZE);
    }
    return value;
}

static WorldPosition clampPosition(WorldPosition position) {
    return (WorldPosition){clampToWorld(position.x), clampToWorld(position.y), 0};
}

static WorldPosition randomPosition(Random* random) {
    uint32_t range = (uint32_t)fixedFromInt(WORLD_SIZE);
    return (WorldPosition){(Fixed)randomBelow(random, range), (Fixed)randomBelow(random, range), 0};
}

Handle worldSpawn(World* world, WorldPosition position) {
    Handle handle = poolAcquire(&world->entities);
    Entity* entity = poolGet(&world->entities, handle);
    if (entity != NULL) {
        entity->position = clampPosition(position);
        entity->target = entity->position;
    }
    return handle;
}

static void applyCommands(World* world, const MoveCommand* commands, uint32_t commandCount) {
    for (uint32_t index = 0; index < commandCount; index++) {
        Entity* entity = poolGet(&world->entities, commands[index].entity);
        if (entity != NULL) {
            entity->target = clampPosition(commands[index].target);
        }
    }
}

/*
 * Moves an entity one step toward its target. An entity that arrives picks
 * a new random target, so that it keeps wandering without commands.
 */
static void walk(World* world, Entity* entity) {
    Fixed deltaX = entity->target.x - entity->position.x;
    Fixed deltaY = entity->target.y - entity->position.y;
    uint64_t squaredDistance =
        (uint64_t)((int64_t)deltaX * deltaX) + (uint64_t)((int64_t)deltaY * deltaY);
    Fixed distance = (Fixed)integerSquareRoot(squaredDistance);
    if (distance <= world->stepPerTick) {
        entity->position = entity->target;
        entity->target = randomPosition(&world->random);
        return;
    }
    Fixed share = fixedDivide(world->stepPerTick, distance);
    entity->position.x += fixedMultiply(deltaX, share);
    entity->position.y += fixedMultiply(deltaY, share);
}

void worldTick(World* world, const MoveCommand* commands, uint32_t commandCount) {
    applyCommands(world, commands, commandCount);
    for (uint32_t index = 0; index < world->entities.capacity; index++) {
        Entity* entity = poolGet(&world->entities, poolHandleAt(&world->entities, index));
        if (entity != NULL) {
            walk(world, entity);
        }
    }
    world->tick++;
}

static void hashPosition(StateHash* hash, WorldPosition position) {
    stateHashUint32(hash, (uint32_t)position.x);
    stateHashUint32(hash, (uint32_t)position.y);
    stateHashUint32(hash, (uint32_t)position.z);
}

uint64_t worldHash(const World* world) {
    StateHash hash = stateHashBegin();
    stateHashUint32(&hash, world->tick);
    stateHashUint64(&hash, world->random.state);
    stateHashUint64(&hash, world->random.increment);
    for (uint32_t index = 0; index < world->entities.capacity; index++) {
        Handle handle = poolHandleAt(&world->entities, index);
        const Entity* entity = poolGet(&world->entities, handle);
        if (entity != NULL) {
            stateHashUint32(&hash, handle.value);
            hashPosition(&hash, entity->position);
            hashPosition(&hash, entity->target);
        }
    }
    return hash.value;
}

void worldPublish(const World* world, WorldSnapshot* snapshot) {
    snapshot->tick = world->tick;
    snapshot->entityCount = 0;
    for (uint32_t index = 0; index < world->entities.capacity; index++) {
        Handle handle = poolHandleAt(&world->entities, index);
        const Entity* entity = poolGet(&world->entities, handle);
        if (entity != NULL) {
            snapshot->entities[snapshot->entityCount] = (EntityView){handle, entity->position};
            snapshot->entityCount++;
        }
    }
}

#pragma once

#include "core/arena.h"
#include "core/fixedPoint.h"
#include "core/handle.h"
#include "core/pool.h"
#include "core/random.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The first world of the engine is deliberately small: entities that walk
 * toward a target and pick a new random target when they arrive. It is
 * enough to prove that the simulation is deterministic and to give the
 * renderer something that moves.
 */

enum {
    WORLD_MAX_ENTITIES = 256,
    /* The world is a square with this many world units on each side. */
    WORLD_SIZE = 64,
    /* Entities walk this many world units per second. */
    WORLD_WALKING_SPEED = 8,
};

/* A position in world units. The ground is flat, so z stays zero for now. */
typedef struct WorldPosition {
    Fixed x;
    Fixed y;
    Fixed z;
} WorldPosition;

/*
 * A command that sends an entity to a target. Commands are the only input
 * that changes the world.
 */
typedef struct MoveCommand {
    Handle entity;
    WorldPosition target;
} MoveCommand;

/* The part of an entity that a renderer may see. */
typedef struct EntityView {
    Handle entity;
    WorldPosition position;
} EntityView;

/*
 * The read-only description of the world that the simulation publishes
 * after each tick. Renderers read only this description, never the world
 * itself, so data flows from the simulation to the renderer only.
 */
typedef struct WorldSnapshot {
    uint32_t tick;
    uint32_t entityCount;
    EntityView entities[WORLD_MAX_ENTITIES];
} WorldSnapshot;

/*
 * The complete state of a simulation. All of its memory is taken from its
 * own arena when it is created, so a tick never allocates.
 */
typedef struct World {
    Arena arena;
    Pool entities;
    Random random;
    uint32_t tick;
    Fixed stepPerTick;
} World;

/*
 * Creates an empty world that runs at the given number of ticks per
 * second. It returns false when memory runs out or the tick rate is zero,
 * and nothing needs to be destroyed in that case.
 */
bool worldCreate(World* world, uint64_t seed, uint32_t ticksPerSecond);

/* Releases all memory of the world. */
void worldDestroy(World* world);

/*
 * Adds an entity at the given position and returns its handle, or
 * HANDLE_NONE when the world is full.
 */
Handle worldSpawn(World* world, WorldPosition position);

/*
 * Advances the world by one tick. The commands are applied first, in the
 * order given. A command whose handle is stale is ignored, and its target
 * is clamped to the world.
 */
void worldTick(World* world, const MoveCommand* commands, uint32_t commandCount);

/* Returns the state hash of the whole world. */
uint64_t worldHash(const World* world);

/* Writes the description of the world for renderers into a snapshot. */
void worldPublish(const World* world, WorldSnapshot* snapshot);

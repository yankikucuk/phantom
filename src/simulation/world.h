#pragma once

#include "core/angle.h"
#include "core/arena.h"
#include "core/fixedPoint.h"
#include "core/handle.h"
#include "core/pool.h"
#include "core/random.h"
#include "simulation/clusterMap.h"
#include "simulation/commands.h"
#include "simulation/definitions.h"
#include "simulation/flowField.h"
#include "simulation/grid.h"
#include "simulation/position.h"
#include "simulation/routeFinding.h"
#include "simulation/routePlanner.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The deterministic game simulation, built as the small entity component
 * system of entityModel.md. An entity is a handle into a pool. The data
 * that every tick reads, which is position, facing, owner, entity type and
 * health, lives in packed arrays indexed by the handle's slot, and the
 * abilities of an entity are components chosen by its definition. The
 * systems run once per tick in the fixed order of a single table, and each
 * visits the entities in the order of their index.
 */

enum {
    WORLD_MAX_ENTITIES = 4096,
    WORLD_MAX_PLAYERS = 8,
    /* One tick applies at most this many commands. */
    WORLD_MAX_COMMANDS_PER_TICK = 64,
    /* A route keeps this many waypoints, and a longer one is continued later. */
    WORLD_MAX_WAYPOINTS = 32,
};

/* These are the states of a moving entity. */
typedef enum MovementState {
    MOVEMENT_IDLE,
    /* The entity has a goal and waits for its route. */
    MOVEMENT_WAITING,
    MOVEMENT_FOLLOWING,
    /* The entity follows its group's flow field, or waits until the field is ready. */
    MOVEMENT_FLOWING,
} MovementState;

/* This is the movement component of an entity. */
typedef struct Movement {
    WorldPosition goal;
    /* The current route ends here, which is the goal whenever the goal can be reached. */
    WorldPosition routeEnd;
    uint32_t waypoints[WORLD_MAX_WAYPOINTS];
    uint8_t waypointCount;
    uint8_t nextWaypoint;
    uint8_t state;
    /* This tells whether the waypoints reach the end of the route. */
    bool routeComplete;
    /* This is true while a route request for the entity is queued or searched. */
    bool routeRequested;
    /* This is the slot of the flow field the entity follows, plus one, or zero for none. */
    uint8_t flowField;
    /* This counts the ticks without progress toward the goal, which reveals a blocked path. */
    uint16_t stalledTicks;
    Fixed closestDistance;
} Movement;

/* This is the weapon component of an entity. */
typedef struct Weapon {
    Handle target;
    /* This is true when a command ordered the target, and the entity then follows it. */
    bool ordered;
    uint32_t cooldown;
    /* Renderers show the tick of the last shot and the point that it hit. */
    uint32_t lastShotTick;
    WorldPosition shotAt;
} Weapon;

/* The pool keeps this record for each entity: its components and whether it dies. */
typedef struct EntityRecord {
    uint32_t components;
    bool dying;
} EntityRecord;

/* The part of an entity that a renderer may see. */
typedef struct EntityView {
    Handle entity;
    WorldPosition position;
    Angle facing;
    /* The turret's facing, which equals the facing when the entity has no turret. */
    Angle turretFacing;
    uint8_t owner;
    uint16_t entityType;
    Fixed health;
    /* This is true while the entity travels along a route or a ready flow field. */
    bool moving;
    uint32_t lastShotTick;
    WorldPosition shotAt;
} EntityView;

/*
 * The read-only description of the world that the simulation publishes
 * after each tick. Renderers read only this description, never the world
 * itself, so data flows from the simulation to the renderer only. The
 * entities appear in the order of their index.
 */
typedef struct WorldSnapshot {
    uint32_t tick;
    uint32_t entityCount;
    EntityView entities[WORLD_MAX_ENTITIES];
} WorldSnapshot;

/* The neighbour grid links the entities of each square of cells into a list. */
typedef struct NeighbourGrid {
    uint32_t width;
    uint32_t height;
    int32_t* first;
    int32_t* next;
} NeighbourGrid;

/*
 * The complete state of a simulation. All of its memory is taken from its
 * own arena when it is created, so a tick never allocates.
 */
typedef struct World {
    Arena arena;
    GameDefinitions definitions;
    Grid grid;
    /* The route finder serves every search inside a cluster, which finishes at once. */
    RouteFinder routeFinder;
    ClusterMap clusters;
    RoutePlanner planner;
    FlowFields flowFields;
    NeighbourGrid neighbours;
    Pool entities;
    WorldPosition* positions;
    Angle* facings;
    /* Turrets face the world in these angles, not relative to the hull. */
    Angle* turretFacings;
    uint8_t* owners;
    uint16_t* entityTypes;
    Fixed* healths;
    Movement* movements;
    Weapon* weapons;
    Fixed* pendingDamage;
    WorldPosition* pushes;
    /* The route requests form a ring of entity handles. */
    Handle* routeRequests;
    uint32_t routeRequestFirst;
    uint32_t routeRequestCount;
    /* These name the entity whose route is being planned and the goal of that plan. */
    Handle routeSearchEntity;
    WorldPosition routeSearchGoal;
    uint32_t playerCount;
    Random random;
    uint32_t tick;
    /* Only the command system reads the commands of the running tick. */
    const Command* tickCommands;
    uint32_t tickCommandCount;
} World;

/*
 * Creates a world for the map described by its size and its terrain
 * classes, row by row from the southern edge, for the given number of
 * players. The definitions are copied. It returns false when memory runs
 * out or the arguments are out of range, and nothing needs to be
 * destroyed in that case.
 */
bool worldCreate(World* world, const GameDefinitions* definitions, uint32_t width, uint32_t height,
                 const uint8_t* terrain, uint32_t playerCount, uint64_t seed);

/* Releases all memory of the world. */
void worldDestroy(World* world);

/*
 * Adds an entity of the given type for a player and returns its handle, or
 * HANDLE_NONE when the world is full or an argument is out of range.
 */
Handle worldSpawn(World* world, uint16_t entityType, uint8_t owner, WorldPosition position,
                  Angle facing);

/*
 * Advances the world by one tick. The commands must be in the order of
 * application, and invalid commands are ignored, as described in
 * inputAndCommands.md.
 */
void worldTick(World* world, const Command* commands, uint32_t commandCount);

/* Returns the record of a live entity, or NULL when the handle is stale. */
EntityRecord* worldEntity(const World* world, Handle entity);

/* Returns the state hash of the whole world. */
uint64_t worldHash(const World* world);

/* Writes the description of the world for renderers into a snapshot. */
void worldPublish(const World* world, WorldSnapshot* snapshot);

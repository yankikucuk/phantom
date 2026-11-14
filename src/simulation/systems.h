#pragma once

#include "simulation/world.h"

/*
 * The systems of the simulation and the helpers they share. This header is
 * internal to src/simulation. worldTick runs the systems in the order of
 * the table in world.c, which is the order in which they are listed here.
 */

/* Applies the tick's commands after checking each of them. */
void applyCommands(World* world);

/* Works on the queued route requests within the route budget of a tick. */
void findRoutes(World* world);

/* Turns entities toward their next waypoint and moves them along their route. */
void moveEntities(World* world);

/* Pushes overlapping entities apart, which is the simple local avoidance. */
void separateEntities(World* world);

/* Picks targets, follows ordered targets and fires the weapons that are ready. */
void fireWeapons(World* world);

/* Subtracts the damage of the tick and marks the entities that die. */
void applyDamage(World* world);

/* Removes the entities marked as dying, which happens only at the end of a tick. */
void removeDeadEntities(World* world);

/* Returns the record of the live entity in the slot, or NULL when the slot is free. */
EntityRecord* entityAtIndex(const World* world, uint32_t index);

/* Returns the slot of a live entity that is not dying, or -1 when there is none. */
int32_t livingIndex(const World* world, Handle entity);

/* Sets a new goal for a moving entity and queues a route request for it. */
void requestRoute(World* world, uint32_t index, WorldPosition goal);

/* Stops an entity where it stands. */
void stopMoving(World* world, uint32_t index);

/* Turns the facing toward the wanted angle by at most the turn rate. */
Angle turnToward(Angle facing, Angle wanted, Angle turnRate);

/* Fills the neighbour grid with the current positions of all entities. */
void rebuildNeighbours(World* world);

/* A neighbour walk visits the entities whose neighbour cell lies near a point. */
typedef struct NeighbourWalk {
    int32_t firstColumn;
    int32_t lastColumn;
    int32_t lastRow;
    int32_t column;
    int32_t row;
    int32_t entity;
} NeighbourWalk;

/* Starts a walk over the entities that may lie within the reach of the point. */
NeighbourWalk beginNeighbourWalk(const World* world, WorldPosition point, Fixed reach);

/* Moves to the next entity of the walk. It returns false when the walk is over. */
bool nextNeighbour(const World* world, NeighbourWalk* walk, uint32_t* index);

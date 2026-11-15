#pragma once

#include "strategy/simulation/world.h"

/*
 * The systems of the simulation and the helpers they share. This header is
 * internal to src/simulation. worldTick runs the systems in the order of
 * the table in world.c, which is the order in which they are listed here.
 */

/* Applies the tick's commands after checking each of them. */
void applyCommands(World* world);

/*
 * Applies a command of production or buildings, which the command system
 * has checked for its player, its entities and its target.
 */
void applyBuildCommand(World* world, const Command* command);

/*
 * Builds the index of the resource fields from their cells, as world.h
 * describes it. It runs whenever the list of fields is set or restored.
 */
void indexResourceFields(World* world);

/* Visits one square of the fields' index, by its number, for a search near a point. */
typedef void (*FieldSquareVisitor)(const World* world, uint32_t square, void* context);

/*
 * Visits the squares of the fields' index ring by ring around the square
 * of the point, nearest rings first, for a search of the field nearest to
 * it. Every field of a ring lies at least one square less than the ring's
 * number away from the point, so the walk stops before the first ring
 * whose squared distance in world units exceeds the nearest squared
 * distance, which the visitor lowers as it finds fields. A search that
 * keeps the nearest at INT64_MAX visits every square.
 */
void visitFieldSquares(const World* world, WorldPosition point, const int64_t* nearest,
                       FieldSquareVisitor visit, void* context);

/* Works on the route requests and the flow fields within the route budget of a tick. */
void findRoutes(World* world);

/* Turns entities toward their next waypoint and moves them along their route. */
void moveEntities(World* world);

/* Pushes overlapping entities apart, which is the simple local avoidance. */
void separateEntities(World* world);

/* Picks targets, follows ordered targets and fires the weapons that are ready. */
void fireWeapons(World* world);

/* Subtracts the damage of the tick and marks the entities that die. */
void applyDamage(World* world);

/*
 * Moves the projectiles in flight and lets those that arrive do their
 * damage, before the damage system applies it. Weapons fire projectiles
 * through launchProjectile.
 */
void moveProjectiles(World* world);
void launchProjectile(World* world, uint32_t shooter, uint32_t target);

/*
 * Brings every player's view up to date once in WORLD_SIGHT_INTERVAL
 * ticks while the fog of war is on: a cell is seen while one of the
 * player's entities with sight has it within its range.
 */
void updateSight(World* world);

/* Brings every player's view up to date now, whatever the tick. */
void refreshSight(World* world);

/* Records that a projectile landed. */
void recordImpact(World* world, const Projectile* projectile);

/* Lets every harvester look for fields, gather, return to a refinery and unload. */
void harvestResources(World* world);

/*
 * Counts the power and the buildings of every player, advances the queues
 * of the factories, lets finished units leave and repairs the buildings
 * under repair, paying for each step from the owner's stock.
 */
void runFactories(World* world);

/*
 * Removes the entities marked as dying, which happens only at the end of a
 * tick, and records an event for each of them.
 */
void removeDeadEntities(World* world);

/* Records an event of the kind about the entity in the slot, or counts it as lost when full. */
void recordEvent(World* world, WorldEventKind kind, uint32_t index);

/*
 * Checks one command for its player, type, flags, target and entities, and
 * applies it when it passes. It returns false when the command was ignored
 * as a whole. The players must have been summarised first.
 */
bool checkAndApplyCommand(World* world, const Command* command);

/*
 * Tells whether a unit of the radius could stand in the cell without
 * touching any other unit of its layer: flying units only meet flying
 * ones, and units on the ground only those on the ground.
 */
bool cellIsFreeOfUnits(const World* world, uint32_t cell, Fixed radius, bool flying);

/*
 * A footprint is a rectangle of cells given by its first cell and its size.
 * A single cell is a footprint of one by one.
 */
typedef struct Footprint {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} Footprint;

/* Returns the footprint of a building of the type whose centre lies at the position. */
Footprint footprintOf(const EntityDefinition* type, WorldPosition position);

/*
 * Returns how many cells lie between two footprints along the axis on which
 * they are farthest apart, which is zero when they touch or overlap.
 */
int32_t footprintGap(Footprint first, Footprint second);

/*
 * Counts again the power that every player's buildings make and use and
 * the set of building types that every player has. Dying buildings no
 * longer count.
 */
void summarizePlayers(World* world);

/*
 * Pays the owner's share of a cost for the given part of the whole work:
 * the paid amounts are raised to cost * done / total of every resource. It
 * pays nothing and returns false when the stock does not cover all of it.
 */
bool payTowards(World* world, uint8_t player, const uint32_t* cost, uint32_t* paid, uint64_t done,
                uint64_t total);

/* Gives the player the amounts of every resource, which saturates at the largest stock. */
void creditPlayer(World* world, uint8_t player, const uint32_t* amounts);

/*
 * Lets a unit of the type appear in a free cell beside the building in the
 * slot, the cell nearest to the target point, for the building's owner. It
 * returns the new unit's slot, or -1 when no cell beside it is free.
 */
int32_t spawnBeside(World* world, uint32_t building, uint16_t unitType, WorldPosition target);

/*
 * Takes the order at the position out of a factory's queue. Taking the
 * head also forgets its progress and what it paid, so the caller refunds
 * that first when it should be refunded.
 */
void factoryRemoveOrder(Factory* factory, uint32_t position);

/*
 * Returns the record of the live entity in the slot, or NULL when the slot
 * is free. It reads the pool's slots itself, which answers what
 * poolGet(poolHandleAt(index)) does, since a live slot holds the item that
 * its own handle names, without making a handle and checking it again.
 * Every system asks this of every slot on every tick, so it is defined here
 * to need no call at all. A world that was never created has no items.
 */
static inline EntityRecord* entityAtIndex(const World* world, uint32_t index) {
    const Pool* pool = &world->entities;
    if (pool->items == NULL || index >= pool->capacity || !pool->live[index]) {
        return NULL;
    }
    return (EntityRecord*)(pool->items + (size_t)index * pool->itemSize);
}

/*
 * Tells whether the entity in the slot is a building that needs power while
 * its owner's buildings use more power than they make, so it does not
 * operate.
 */
bool isUnpowered(const World* world, uint32_t index);

/* Returns the slot of a live entity that is not dying, or -1 when there is none. */
int32_t livingIndex(const World* world, Handle entity);

/*
 * Sets a new goal for a moving entity and queues a route request for it.
 * An entity that followed a flow field leaves it. A flying entity needs
 * no route: it sets off straight for the goal at once.
 */
void requestRoute(World* world, uint32_t index, WorldPosition goal);

/* Sends a moving entity to its goal as a member of the flow field in the slot. */
void joinFlowField(World* world, uint32_t index, int32_t slot, WorldPosition goal);

/* Takes an entity out of its flow field, if it follows one. */
void leaveFlowField(World* world, uint32_t index);

/* Returns the movement class of a moving entity. */
uint8_t movementClassOf(const World* world, uint32_t index);

/*
 * Tells whether the entity flies: it moves and its movement class is a
 * flying one. Everything else, buildings too, stands on the ground.
 */
bool entityFlies(const World* world, uint32_t index);

/* Tells whether the weapon of the shooter's type can hit the target, in the air or on the ground.
 */
bool weaponReaches(const World* world, uint32_t shooter, uint32_t target);

/* Returns the parts of the world that route searches work on. */
RouteContext routeContextOf(World* world);

/* Returns the position in the middle of a cell, at the given height. */
WorldPosition cellCentre(const Grid* grid, uint32_t cell, Fixed z);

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

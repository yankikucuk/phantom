#pragma once

#include "strategy/simulation/routeFinding.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Questions about the world that the computer opponent asks through its
 * Lua interface, answered in C because they visit many cells or entities,
 * as luaScripting.md decides. None of them changes the world, and each
 * gives the same answer on every machine, so an opponent that runs inside
 * the simulation stays deterministic.
 *
 * Some questions take the entities that their asker may see, as one bit
 * per entity slot. The sight system does not exist yet, so the callers
 * pass every entity for now; the parameter is there so that an opponent
 * never learns more than its player sees once fog of war exists.
 */

enum {
    /* The threat map sums the enemy's firepower over squares of this many cells per edge. */
    THREAT_SQUARE_EDGE = 8,
    /* The bytes of a set with one bit for every entity slot. */
    WORLD_ENTITY_SET_BYTES = WORLD_MAX_ENTITIES / 8,
};

/* A set of entity slots, one bit each, such as the entities that a player sees. */
typedef struct EntitySet {
    uint8_t bits[WORLD_ENTITY_SET_BYTES];
} EntitySet;

/* Tells whether the set holds the slot. */
bool entitySetHas(const EntitySet* set, uint32_t index);

/* Adds the slot to the set. */
void entitySetAdd(EntitySet* set, uint32_t index);

/*
 * Finds where the player may place a building of the type near the cell
 * (x, y) and writes the south-western cell of its footprint. Candidates
 * are tried ring by ring around the cell, out to the reach, and row by row
 * within each ring, so the answer is the same on every machine. A spot
 * also keeps the cells around the footprint free of other buildings, so
 * that units can still pass between buildings. It returns false when no
 * spot within the reach fits.
 */
bool worldFindPlacement(const World* world, uint8_t player, uint16_t entityType, int32_t x,
                        int32_t y, uint32_t reach, int32_t* footprintX, int32_t* footprintY);

/* Returns the centre of a building's footprint whose south-western cell is (x, y). */
WorldPosition worldFootprintCentre(const World* world, uint16_t entityType, int32_t x, int32_t y);

/*
 * Returns the number of the resource field nearest to the point that still
 * holds something, of the given resource type or of any type when the type
 * is negative, or -1 when none is left. Equal distances go to the field
 * with the lower cell number. The fields are searched through their index,
 * square by square outward from the point, so a search costs the fields
 * near the point rather than every field of the map.
 */
int32_t worldNearestField(const World* world, int32_t resourceType, WorldPosition point);

/* Returns the damage per second of an entity type's weapon in whole points, or zero without one. */
uint32_t worldTypeFirepower(const World* world, uint16_t entityType);

/*
 * The firepower of a player's enemies, summed over squares of cells. Each
 * armed enemy that the player sees adds its damage per second, in whole
 * points, to the square it stands in.
 */
typedef struct ThreatMap {
    uint32_t columns;
    uint32_t rows;
    uint32_t* values;
} ThreatMap;

/*
 * Allocates a threat map for the world's grid. It returns false when
 * memory runs out. The caller releases it with threatMapDestroy.
 */
bool threatMapCreate(ThreatMap* map, const World* world);

/* Releases the memory of a threat map. */
void threatMapDestroy(ThreatMap* map);

/* Fills the map with the firepower of the player's enemies among the visible entities. */
void threatMapBuild(ThreatMap* map, const World* world, uint8_t player, const EntitySet* visible);

/* Returns the firepower of the squares that the cells within the radius of the cell touch. */
uint32_t threatMapAt(const ThreatMap* map, int32_t x, int32_t y, uint32_t radius);

/*
 * Measures the cost of the way for the movement class between two cells
 * in cells of plain ground, searching with the caller's own finder, which
 * must belong to the world's grid, so that the world's searches are left
 * alone. The search stops after the budget of cells, and the function then
 * returns -1, as it does when the goal cannot be reached.
 */
int32_t worldRouteDistance(const World* world, RouteFinder* finder, uint8_t movementClass,
                           uint32_t fromCell, uint32_t toCell, uint32_t budget);

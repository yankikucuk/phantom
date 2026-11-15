#pragma once

#include "phantom/component.h"
#include "phantom/export.h"
#include "phantom/fixed.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * What the systems of a game may ask about the world and do to it while
 * they run inside a tick. Entities are named by the same ids as in
 * missions, players count from 1, and places are fixed-point world units,
 * in which a cell is PHANTOM_FIXED_ONE wide. A function about an entity
 * that no longer lives returns false, zero or NULL and does nothing.
 */

/* Returns the number of the current tick and the game's ticks per second. */
PHANTOM_API uint32_t phantomWorldTick(const PhantomWorld* world);
PHANTOM_API uint32_t phantomWorldTicksPerSecond(const PhantomWorld* world);

/*
 * Returns a whole number from low to high, both included, from the world's
 * own stream. A range that is empty or holds more than 4294967295 numbers
 * returns low and draws nothing.
 */
PHANTOM_API int64_t phantomWorldRandom(PhantomWorld* world, int64_t low, int64_t high);

/* Tells whether the entity lives and is not dying. */
PHANTOM_API bool phantomEntityAlive(const PhantomWorld* world, uint32_t entity);

/* Returns the name of the entity's type, its owner and whether it is a building. */
PHANTOM_API const char* phantomEntityType(const PhantomWorld* world, uint32_t entity);
PHANTOM_API int phantomEntityOwner(const PhantomWorld* world, uint32_t entity);
PHANTOM_API bool phantomEntityIsBuilding(const PhantomWorld* world, uint32_t entity);

/* Gives where the entity stands. */
PHANTOM_API bool phantomEntityPosition(const PhantomWorld* world, uint32_t entity, PhantomFixed* x,
                                       PhantomFixed* y);

/* Returns the entity's health and the most its type may have. */
PHANTOM_API PhantomFixed phantomEntityHealth(const PhantomWorld* world, uint32_t entity);
PHANTOM_API PhantomFixed phantomEntityMaxHealth(const PhantomWorld* world, uint32_t entity);

/*
 * Damages the entity, which the damage system subtracts with the rest of
 * the tick's damage, on this tick when the system runs before it and on
 * the next one otherwise.
 */
PHANTOM_API bool phantomEntityDamage(PhantomWorld* world, uint32_t entity, PhantomFixed amount);

/* Heals the entity at once, at most up to the maximum of its type. */
PHANTOM_API bool phantomEntityHeal(PhantomWorld* world, uint32_t entity, PhantomFixed amount);

/*
 * Fills the array with the living entities whose middle lies within the
 * radius of the point, in the order of their slots, and returns how many
 * there are, which may be more than fit. It looks at every entity, so a
 * system calls it for few entities or seldom.
 */
PHANTOM_API size_t phantomWorldEntitiesNear(const PhantomWorld* world, PhantomFixed x,
                                            PhantomFixed y, PhantomFixed radius, uint32_t* entities,
                                            size_t capacity);

/*
 * Returns the parameters of the entity's type for the component of the
 * name, or NULL when the entity does not have it. The state may be
 * changed through the second function, which belongs to the entity.
 */
PHANTOM_API const void* phantomEntityParameters(const PhantomWorld* world, uint32_t entity,
                                                const char* component);
PHANTOM_API void* phantomEntityState(PhantomWorld* world, uint32_t entity, const char* component);

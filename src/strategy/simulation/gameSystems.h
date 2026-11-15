#pragma once

#include "strategy/simulation/world.h"

/*
 * The part of the game's components and systems that works on a world:
 * the states of the entity slots, the systems at their slots of the tick
 * and the states in the world's hash. gameComponents.h describes them.
 */

/* Returns the state block of a component in an entity slot. */
uint8_t* gameStateOf(const World* world, uint32_t index, uint32_t component);

/* Returns the parameters of a component in an entity type. */
const uint8_t* gameParametersOf(const GameDefinitions* definitions, uint16_t type,
                                uint32_t component);

/* Tells whether the entity in the slot has the component of the game's code. */
bool gameHasComponent(const World* world, uint32_t index, uint32_t component);

/* Fills the states of a new entity with zeros and lets every component start its own. */
void gameStartEntity(World* world, uint32_t index);

/* Runs the game's systems of the slot, in the order of the game's description. */
void runGameSystems(World* world, PhantomSlot slot);

/* Adds the states of the entity in the slot to the hash, when the game has any. */
void hashGameStates(StateHash* hash, const World* world, uint32_t index);

/*
 * The actions that a game's systems take on entities, in C or in Lua.
 * Each returns false and does nothing for an entity that no longer lives
 * or an amount that is not positive.
 */

/* Adds damage that the damage system subtracts with the rest of the tick's. */
bool gameEntityDamage(World* world, Handle entity, Fixed amount);

/* Heals at once, at most up to the maximum of the entity's type. */
bool gameEntityHeal(World* world, Handle entity, Fixed amount);

/*
 * Fills the array with the ids of the living entities whose middle lies
 * within the radius of the point, in slot order, and returns how many
 * there are, which may be more than fit.
 */
size_t gameEntitiesNear(const World* world, Fixed x, Fixed y, Fixed radius, uint32_t* ids,
                        size_t capacity);

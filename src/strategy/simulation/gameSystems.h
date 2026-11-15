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

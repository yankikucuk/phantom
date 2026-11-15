#pragma once

#include "engine/core/byteStream.h"
#include "strategy/data/mods.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The Lua behaviours of mods, as decision 58 of the project decides: the
 * components and systems that mods write in Lua, beside the ones games
 * write in C. Every behaviour file that a mod lists runs once in one
 * sandboxed, deterministic Lua state of the match and declares components:
 *
 *   behaviour.component("regeneration", {
 *       slot = "afterCombat",     -- afterCommands, afterMovement, afterCombat, beforeRemoval
 *       interval = 30,            -- ticks between runs, 1 by default
 *       update = function(entity, parameters, state) ... end,
 *   })
 *
 * An entity type has the component when its definition holds a table of
 * the name, such as regeneration = { amount = 2 }; its values, whole
 * numbers, strings, booleans and tables of them, become the parameters of
 * the type. Every entity with the component gets a table of its own as its
 * state, which saved games keep. The updates run at their slot of the
 * tick, entity by entity in slot order, after the game's systems of the
 * slot, and act through the table world:
 *
 *   world.tick()                     the number of the current tick
 *   world.random(low, high)          a whole number from the behaviours' own stream
 *   world.unit(id)                   the entity's type, owner, cell, health, maxHealth and
 *                                    whether it is a building, or nil once it is gone
 *   world.near(x, y, radius)         the ids of the living entities around the cell
 *   world.heal(id, points)           heals at once, up to the type's maximum
 *   world.damage(id, points)         damages with the rest of the tick's damage
 *
 * behaviour.interfaceVersion tells the version of the Lua interfaces
 * (luaInterface.h). Places are whole cells and health whole points. The Lua state is not in
 * the world's hash; what the behaviours do to the world is.
 */
typedef struct Behaviours Behaviours;

/* Tells whether any of the mods brings behaviours. The mods may be NULL. */
bool behavioursWanted(const ModSet* mods);

/*
 * Runs the behaviour files of the mods, in their order, which declare the
 * components. Its random numbers start from the seed. It returns NULL and
 * writes the reason when a file fails or a declaration is wrong.
 */
Behaviours* behavioursCreate(const ModSet* mods, uint64_t seed, char* error, size_t errorCapacity);

void behavioursDestroy(Behaviours* behaviours);

/*
 * Returns the code that worlds run: the game's components and systems,
 * which may be NULL, followed by a component and a system for every
 * behaviour. It lives as long as the behaviours. It returns NULL and
 * writes the reason when they do not fit together.
 */
const SimulationCode* behavioursCode(Behaviours* behaviours, const SimulationCode* game,
                                     char* error, size_t errorCapacity);

/* Gives the behaviours the world they act on, before its first tick. */
void behavioursAttach(Behaviours* behaviours, World* world);

/* Returns how many updates have failed, and the latest error, or an empty text. */
uint32_t behavioursErrorCount(const Behaviours* behaviours);
const char* behavioursLastError(const Behaviours* behaviours);

/*
 * Writes the behaviours' part of a saved game: their random numbers and
 * the states of the living entities. It returns false with the reason
 * when a state holds something that cannot be saved.
 */
bool behavioursSave(Behaviours* behaviours, ByteWriter* writer, char* error, size_t errorCapacity);

/* Restores what behavioursSave wrote. It returns false with the reason on bad bytes. */
bool behavioursRestore(Behaviours* behaviours, const uint8_t* bytes, size_t size, char* error,
                       size_t errorCapacity);

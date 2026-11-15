#pragma once

#include "phantom/export.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Computer opponents written in C. An opponent plays one player. The
 * engine lets it think every half second of play, after the tick and the
 * mission, at the same point on every machine. It may look at the world
 * but never change it: every order becomes a command for the next tick,
 * which the simulation checks like a human player's command and replays
 * record. One thought gives at most 32 commands; later ones are dropped.
 *
 * The handlers follow the rules of deterministic code: no floating point,
 * random numbers only from phantomOpponentRandom, nothing that depends on
 * memory addresses, the clock or files. The opponent keeps its own data in
 * its state, a block of stateSize bytes that the engine owns, fills with
 * zeros at the start, passes to every handler and writes into saved games
 * as it is, so it may not hold pointers.
 *
 * Players count from 1 and places are whole cells, as for missions. Under
 * the fog of war, the questions about enemies see only what the player
 * sees, so a computer opponent plays as fairly as a human. A function
 * that refuses its arguments does nothing, returns false, zero or -1, and
 * records the reason as the opponent's latest error, which the engine
 * prints.
 */

/* A running opponent, which the handlers pass back to the functions below. */
typedef struct PhantomOpponent PhantomOpponent;

/* The difficulty is a parameter of the opponent, which decides what it changes. */
typedef enum PhantomDifficulty {
    PHANTOM_EASY,
    PHANTOM_NORMAL,
    PHANTOM_HARD,
} PhantomDifficulty;

/* The handlers of an opponent. A handler that is NULL is not called. */
typedef struct PhantomOpponentDefinition {
    /* The name by which matches choose the opponent, at most 31 letters and digits. */
    const char* name;
    /* The size of the opponent's state in bytes, which may be zero. */
    size_t stateSize;
    void (*onStart)(PhantomOpponent* opponent, void* state);
    void (*onThink)(PhantomOpponent* opponent, void* state);
} PhantomOpponentDefinition;

/* An entity as the opponent sees it. Only the player's own ones say whether they move or aim. */
typedef struct PhantomOpponentUnit {
    uint32_t id;
    /* The name of the entity's type, which lives as long as the match. */
    const char* type;
    int owner;
    int x;
    int y;
    int health;
    int maxHealth;
    bool building;
    bool moving;
    bool hasTarget;
} PhantomOpponentUnit;

/* What an entity type is, costs, needs and does. */
typedef struct PhantomTypeInfo {
    const char* name;
    bool building;
    bool factory;
    bool harvester;
    bool refinery;
    bool armed;
    bool moves;
    bool buildable;
    int health;
    /* The footprint and the power that a building makes, or uses when negative. */
    int width;
    int height;
    int power;
    /* The range of an armed type in cells, and its damage per second. */
    int range;
    uint32_t firepower;
} PhantomTypeInfo;

/* Returns the player the opponent plays, its difficulty, the tick and the game's tick rate. */
PHANTOM_API int phantomOpponentPlayer(const PhantomOpponent* opponent);
PHANTOM_API PhantomDifficulty phantomOpponentDifficulty(const PhantomOpponent* opponent);
PHANTOM_API uint32_t phantomOpponentTick(const PhantomOpponent* opponent);
PHANTOM_API uint32_t phantomOpponentTicksPerSecond(const PhantomOpponent* opponent);

/* Returns a whole number from low to high, both included, from the opponent's own stream. */
PHANTOM_API int64_t phantomOpponentRandom(PhantomOpponent* opponent, int64_t low, int64_t high);

/* Gives the size of the map in cells, and whether the player has explored or sees a cell. */
PHANTOM_API void phantomOpponentMapSize(const PhantomOpponent* opponent, int* width, int* height);
PHANTOM_API bool phantomOpponentExplored(const PhantomOpponent* opponent, int x, int y);
PHANTOM_API bool phantomOpponentSeen(const PhantomOpponent* opponent, int x, int y);

/* Describes the type of the name, or returns false when the game has none. */
PHANTOM_API bool phantomOpponentTypeInfo(const PhantomOpponent* opponent, const char* type,
                                         PhantomTypeInfo* info);

/* Returns what a type costs of the resource of the name. */
PHANTOM_API uint32_t phantomOpponentTypeCost(const PhantomOpponent* opponent, const char* type,
                                             const char* resource);

/* Tells whether the second type produces the first, or must stand before the first is built. */
PHANTOM_API bool phantomOpponentTypeProducedBy(const PhantomOpponent* opponent, const char* type,
                                               const char* producer);
PHANTOM_API bool phantomOpponentTypeRequires(const PhantomOpponent* opponent, const char* type,
                                             const char* building);

/*
 * The questions that list entities fill the array with at most capacity
 * of them, in the order of their slots, and return how many there are,
 * which may be more than fit.
 */
PHANTOM_API size_t phantomOpponentMyUnits(const PhantomOpponent* opponent,
                                          PhantomOpponentUnit* units, size_t capacity);
PHANTOM_API size_t phantomOpponentEnemies(const PhantomOpponent* opponent,
                                          PhantomOpponentUnit* units, size_t capacity);

/* Describes an entity that the player sees, or returns false. */
PHANTOM_API bool phantomOpponentUnit(const PhantomOpponent* opponent, uint32_t id,
                                     PhantomOpponentUnit* unit);

/* Returns the player's stock of the resource of the name, and the power made and used. */
PHANTOM_API uint32_t phantomOpponentResources(const PhantomOpponent* opponent,
                                              const char* resource);
PHANTOM_API void phantomOpponentPower(const PhantomOpponent* opponent, int* made, int* used);

/* A factory of the player with its queue, the head first. */
typedef struct PhantomFactory {
    PhantomOpponentUnit unit;
    int queueCount;
    const char* queue[8];
    bool ready;
    bool primary;
} PhantomFactory;

PHANTOM_API size_t phantomOpponentFactories(const PhantomOpponent* opponent,
                                            PhantomFactory* factories, size_t capacity);

/* Tells whether a factory of the player can take an order of the type now. */
PHANTOM_API bool phantomOpponentCanProduce(const PhantomOpponent* opponent, const char* type);

/*
 * Finds the south-western cell of a footprint for a building of the type
 * near the cell, at most reach rings of cells away, from 0 to 32.
 */
PHANTOM_API bool phantomOpponentFindPlacement(const PhantomOpponent* opponent, const char* type,
                                              int x, int y, int reach, int* footprintX,
                                              int* footprintY);

/* Finds the nearest cell with resources left, of the resource of the name or, when NULL, of any. */
PHANTOM_API bool phantomOpponentNearestResource(const PhantomOpponent* opponent, int x, int y,
                                                const char* resource, int* cellX, int* cellY,
                                                uint32_t* amount);

/* Returns the enemy's damage per second within the radius around the cell. */
PHANTOM_API uint32_t phantomOpponentThreat(PhantomOpponent* opponent, int x, int y, int radius);

/* Returns the length of the way in plain cells for a unit of the type, or -1 when there is none. */
PHANTOM_API int phantomOpponentRouteDistance(PhantomOpponent* opponent, const char* type, int fromX,
                                             int fromY, int toX, int toY);

/* Queues the type in a fitting factory, and tells whether one took it. */
PHANTOM_API bool phantomOpponentProduce(PhantomOpponent* opponent, const char* type);

/* Places the finished building of the type with its footprint's south-western cell at the cell. */
PHANTOM_API bool phantomOpponentPlace(PhantomOpponent* opponent, const char* type, int x, int y);

/* Orders the player's own units among the ids; others and the gone are left out. */
PHANTOM_API bool phantomOpponentMove(PhantomOpponent* opponent, const uint32_t* ids, size_t count,
                                     int x, int y);
/* Orders the units to the cell, fighting every enemy that they meet on the way. */
PHANTOM_API bool phantomOpponentAttackMove(PhantomOpponent* opponent, const uint32_t* ids,
                                           size_t count, int x, int y);
PHANTOM_API void phantomOpponentAttack(PhantomOpponent* opponent, const uint32_t* ids, size_t count,
                                       uint32_t target);
PHANTOM_API bool phantomOpponentHarvest(PhantomOpponent* opponent, const uint32_t* ids,
                                        size_t count, int x, int y);

/* Sells one of the player's buildings, or starts or stops repairing it. */
PHANTOM_API void phantomOpponentSell(PhantomOpponent* opponent, uint32_t building);
PHANTOM_API void phantomOpponentRepair(PhantomOpponent* opponent, uint32_t building);

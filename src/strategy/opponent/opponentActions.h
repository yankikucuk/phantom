#pragma once

#include "strategy/opponent/opponent.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The questions and orders of a computer opponent, shared by the Lua
 * interface of opponentApi.c, which mods use, and the C interface of
 * include/phantom/opponent.h, which games use. An opponent never changes
 * the world: every order becomes a command for the next tick. Each
 * function checks its arguments and returns NULL when it was done, or the
 * reason it was refused.
 *
 * Players count from 1 and places are whole cells, as for missions. The
 * questions about enemies see only what the player sees.
 */

enum {
    /* A placement is searched at most this many rings of cells around its middle. */
    OPPONENT_LONGEST_REACH = 32,
};

/* An entity as an opponent sees it. Only the player's own ones say whether they move or aim. */
typedef struct OpponentUnit {
    uint32_t id;
    uint16_t type;
    /* Counted from 1. */
    uint8_t owner;
    int32_t x;
    int32_t y;
    int32_t health;
    int32_t maxHealth;
    bool building;
    bool own;
    bool moving;
    bool hasTarget;
} OpponentUnit;

/* A factory of the player with its queue of entity types, the head first. */
typedef struct OpponentFactory {
    OpponentUnit unit;
    uint32_t queueCount;
    uint16_t queue[DEFINITIONS_MAX_QUEUE];
    bool ready;
    bool primary;
} OpponentFactory;

/* Receives the entities that a question finds, one call each, in the order of their slots. */
typedef struct OpponentVisitor {
    void (*visitUnit)(void* context, const OpponentUnit* unit);
    void (*visitFactory)(void* context, const OpponentFactory* factory);
    void* context;
} OpponentVisitor;

/* Returns the world that the opponent plays in. */
const World* opponentWorld(const Opponent* opponent);

/* Returns the opponent's difficulty. */
OpponentDifficulty opponentDifficulty(const Opponent* opponent);

/* Records a refusal of the C interface as the opponent's latest error. */
void opponentRecordRefusal(Opponent* opponent, const char* action, const char* reason);

/* Finds an entity type or a resource by its name, or returns -1. */
int32_t opponentFindType(const Opponent* opponent, const char* name);
int32_t opponentFindResource(const Opponent* opponent, const char* name);

const char* opponentRandomBetween(Opponent* opponent, int64_t low, int64_t high, int64_t* result);

/* Lists the player's own entities, or the enemy ones that the player sees. */
void opponentListUnits(const Opponent* opponent, bool own, OpponentVisitor visitor);

/* Describes an entity that the player sees, and tells whether there is one. */
bool opponentUnitById(const Opponent* opponent, int64_t id, OpponentUnit* unit);

/* Lists the player's factories. */
void opponentListFactories(const Opponent* opponent, OpponentVisitor visitor);

/* Tells whether a factory of the player can take an order of the type now. */
bool opponentCanProduce(const Opponent* opponent, uint16_t type);

/*
 * Finds the south-western cell of a footprint of the type near the cell,
 * at most reach rings of cells away, and tells whether there is one.
 */
const char* opponentFindPlacement(const Opponent* opponent, uint16_t type, int64_t x, int64_t y,
                                  int64_t reach, bool* found, int32_t* footprintX,
                                  int32_t* footprintY);

/*
 * Finds the nearest cell with resources left, of one resource or, when it
 * is -1, of any, and tells whether there is one.
 */
const char* opponentNearestResource(const Opponent* opponent, int64_t x, int64_t y,
                                    int32_t resource, bool* found, int32_t* cellX, int32_t* cellY,
                                    uint32_t* amount);

/* Returns the enemy's damage per second around the cell. */
const char* opponentThreatAt(Opponent* opponent, int64_t x, int64_t y, int64_t radius,
                             uint32_t* threat);

/* Returns the length of the way in plain cells for a unit of the type, or -1 without one. */
const char* opponentRouteDistance(Opponent* opponent, uint16_t type, int64_t fromX, int64_t fromY,
                                  int64_t toX, int64_t toY, int32_t* distance);

/* Queues the type in a fitting factory, and tells whether one took it. */
bool opponentProduce(Opponent* opponent, uint16_t type);

/* Places the finished building of the type with its footprint at the cell. */
const char* opponentPlace(Opponent* opponent, uint16_t type, int64_t x, int64_t y, bool* placed);

/* Orders the player's own units among the ids; ids of others or of the gone are left out. */
const char* opponentMove(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t x,
                         int64_t y);
/* Sends the units to the cell fighting every enemy they meet on the way, as a player's A does. */
const char* opponentAttackMove(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t x,
                               int64_t y);
void opponentAttack(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t target);
const char* opponentHarvest(Opponent* opponent, const uint32_t* ids, uint32_t count, int64_t x,
                            int64_t y);

/* Sells a building of the player, or starts or stops repairing one. */
void opponentSell(Opponent* opponent, int64_t building);
void opponentRepair(Opponent* opponent, int64_t building);

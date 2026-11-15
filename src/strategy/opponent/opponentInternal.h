#pragma once

#include "engine/core/arena.h"
#include "engine/core/random.h"
#include "engine/script/script.h"
#include "strategy/opponent/opponent.h"
#include "strategy/simulation/routeFinding.h"
#include "strategy/simulation/worldQueries.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The inside of the opponent runtime, shared by opponent.c, which runs the
 * script and saves it, and opponentApi.c, which gives the script its Lua
 * interface. No other file includes it.
 */

enum {
    OPPONENT_ERROR_CAPACITY = 256,
};

struct Opponent {
    Script* script;
    const World* world;
    uint8_t player;
    OpponentDifficulty difficulty;
    /* The table that the script knows as opponent, kept in the registry under this reference. */
    int opponentTable;
    Random random;
    /* The sequence number of the next command, which only this player counts. */
    uint32_t nextSequence;
    /* The commands of the running thought. */
    Command commands[OPPONENT_MAX_COMMANDS];
    uint32_t commandCount;
    /* The entities that the player sees, which every question about enemies respects. */
    EntitySet visible;
    ThreatMap threats;
    /* The threat map is built at most once per thought, when the script first asks. */
    bool threatsBuilt;
    /* The finder of route distances belongs to the opponent, so the world's searches stay alone. */
    Arena arena;
    RouteFinder finder;
    uint32_t errorCount;
    char lastError[OPPONENT_ERROR_CAPACITY];
};

/*
 * Creates the global tables opponent and world with the functions of the
 * Lua interface, each of which reaches the runtime through an upvalue.
 */
void opponentOpenInterface(Opponent* opponent);

/* Adds a command to the running thought, or drops it when the thought has given too many. */
void opponentGive(Opponent* opponent, Command command);

#pragma once

#include "strategy/match/gameCode.h"
#include "strategy/match/match.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The dedicated server of a game, as decision 57 of the project decides:
 * the game's own program, started with --server, runs the lobby and the
 * relay of one multiplayer game without a window and without a player of
 * its own. Players join it like any host. It needs the game's data and
 * code only for the hashes that every joining machine must match, so it
 * runs no simulation.
 */
typedef struct DedicatedServerSettings {
    const char* gameFolder;
    const GameCode* code;
    const ModSet* mods;
    const char* mapName;
    uint16_t port;
    uint64_t seed;
    bool fogOfWar;
    /* The slots that computer opponents play, which every machine then runs. */
    MatchOpponent opponents[WORLD_MAX_PLAYERS];
    uint32_t opponentCount;
} DedicatedServerSettings;

/*
 * Listens for players, starts the game once every slot is taken and every
 * player is ready, relays it, and returns once every player has left the
 * started game. It returns false and prints the reason when the game's
 * data cannot be read or the port cannot be opened.
 */
bool dedicatedServerRun(const DedicatedServerSettings* settings);

#pragma once

#include "strategy/match/match.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A multiplayer game without a window, for trying the network between
 * machines and in scripts: a computer opponent, the autopilot, plays the
 * local player, and its orders travel through the network like a human's.
 * The host starts the game as soon as no slot is open and everyone is
 * ready, which headless players are at once. At the end the run prints its
 * tick and state hash, which must be the same on every machine, and
 * whether the relay found the machines to disagree.
 */

typedef struct HeadlessMultiplayerSettings {
    const char* gameFolder;
    const char* mapName;
    /* The game is hosted on this port when it is not zero, and joined at the address otherwise. */
    uint16_t hostPort;
    const char* joinAddress;
    const char* playerName;
    /* A saved multiplayer game the host resumes, or NULL for a new game. */
    const char* loadPath;
    uint64_t seed;
    uint32_t tickLimit;
    MatchOpponent autopilot;
    /* Whether the host plays with the fog of war; a joining machine takes the host's choice. */
    bool fogOfWar;
    /* The computer opponent that takes over a player who leaves. */
    MatchOpponent replacement;
} HeadlessMultiplayerSettings;

/* Plays the game to the tick limit. It returns false when it could not be played to the end. */
bool headlessMultiplayerRun(const HeadlessMultiplayerSettings* settings);

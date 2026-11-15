#pragma once

#include "strategy/match/gameCode.h"

#include <stdint.h>

/*
 * The application of a strategy game: everything a game's program does
 * besides describing the game, as docs/decisions/engineSdk.md decides. It
 * reads the standard command line, then shows matches in a window with the
 * local player's interface or runs them headless, with the lobby, saves,
 * replays and multiplayer. The public phantomRun hands a game's
 * description to it.
 */

/* What the application needs to know of a game. */
typedef struct ApplicationGame {
    /* The game's name and version, as its maker states them. */
    const char* name;
    const char* version;
    /* The folder of the game's data, which --game replaces for one run. */
    const char* dataFolder;
    /* The map that a run plays when it names none. */
    const char* defaultMap;
    /* The game's code, which every match of the run gets. */
    GameCode code;
    /*
     * The opponent that the lobby puts into slots and that takes over a
     * player who leaves a multiplayer game, at normal difficulty.
     */
    const char* computerOpponent;
} ApplicationGame;

/*
 * Runs the game with the command line and returns the program's exit
 * status: zero when everything succeeded.
 */
int applicationRun(const ApplicationGame* game, int argumentCount, char** arguments);

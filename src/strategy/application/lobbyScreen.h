#pragma once

#include "engine/platform/platform.h"
#include "strategy/data/mods.h"
#include "strategy/multiplayer/multiplayerSession.h"

#include <stdbool.h>

/*
 * The lobby of a multiplayer game in the window, before the match: the
 * lobby's map in the background and the lobby panel over it. The host
 * cycles the free slots through computer opponents, everyone says when
 * they are ready, and the host starts the game.
 */

typedef struct LobbySettings {
    const char* gameFolder;
    /* The mods of the run, whose maps the lobby shows too, or NULL. */
    const ModSet* mods;
    /* The map shown until the relay names the lobby's map. */
    const char* firstMap;
    /* The script that plays the computer slots the host sets up. */
    const char* computerScript;
    uint64_t seed;
} LobbySettings;

/*
 * Runs the lobby until the game starts, which returns true, or until the
 * player leaves or closes the window, which returns false. A refused or
 * lost connection is shown with its reason until then.
 */
bool lobbyScreenRun(Platform* platform, MultiplayerSession* session, const LobbySettings* settings);

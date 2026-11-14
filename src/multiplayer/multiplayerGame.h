#pragma once

#include "match/match.h"
#include "net/netClient.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Runs a match in lockstep with the other players of a multiplayer game.
 * The interface puts the local player's commands into the client's
 * outbox, client->lockstep.outbox, instead of the match's queue; each turn
 * they go to the relay, and the relay's whole turns come back into the
 * match's queue. A tick runs only once its turn has arrived, so a slow
 * machine or network holds everyone at the same tick. After the last tick
 * of every turn the match's state hash goes to the relay, which compares
 * it with everyone else's.
 */

typedef enum MultiplayerStep {
    /* The match ran one tick. */
    MULTIPLAYER_RAN,
    /* The tick's turn has not arrived; the caller tries again later. */
    MULTIPLAYER_WAITING,
    /* The turn's commands or a replacing opponent could not be taken; the game cannot go on. */
    MULTIPLAYER_FAILED,
} MultiplayerStep;

/*
 * Writes the settings of the match that the relay started: its map, seed
 * and the computer opponents of the lobby. The map's name stays in the
 * client, which must outlive the settings.
 */
void multiplayerMatchSettings(const NetClient* client, const char* gameFolder,
                              MatchSettings* settings);

/*
 * Runs the next tick when its turn has come. A slot whose player left is
 * taken over by a computer opponent with the replacement's script and
 * difficulty from the turn the relay named.
 */
MultiplayerStep multiplayerStep(NetClient* client, Match* match, const char* gameFolder,
                                const MatchOpponent* replacement);

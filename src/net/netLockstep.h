#pragma once

#include "net/netProtocol.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The client's side of lockstep, without the network. The interface puts
 * the local player's commands into the outbox as it does in a game alone;
 * at the start of every turn the outbox goes out as the player's commands
 * for the turn NET_INPUT_DELAY turns ahead. The relay's whole turns come
 * back and wait here until the match reaches them, and the match may only
 * run a tick whose turn has arrived. The first NET_INPUT_DELAY turns carry
 * no player's commands, so they need no turn from the relay.
 */

enum {
    /* Whole turns may arrive at most this many turns ahead of the match. */
    NET_LOCKSTEP_WINDOW = 64,
};

typedef struct NetLockstep {
    /* The interface's commands of the current turn, which go out at the next turn's start. */
    CommandQueue outbox;
    /* The turn whose commands go out next. */
    uint32_t nextSendTurn;
    /* The relay's turns by their number modulo the window, and which of them have arrived. */
    NetTurn* turns;
    bool arrived[NET_LOCKSTEP_WINDOW];
    uint32_t arrivedTurn[NET_LOCKSTEP_WINDOW];
    /* The turn the match is running, whose commands it has taken already. */
    bool running;
    uint32_t runningTurn;
} NetLockstep;

/* Prepares the lockstep of a new game. It returns false when memory runs out. */
bool netLockstepCreate(NetLockstep* lockstep);

void netLockstepDestroy(NetLockstep* lockstep);

/*
 * Before the match runs the tick, which is the first of its turn, writes
 * the outbox as the local player's commands for the turn NET_INPUT_DELAY
 * ahead, each taking effect on that turn's first tick, and empties the
 * outbox. It returns false when the tick does not start a turn or the
 * turn's commands have gone out already.
 */
bool netLockstepTakeOutgoing(NetLockstep* lockstep, uint32_t tick, NetTurn* outgoing);

/*
 * Keeps a turn from the relay. It returns false for a turn the match has
 * passed, one beyond the window ahead of the turn it runs, or a repeat.
 */
bool netLockstepDeliver(NetLockstep* lockstep, const NetTurn* turn);

/* Tells whether the match may run the tick, because its turn has arrived or needs none. */
bool netLockstepMayRun(const NetLockstep* lockstep, uint32_t tick);

/*
 * Returns the turn that the tick starts, so the match can queue its
 * commands, or NULL when the tick does not start a turn or the turn needs
 * none. The turn is forgotten once the match moves past it.
 */
const NetTurn* netLockstepTurnStartingAt(NetLockstep* lockstep, uint32_t tick);

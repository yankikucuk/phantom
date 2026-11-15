#pragma once

#include "network/netProtocol.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The client's side of lockstep, without the network. The game puts the
 * local player's commands, encoded, into the outbox with
 * netLockstepQueue; at the start of every turn the outbox goes out as the
 * player's commands for the turn the input delay ahead, NET_INPUT_DELAY at
 * first and later what the relay asks for. Every turn is sent exactly
 * once whatever the delay does: when it grows, the turns it skips go out
 * empty, and when it shrinks, the outbox waits until the turns already
 * sent have passed. The relay's whole turns come
 * back and wait here until the match reaches them, and the match may only
 * run a tick whose turn has arrived. The first NET_INPUT_DELAY turns carry
 * no player's commands, so they need no turn from the relay.
 */

enum {
    /* Whole turns may arrive at most this many turns ahead of the match. */
    NET_LOCKSTEP_WINDOW = 64,
};

typedef struct NetLockstep {
    /* The local player's commands of the current turn, which go out at the next turn's start. */
    NetCommand outbox[NET_MAX_TURN_COMMANDS];
    uint32_t outboxCount;
    /* The turn whose commands go out next, and how many turns ahead commands are sent. */
    uint32_t nextSendTurn;
    uint32_t inputDelay;
    /* The relay's turns by their number modulo the window, and which of them have arrived. */
    NetTurn* turns;
    bool arrived[NET_LOCKSTEP_WINDOW];
    uint32_t arrivedTurn[NET_LOCKSTEP_WINDOW];
    /* The turn the match is running, whose commands it has taken already. */
    bool running;
    uint32_t runningTurn;
    /*
     * The turns before this one plus NET_INPUT_DELAY need no turn from the
     * relay: the first turns of a new game or of a resumed one.
     */
    uint32_t firstTurn;
} NetLockstep;

/* Prepares the lockstep of a new game. It returns false when memory runs out. */
bool netLockstepCreate(NetLockstep* lockstep);

void netLockstepDestroy(NetLockstep* lockstep);

/*
 * Puts one of the local player's commands into the outbox. It returns
 * false, and drops the command, when the outbox already holds a turn's
 * worth of commands.
 */
bool netLockstepQueue(NetLockstep* lockstep, const NetCommand* command);

/*
 * Before the match runs the tick, which is the first of its turn, writes
 * the outbox as the local player's commands for the turn the input delay
 * ahead, each taking effect on that turn's first tick, and empties the
 * outbox. The turns between the last one sent and that one, which a grown
 * delay skips, must go out empty first; their numbers are written into the
 * range, which is empty when the last is before the first. It returns
 * false when the tick does not start a turn or the turn has gone out
 * already, as after the delay shrank; the outbox then waits.
 */
bool netLockstepTakeOutgoing(NetLockstep* lockstep, uint32_t tick, NetTurn* outgoing,
                             uint32_t* firstEmpty, uint32_t* lastEmpty);

/* Sends commands the given number of turns ahead from the next turn on, as the relay asks. */
void netLockstepSetDelay(NetLockstep* lockstep, uint32_t turns);

/*
 * Starts the lockstep at a turn other than the first: a resumed game at
 * the turn it was saved before, whose first NET_INPUT_DELAY turns then
 * carry no player's commands, or a game joined while it runs, which needs
 * the relay's turns from that turn on and sends nothing until the slot is
 * handed over with netLockstepTakeOver.
 */
void netLockstepStartAt(NetLockstep* lockstep, uint32_t turn, bool joined);

/*
 * Takes the slot over from the turn the relay named: the local player's
 * commands are sent from then on. The turns from it up to the one before
 * the turn that the next tick will send for in the usual way must go out
 * at once, empty, so the relay need not wait; their numbers are written
 * into the range, which is empty when the last is before the first.
 */
void netLockstepTakeOver(NetLockstep* lockstep, uint32_t fromTurn, uint32_t nextTick,
                         uint32_t* firstEmpty, uint32_t* lastEmpty);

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

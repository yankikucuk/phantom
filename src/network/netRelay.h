#pragma once

#include "network/netProtocol.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The relay's side of lockstep, without the network. It waits for the
 * commands of every human slot for a turn, which may be none, and then
 * hands out the whole turn for everyone; it owns no game state. It also
 * gathers every machine's state hash after each turn and tells when they
 * disagree. A slot whose player left is no longer waited for, and a
 * computer opponent plays it from the next turn the relay hands out.
 */

enum {
    /* Commands and hashes may arrive at most this many turns ahead. */
    NET_RELAY_WINDOW = 64,
};

typedef enum NetHashVerdict {
    /* Not every machine has reported the turn yet. */
    NET_HASH_PENDING,
    NET_HASH_AGREE,
    NET_HASH_DISAGREE,
} NetHashVerdict;

typedef struct NetRelayTurn {
    uint32_t turn;
    bool used;
    bool arrived[NET_MAX_SLOTS];
    NetTurn commands;
} NetRelayTurn;

typedef struct NetRelayHashes {
    uint32_t turn;
    bool used;
    bool reported[NET_MAX_SLOTS];
    uint64_t hashes[NET_MAX_SLOTS];
} NetRelayHashes;

typedef struct NetRelay {
    uint32_t slotCount;
    /* The slots whose commands and hashes the relay waits for, each from its turn on. */
    bool waitsFor[NET_MAX_SLOTS];
    uint32_t waitsFrom[NET_MAX_SLOTS];
    /* The next turn to hand out; the first NET_INPUT_DELAY turns need none. */
    uint32_t nextTurn;
    NetRelayTurn* turns;
    NetRelayHashes hashes[NET_RELAY_WINDOW];
} NetRelay;

/*
 * Starts a relay for the human slots of a game that starts at the turn:
 * zero for a new game, or the turn a resumed game was saved before. It
 * returns false when memory runs out.
 */
bool netRelayCreate(NetRelay* relay, const NetLobby* lobby, uint32_t firstTurn);

void netRelayDestroy(NetRelay* relay);

/*
 * Takes a slot's commands for a turn. Every command is marked as the
 * slot's own, so no player can give orders for another. A turn holds at
 * most NET_MAX_TURN_COMMANDS commands of all players together; the
 * commands that arrive after it is full are dropped, and the slot's part
 * still counts as arrived, so the turn never waits for good. It returns
 * false for a slot not waited for at that turn, a turn outside the
 * window, a turn handed out already, a repeat, or a part of more than
 * NET_MAX_TURN_COMMANDS commands.
 */
bool netRelayAccept(NetRelay* relay, uint8_t slot, const NetTurn* commands);

/* Writes the next whole turn once every slot it waits for has sent its part. */
bool netRelayTakeTurn(NetRelay* relay, NetTurn* turn);

/* Takes a slot's hash after a turn and tells whether every machine agrees so far. */
NetHashVerdict netRelayAcceptHash(NetRelay* relay, uint8_t slot, uint32_t turn, uint64_t hash);

/*
 * Waits for a slot again from the turn on, once a player has taken it
 * back; the turns before go on without the slot.
 */
void netRelayReturnSlot(NetRelay* relay, uint8_t slot, uint32_t fromTurn);

/* Returns the first turn still to hand out for which the slot has not sent its commands. */
uint32_t netRelayFirstMissing(const NetRelay* relay, uint8_t slot);

/*
 * Stops waiting for a slot whose player left, and returns the first turn
 * that a computer opponent plays it, which is the next turn to be handed
 * out: every earlier turn has gone out with the player's commands.
 */
uint32_t netRelayRemoveSlot(NetRelay* relay, uint8_t slot);

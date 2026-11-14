#pragma once

#include "net/netLockstep.h"
#include "net/netProtocol.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A player's connection to the relay of a multiplayer game. It joins a
 * slot, follows the lobby, says when the player is ready, and once the
 * game starts it carries the local player's commands out and the relay's
 * whole turns in through its lockstep. multiplayerGame.h drives a match
 * with it.
 */

typedef enum NetClientState {
    NET_CLIENT_CONNECTING,
    NET_CLIENT_LOBBY,
    NET_CLIENT_PLAYING,
    /* The relay refused the player; the reason says why. */
    NET_CLIENT_REFUSED,
    /* The connection was lost or could not be made. */
    NET_CLIENT_LOST,
} NetClientState;

enum {
    /* At most this many players can be replaced by computer opponents during a game. */
    NET_CLIENT_MAX_REPLACEMENTS = NET_MAX_SLOTS,
};

/* A slot whose player left, which a computer opponent plays from the turn on. */
typedef struct NetReplacement {
    uint8_t slot;
    uint32_t turn;
} NetReplacement;

typedef struct NetClient {
    struct NetTransport* transport;
    NetClientState state;
    char name[NET_NAME_CAPACITY];
    /* The hash of this machine's game definitions, which the relay compares with the host's. */
    uint64_t definitionsHash;
    char reason[NET_REASON_CAPACITY];
    /* The slot the relay gave this player. */
    uint8_t slot;
    /* The lobby as the relay last told it, and once started the game's seed. */
    NetLobby lobby;
    uint64_t seed;
    NetLockstep lockstep;
    /* The first turn the relay found the machines to disagree on, if any. */
    bool desynced;
    uint32_t desyncTurn;
    uint32_t replacementCount;
    NetReplacement replacements[NET_CLIENT_MAX_REPLACEMENTS];
    /* How many of the replacements the match has carried out. */
    uint32_t replacementsDone;
    /* The message being read or written, kept here because a turn is large. */
    NetMessage* message;
} NetClient;

/*
 * Starts connecting to the relay at the host and port under the player's
 * name, with the hash of this machine's game definitions. It returns false
 * when the name of the host cannot be resolved or memory runs out.
 */
bool netClientCreate(NetClient* client, const char* host, uint16_t port, const char* name,
                     uint64_t definitionsHash);

void netClientDestroy(NetClient* client);

/* Answers every message that waits. It never blocks. */
void netClientUpdate(NetClient* client);

/*
 * Tells the relay whether the player is ready to start, with the hash of
 * this machine's copy of the lobby's map; the relay lets a player be ready
 * only with the host's map.
 */
void netClientSetReady(NetClient* client, bool ready, uint64_t mapHash);

/*
 * Before the match runs the tick, sends the local player's commands for
 * the turn ahead when the tick starts a turn.
 */
void netClientSendCommands(NetClient* client, uint32_t tick);

/* Reports the state hash after the last tick of a turn. */
void netClientSendHash(NetClient* client, uint32_t turn, uint64_t hash);

#pragma once

#include "network/netRelay.h"
#include "network/netServer.h"
#include "network/netTransport.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The inside of the relay, shared by netServer.c, which holds the lobby
 * and starts the game, and netServerGame.c, which runs it: the turns, the
 * hashes, players who leave and come back, players who join a running
 * game, and saving. No other file includes it.
 */

enum {
    /* The relay accepts a few more connections than slots, to refuse the extra ones politely. */
    SERVER_SPARE_CONNECTIONS = 4,
    SERVER_PEER_CAPACITY = NET_MAX_SLOTS + SERVER_SPARE_CONNECTIONS,
    SERVER_NO_SLOT = 0xFF,
    /* A dropped player is waited for this long, in milliseconds, unless the host chose otherwise.
     */
    SERVER_DEFAULT_PATIENCE = 30000,
};

/* What the relay knows of a slot during the game. */
typedef struct ServerSlot {
    /* The player's connection was lost; the game waits for them since the time. */
    bool absent;
    uint32_t absentSince;
    /* A computer opponent plays the slot since its player did not come back. */
    bool replaced;
    /* In a resumed game, the name of the player who held the slot when it was saved. */
    char reservedName[NET_NAME_CAPACITY];
    /*
     * The input delay the player was last told, and for how many checks in
     * a row a shorter one would have done, which lowers it only when steady.
     */
    uint32_t inputDelay;
    uint32_t shorterChecks;
    /* The time a message to the player and its answer take, smoothed, or zero before the first. */
    uint32_t roundTrip;
} ServerSlot;

/* How far a player who joins a running game has come. */
typedef enum JoinStage {
    JOIN_NONE,
    /* The relay waits for the saved game it asked a playing machine for. */
    JOIN_WAITING_STATE,
    /* The joiner has the game and the turns since, and catches up. */
    JOIN_CATCHING_UP,
} JoinStage;

struct NetServer {
    NetTransport* transport;
    NetLobby lobby;
    bool started;
    uint64_t seed;
    NetRelay relay;
    /* The slot of every connection, or SERVER_NO_SLOT for one that has none. */
    uint8_t slotOfPeer[SERVER_PEER_CAPACITY];
    ServerSlot slots[NET_MAX_SLOTS];
    uint32_t patience;
    uint32_t desyncCount;
    /* How long a turn of the game lasts, and when the players' delays were last checked. */
    uint32_t turnMilliseconds;
    uint32_t delayCheckedAt;
    uint64_t definitionsHash;
    /* A resumed game's saved state, which goes to every player at the start, and its turn. */
    uint8_t* resumeState;
    uint32_t resumeStateSize;
    uint32_t resumeTurn;
    /* The one player who is joining the running game, the slot, the turn and the machine asked. */
    JoinStage joinStage;
    uint32_t joinPeer;
    uint8_t joinSlot;
    uint32_t joinTurn;
    uint32_t sourcePeer;
    /* The turns handed out since the join's turn, as encoded messages, each after its size. */
    ByteWriter backlog;
    /* The message being written or read, kept here because a turn is large. */
    NetMessage* message;
    NetTurn* turn;
};

/* Sends a message to one connection, or to every connection that holds a slot. */
void serverSend(NetServer* server, uint32_t peer, const NetMessage* message);
void serverSendToPlayers(NetServer* server, const NetMessage* message);

/* Sends the lobby to every player, as it changes in the lobby or when a slot changes hands. */
void serverSendLobby(NetServer* server);

/* Refuses a connection with the reason, which is sent before it is dropped. */
void serverRefuse(NetServer* server, uint32_t peer, const char* reason);

/* Lets a player into a running game, as netServerGame.c decides. */
void serverWelcomeToGame(NetServer* server, uint32_t peer, const NetMessage* hello);

/* Hands a player's line of chat to every player, with the slot of the one who wrote it. */
void serverForwardChat(NetServer* server, uint8_t slot, const NetMessage* chat);

/*
 * Once a second, pings every player and tells them how many turns ahead
 * to send, as the round trips measured so far need.
 */
void serverCheckDelays(NetServer* server);

/* Takes a player's answer to a ping into the slot's round trip. */
void serverTakePing(NetServer* server, uint8_t slot, uint32_t sentAt);

/* Answers a message of a playing machine. */
void serverAnswerInGame(NetServer* server, uint32_t peer, uint8_t slot, const NetMessage* message);

/* Notes that a connection was lost during the game. */
void serverLeaveGame(NetServer* server, uint32_t peer);

/* Replaces the players who were waited for too long. */
void serverCheckPatience(NetServer* server);

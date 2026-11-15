#pragma once

#include "network/netLockstep.h"
#include "network/netProtocol.h"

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
    /* The client keeps the last this many lines of chat. */
    NET_CLIENT_CHAT_LINES = 16,
    /* The client remembers this many of the last turns it ran, for a dump when machines disagree.
     */
    NET_CLIENT_HISTORY_TURNS = 64,
};

/*
 * A turn that this machine ran, kept for a dump: the whole turn as the
 * relay sent it, encoded as a message, and the state hash this machine
 * reported after it, once it has.
 */
typedef struct NetTurnRecord {
    uint32_t turn;
    bool hashed;
    uint64_t hash;
    ByteWriter encoded;
} NetTurnRecord;

/* A line of chat as the relay handed it out, with the slot of the player who wrote it. */
typedef struct NetChatLine {
    uint8_t slot;
    char text[NET_REASON_CAPACITY];
} NetChatLine;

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
    /* The players who came back, from their turn on, and how many the match has handed back. */
    uint32_t returnCount;
    NetReplacement returns[NET_CLIENT_MAX_REPLACEMENTS];
    uint32_t returnsDone;
    /*
     * The turn the game starts at, and the saved game it goes on from when
     * it is resumed or joined while running, which the client owns. A
     * joined player catches up and then says so once.
     */
    uint32_t startTurn;
    uint8_t* startState;
    uint32_t startStateSize;
    bool joined;
    bool caughtUpSent;
    /* Whether this player has taken the slot back from the turn the relay named. */
    bool tookOver;
    /* How many saves the relay asked for have been written, for the program to tell. */
    uint32_t savesWritten;
    /* The relay asks for a saved game before the first tick of these turns. */
    bool saveRequested;
    uint32_t saveTurn;
    bool stateRequested;
    uint32_t stateTurn;
    /* The player the game waits for, and how many seconds it waits, as the relay last said. */
    bool waiting;
    uint8_t waitingSlot;
    uint32_t waitingSeconds;
    /*
     * The last lines of chat, the newest at the number chatCount - 1 modulo
     * NET_CLIENT_CHAT_LINES; chatCount counts every line ever received, so
     * the program sees which lines are new.
     */
    uint32_t chatCount;
    NetChatLine chat[NET_CLIENT_CHAT_LINES];
    /* The last turns this machine ran, by their number modulo NET_CLIENT_HISTORY_TURNS. */
    NetTurnRecord* history;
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
 * Asks the relay, while the game has not started, to move this player to
 * an open slot; the relay's welcome then names the new slot.
 */
void netClientChooseSlot(NetClient* client, uint8_t slot);

/*
 * Before the match runs the tick, sends the local player's commands for
 * the turn ahead when the tick starts a turn.
 */
void netClientSendCommands(NetClient* client, uint32_t tick);

/* Reports the state hash after the last tick of a turn. */
void netClientSendHash(NetClient* client, uint32_t turn, uint64_t hash);

/* Sends the saved game that the relay asked for, before the first tick of the turn. */
void netClientSendState(NetClient* client, uint32_t turn, const uint8_t* bytes, uint32_t size);

/* Sends no commands for a turn, so the relay need not wait for this player there. */
void netClientSendEmptyTurn(NetClient* client, uint32_t turn);

/* Tells the relay that the joined player has caught up with the turn. */
void netClientSendCaughtUp(NetClient* client, uint32_t turn);

/*
 * Sends a line of chat, which the relay hands to every player, this one
 * too; a line longer than a message holds is cut. Empty lines are not sent.
 */
void netClientSendChat(NetClient* client, const char* text);

/* Remembers a whole turn that the match is about to run, for a dump when machines disagree. */
void netClientRecordTurn(NetClient* client, const NetTurn* turn);

/*
 * Reads back the remembered turn of the number into the turn and writes
 * the hash this machine reported after it; it returns false for a turn no
 * longer or not yet remembered. The hash is zero when it was not reported.
 */
bool netClientRecordedTurn(const NetClient* client, uint32_t number, NetTurn* turn, uint64_t* hash);

/* Returns the chat line of the number, counted from 0 as chatCount counts, or NULL when gone. */
const NetChatLine* netClientChatLine(const NetClient* client, uint32_t number);

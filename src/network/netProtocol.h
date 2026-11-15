#pragma once

#include "engine/core/byteStream.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The messages of multiplayer games, as seventhMilestoneFirstPart.md
 * describes. The game runs in lockstep: every machine simulates the same
 * world from the same commands, so only commands travel. Ticks are grouped
 * into turns of NET_TURN_TICKS; a player's commands of one turn take
 * effect a few turns later, which hides the time they take to reach
 * everyone: NET_INPUT_DELAY turns at first, and then as many as the relay
 * finds the player's connection needs. One player hosts the relay, which collects the commands
 * of every player for a turn and sends the whole turn to everyone, and
 * compares the state hashes that every machine reports.
 *
 * Every message starts with its kind (u8); numbers are little-endian.
 */

enum {
    NET_PROTOCOL_VERSION = 6,
    /* A saved state that travels in a message is at most this large, as ENet allows. */
    NET_MAX_PAYLOAD = 32 * 1024 * 1024 - 4096,
    NET_VERSION_CAPACITY = 64,
    NET_MAX_SLOTS = 8,
    NET_NAME_CAPACITY = 32,
    NET_MAP_CAPACITY = 64,
    NET_REASON_CAPACITY = 128,
    /* A turn is this many ticks, a tenth of a second at thirty ticks a second. */
    NET_TURN_TICKS = 3,
    /* Commands given during one turn take effect this many turns later at the start of a game. */
    NET_INPUT_DELAY = 2,
    /* The relay keeps a player's delay within these turns, whatever the connection. */
    NET_MIN_INPUT_DELAY = 1,
    NET_MAX_INPUT_DELAY = 8,
    /* A turn carries at most this many commands of all players together. */
    NET_MAX_TURN_COMMANDS = 128,
    /* A command's bytes, as the game encodes it, are at most this many. */
    NET_COMMAND_CAPACITY = 320,
    /* The script that plays a computer slot, and a player who left, in this first part. */
    NET_COMPUTER_SCRIPT_CAPACITY = 32,
};

typedef enum NetMessageKind {
    /*
     * A client greets the relay: the protocol version, the player's name,
     * the engine's version and the hash of the game's definitions, which
     * must all match the host's.
     */
    NET_HELLO = 1,
    /* The relay accepts a client into a slot. */
    NET_WELCOME,
    /* The relay refuses a client, with the reason. */
    NET_REFUSE,
    /* The relay tells everyone the lobby: the map and the slots. */
    NET_LOBBY,
    /* A client says whether it is ready, and the hash of its copy of the lobby's map. */
    NET_READY,
    /*
     * The relay starts the game: the lobby as it stood, the seed, and the
     * turn the game starts at, with the saved game it goes on from when it
     * is resumed or joined while it runs; ready is true for a player who
     * joins a running game.
     */
    NET_START,
    /* A client's commands for a turn, which may be none. */
    NET_TURN_COMMANDS,
    /* The relay's whole turn: the commands of every player for it. */
    NET_TURN,
    /* A client's state hash after the last tick of a turn. */
    NET_TURN_HASH,
    /* The relay found that the machines disagree after a turn. */
    NET_DESYNC,
    /* A player left; from the turn on, a computer opponent plays the slot. */
    NET_PLAYER_REPLACED,
    /* Every machine saves the game before the first tick of the turn. */
    NET_SAVE_AT,
    /* The relay asks a client for the game as it stands before the first tick of the turn. */
    NET_STATE_REQUEST,
    /* A client's saved game for the turn the relay asked for. */
    NET_STATE,
    /* A player who joined has caught up with the game. */
    NET_CAUGHT_UP,
    /* A player is back; from the turn on, the slot is theirs again rather than the computer's. */
    NET_PLAYER_RETURNED,
    /* A player's connection was lost; the game waits the seconds for them. */
    NET_PLAYER_WAITING,
    /*
     * A player in the lobby asks to move to an open slot, such as the slot a
     * resumed game keeps for a player of another name; the relay answers
     * with a welcome to the new slot.
     */
    NET_CHOOSE_SLOT,
    /*
     * The relay tells a player how many turns ahead to send their commands
     * from now on, which it measures from the time their messages take.
     */
    NET_INPUT_DELAY_SET,
    /*
     * A line of chat: a player sends its text, and the relay hands it to
     * every player with the slot of the player who wrote it.
     */
    NET_CHAT,
    /*
     * The relay's clock in milliseconds, which a player sends straight
     * back, so the relay measures the time a message and its answer take.
     */
    NET_PING,
} NetMessageKind;

typedef enum NetSlotKind {
    NET_SLOT_OPEN,
    NET_SLOT_HUMAN,
    NET_SLOT_COMPUTER,
    NET_SLOT_CLOSED,
} NetSlotKind;

/* A slot of the lobby: one player of the map. A computer slot says its script and difficulty. */
typedef struct NetSlot {
    uint8_t kind;
    bool ready;
    uint8_t difficulty;
    char name[NET_NAME_CAPACITY];
    char script[NET_COMPUTER_SCRIPT_CAPACITY];
} NetSlot;

typedef struct NetLobby {
    char mapName[NET_MAP_CAPACITY];
    /* The hash of the host's map, which every player's copy must match to be ready. */
    uint64_t mapHash;
    /* Whether the fog of war is on, as the host chose; every machine must play alike. */
    bool fogOfWar;
    uint32_t slotCount;
    NetSlot slots[NET_MAX_SLOTS];
} NetLobby;

/*
 * One command of a player as the network carries it. The game encodes what
 * the command says into the bytes, which the network never reads, so the
 * network serves any simulation. The relay stamps the player of the slot
 * the command came from, so no player can give orders for another, and
 * orders a turn's commands by player and then by the sender's sequence.
 * Every command takes effect on the first tick of its turn.
 */
typedef struct NetCommand {
    uint8_t player;
    uint32_t sequence;
    uint16_t size;
    uint8_t bytes[NET_COMMAND_CAPACITY];
} NetCommand;

/* The commands of one turn. The relay sorts them by player and then by sequence. */
typedef struct NetTurn {
    uint32_t turn;
    uint32_t count;
    NetCommand commands[NET_MAX_TURN_COMMANDS];
} NetTurn;

/* One message. Only the fields of its kind are used; a turn is large, so messages live on the heap.
 */
typedef struct NetMessage {
    uint8_t kind;
    uint32_t version;
    uint8_t slot;
    bool ready;
    uint32_t turn;
    uint64_t number;
    char text[NET_REASON_CAPACITY];
    char engineVersion[NET_VERSION_CAPACITY];
    /*
     * The saved game that a start or a state carries, or none. A decoded
     * payload points into the bytes that were decoded, so it lasts as long
     * as they do.
     */
    const uint8_t* payload;
    uint32_t payloadSize;
    NetLobby lobby;
    NetTurn commands;
} NetMessage;

/* Writes a message. It returns false when the writer ran out of memory. */
bool netEncode(const NetMessage* message, ByteWriter* writer);

/*
 * Reads a message. It returns false when the bytes are not a whole, valid
 * message, such as one cut short, with more commands than a turn holds or
 * naming a slot beyond NET_MAX_SLOTS.
 */
bool netDecode(const uint8_t* bytes, size_t size, NetMessage* message);

/*
 * Returns the engine's version with the build it was made from, such as
 * "0.1.0 (6fc1378)". Machines of other builds may simulate differently, so
 * a host refuses players whose version differs.
 */
const char* netEngineVersion(void);

/* Returns the first tick of a turn; turn zero holds the ticks 1 to NET_TURN_TICKS. */
uint32_t netFirstTickOf(uint32_t turn);

/* Returns the turn that holds a tick. */
uint32_t netTurnOf(uint32_t tick);

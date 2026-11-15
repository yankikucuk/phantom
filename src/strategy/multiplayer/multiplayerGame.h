#pragma once

#include "network/netClient.h"
#include "strategy/match/match.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Runs a match in lockstep with the other players of a multiplayer game.
 * The interface puts the local player's commands into the match's outbox
 * instead of its queue; each turn they go to the relay, encoded as the
 * network's opaque commands, and the relay's whole turns come back,
 * decoded, into the match's queue. A tick runs only once its turn has arrived, so a slow
 * machine or network holds everyone at the same tick. After the last tick
 * of every turn the match's state hash goes to the relay, which compares
 * it with everyone else's.
 *
 * Before the first tick of a turn the relay named, every machine saves the
 * game, or one machine sends it to a player who joins the running game. A
 * saved multiplayer game holds a section of its own, MULT, with the lobby
 * and the local player's slot, so a host can resume it.
 */

typedef enum MultiplayerStep {
    /* The match ran one tick. */
    MULTIPLAYER_RAN,
    /* The tick's turn has not arrived; the caller tries again later. */
    MULTIPLAYER_WAITING,
    /* The turn's commands, a saved game or an opponent could not be handled; the game cannot go on.
     */
    MULTIPLAYER_FAILED,
} MultiplayerStep;

/* What a machine needs besides its match and its connection to play along. */
typedef struct MultiplayerStepSettings {
    const char* gameFolder;
    /* The computer opponent that takes over a slot whose player did not come back. */
    MatchOpponent replacement;
    /* Where the game is saved when the relay asks every machine to save. */
    const char* savePath;
    /* A file this machine may use to send the game to a player who joins. */
    const char* scratchPath;
} MultiplayerStepSettings;

/*
 * Writes the settings of the match that the relay started: its map, seed
 * and the computer opponents of the lobby, or, for a resumed game or one
 * joined while it runs, the saved game the relay sent, which is written to
 * the state path and loaded from it. The map's name stays in the client,
 * which must outlive the settings. It returns false when the saved game
 * cannot be written.
 */
/*
 * Encodes a command as the network carries it. It returns false when the
 * command cannot be encoded.
 */
bool multiplayerEncodeCommand(const Command* command, NetCommand* encoded);

/*
 * Decodes a command of the relay's turn, taking the player and sequence
 * that the relay stamped and the turn's first tick. It returns false when
 * the bytes are no command.
 */
bool multiplayerDecodeCommand(const NetCommand* encoded, uint32_t turn, Command* command);

/*
 * Writes the settings of the match that the relay started: its map, seed,
 * fog and the computer opponents of the lobby's slots, or, for a resumed
 * game, the saved game that the relay handed out, written to the state
 * path. It returns false when that file cannot be written or a slot names
 * a difficulty that this engine does not know, as from another version.
 */
bool multiplayerMatchSettings(const NetClient* client, const char* gameFolder,
                              const char* statePath, MatchSettings* settings);

/*
 * Runs the next tick when its turn has come. A slot whose player left is
 * taken over by the replacement from the turn the relay named, and handed
 * back to its player from the turn the relay names when they return.
 */
MultiplayerStep multiplayerStep(NetClient* client, Match* match,
                                const MultiplayerStepSettings* settings);

/* Saves the match with the multiplayer section of the client's lobby and slot. */
bool multiplayerSave(const NetClient* client, Match* match, const char* path, char* error,
                     size_t errorCapacity);

/*
 * Reads a saved multiplayer game for a host to resume: its lobby, the slots
 * the computer had taken over from players who left, one bit per slot, the
 * turn it was saved before, and its whole bytes, which the caller frees. It
 * returns false and writes the reason when the file cannot be read or is
 * no saved multiplayer game.
 */
bool multiplayerReadSaved(const char* path, NetLobby* lobby, uint8_t* takenOver, uint32_t* turn,
                          uint8_t** bytes, uint32_t* size, char* error, size_t errorCapacity);

/*
 * Writes a text file that tells what this machine ran in the last turns
 * before the machines disagreed: for every turn it remembers, the hash it
 * reported after the turn and every command of the turn, decoded. Laid
 * beside the other machines' dumps, it shows the first turn whose hashes
 * differ and what was given in it. It returns false when the file cannot
 * be written.
 */
bool multiplayerWriteDesyncDump(const NetClient* client, const Match* match, const char* path);

#pragma once

#include "engine/core/byteStream.h"
#include "phantom/opponent.h"
#include "strategy/simulation/commands.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The runtime of a computer opponent, as luaScripting.md and
 * inputAndCommands.md decide. An opponent is a Lua script that plays one
 * player. It runs in a sandboxed state of its own, in Lua's deterministic
 * mode, and thinks every half second of play, after the tick and the
 * mission, at the same point on every machine. It may look at the world
 * but never change it: everything it decides becomes commands, which go
 * through the queue to the next tick like the local player's, so the
 * simulation checks them in the same way and replays record them.
 *
 * A game may instead write an opponent in C, through
 * include/phantom/opponent.h; the runtime then calls its handlers at the
 * same moments and keeps the game's block of state in place of the table.
 *
 * The script keeps its state in the table opponent.state, which saved
 * games hold. The Lua interface is described in opponentApi.c and in
 * docs/decisions/fifthMilestoneFirstPart.md.
 */
typedef struct Opponent Opponent;

enum {
    /* One thought gives at most this many commands, and later ones are dropped. */
    OPPONENT_MAX_COMMANDS = 32,
};

/*
 * The difficulty is a parameter of the script, which decides what it
 * changes, such as how quickly it reacts and how large an army it waits
 * for before it attacks.
 */
typedef enum OpponentDifficulty {
    OPPONENT_EASY,
    OPPONENT_NORMAL,
    OPPONENT_HARD,
} OpponentDifficulty;

/* Reads "easy", "normal" or "hard". It returns false for any other text. */
bool opponentParseDifficulty(const char* text, OpponentDifficulty* difficulty);

/* Returns the name of a difficulty as the script sees it. */
const char* opponentDifficultyName(OpponentDifficulty difficulty);

/*
 * Creates the runtime for a player of the world, counted from zero, and
 * runs the script's text once, which defines its handlers. Its random
 * numbers start from the seed, on a stream of the player's own. It does not
 * start the opponent yet, so a restored one can skip the start. It returns
 * NULL and writes the reason into the error buffer when the state cannot be
 * created or the script fails. The caller releases it with opponentDestroy
 * before the world.
 */
Opponent* opponentCreate(const World* world, uint8_t player, OpponentDifficulty difficulty,
                         const char* chunkName, const char* source, uint64_t seed, char* error,
                         size_t errorCapacity);

/*
 * Creates the runtime of an opponent that a game wrote in C, with its
 * state filled with zeros. Like opponentCreate, it does not start the
 * opponent. The definition must live as long as the runtime.
 */
Opponent* opponentCreateNative(const World* world, uint8_t player, OpponentDifficulty difficulty,
                               const PhantomOpponentDefinition* definition, uint64_t seed,
                               char* error, size_t errorCapacity);

/* Releases the runtime and its Lua state. */
void opponentDestroy(Opponent* opponent);

/*
 * Starts the opponent: the script's opponent.onStart runs. It writes the
 * commands that the start gave, for the next tick, and returns how many.
 */
uint32_t opponentStart(Opponent* opponent, Command* commands, uint32_t capacity);

/*
 * Lets the opponent think when the world's tick is one of its own, every
 * half second, and writes the commands it gave, for the next tick, with
 * the player's own sequence numbers. It returns how many it wrote.
 */
uint32_t opponentThink(Opponent* opponent, Command* commands, uint32_t capacity);

/* Returns the player that the opponent plays, counted from zero. */
uint8_t opponentPlayer(const Opponent* opponent);

/* Returns the message of the latest error that a handler raised, or an empty string. */
const char* opponentLastError(const Opponent* opponent);

/* Returns how many handlers have failed since the opponent was created. */
uint32_t opponentErrorCount(const Opponent* opponent);

/*
 * Writes the opponent's part of a saved game: its random numbers, the
 * number of its next command and opponent.state. It returns false and
 * writes the reason when the state holds something that cannot be saved.
 */
bool opponentSave(Opponent* opponent, ByteWriter* writer, char* error, size_t errorCapacity);

/*
 * Restores what opponentSave wrote into an opponent created from the same
 * script for the same player but not started. It returns false and writes
 * the reason when the bytes are malformed.
 */
bool opponentRestore(Opponent* opponent, const uint8_t* bytes, size_t size, char* error,
                     size_t errorCapacity);

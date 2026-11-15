#pragma once

#include "network/netProtocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The relay of a multiplayer game, which the hosting player runs beside
 * their own client; it could as well run alone. In the lobby it gives each
 * arriving player an open slot, keeps the slots that the host gives to
 * computer opponents, and starts the game once every human is ready. In
 * the game it hands out whole turns through its NetRelay, compares the
 * state hashes, waits a while for a player whose connection was lost
 * before a computer opponent takes the slot, lets a player join the
 * running game into such a slot, and asks every machine to save when the
 * host wants to. It owns no game state; a joiner gets the game from one of
 * the playing machines.
 */

typedef struct NetServer NetServer;

/*
 * Listens on the port for a game on the named map with the number of
 * slots, all open. Players are let in only with the host's engine version
 * and definitions, and may only be ready with the map of the hash. It
 * returns NULL and writes the reason when the port cannot be opened or
 * memory runs out. Port 0 lets the system choose a free port, which
 * netServerPort then tells; the tests use it so that relays running at
 * once never take the same port.
 */
NetServer* netServerCreate(uint16_t port, const char* mapName, uint64_t mapHash, uint32_t slotCount,
                           uint64_t definitionsHash, char* error, size_t errorCapacity);

/* Returns the port that the relay listens on. */
uint16_t netServerPort(const NetServer* server);

/* Closes every connection and frees the relay. */
void netServerDestroy(NetServer* server);

/* Answers every message and connection that waits, and sends what is due. It never blocks. */
void netServerUpdate(NetServer* server);

/*
 * Makes a slot open, closed, or played by a computer opponent with the
 * script and difficulty, while the game has not started. A slot that a
 * human holds stays theirs; it returns false then.
 */
bool netServerSetSlot(NetServer* server, uint8_t slot, NetSlotKind kind, const char* script,
                      uint8_t difficulty);

/*
 * Starts the game with the seed when at least one human holds a slot and
 * every human is ready; open slots are closed. It returns false otherwise.
 */
bool netServerStart(NetServer* server, uint64_t seed);

const NetLobby* netServerLobby(const NetServer* server);

bool netServerStarted(const NetServer* server);

/* Chooses whether the game is played with the fog of war, while it has not started. */
void netServerSetFogOfWar(NetServer* server, bool fogOfWar);

/*
 * Makes the lobby that of a resumed game: the saved lobby, whose human
 * slots wait for the players of the names they were saved with and whose
 * slots that the computer took over, one bit per slot in takenOver, a
 * newcomer may take once the game runs, as during the saved game; the turn
 * the game was saved before, and the saved game, which goes to every
 * player when the game starts. It returns false once the game has started
 * or when the saved game is empty, too large, or memory runs out.
 */
bool netServerSetResumed(NetServer* server, const NetLobby* saved, uint8_t takenOver, uint32_t turn,
                         const uint8_t* state, uint32_t size);

/*
 * Asks every machine to save the game before the first tick of the next
 * turn to be handed out. It returns false before the game has started.
 */
bool netServerRequestSave(NetServer* server);

/*
 * Changes how long, in milliseconds, the game waits for a player whose
 * connection was lost before a computer opponent takes the slot; thirty
 * seconds at first.
 */
void netServerSetPatience(NetServer* server, uint32_t milliseconds);

/*
 * Tells the relay how long a turn of the game lasts, which it measures the
 * players' input delays against: a hundred milliseconds at first, three
 * ticks at thirty ticks a second.
 */
void netServerSetTurnLength(NetServer* server, uint32_t milliseconds);

/* Returns how many players are connected and hold a slot. */
uint32_t netServerPlayerCount(const NetServer* server);

/* Returns how many turns the machines have disagreed on so far. */
uint32_t netServerDesyncCount(const NetServer* server);

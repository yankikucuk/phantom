#pragma once

#include "net/netProtocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The relay of a multiplayer game, which the hosting player runs beside
 * their own client; it could as well run alone. In the lobby it gives each
 * arriving player an open slot, keeps the slots that the host gives to
 * computer opponents, and starts the game once every human is ready. In
 * the game it hands out whole turns through its NetRelay, compares the
 * state hashes, and turns a slot whose player left over to a computer
 * opponent. It owns no game state.
 */

typedef struct NetServer NetServer;

/*
 * Listens on the port for a game on the named map with the number of
 * slots, all open. Players are let in only with the host's engine version
 * and definitions, and may only be ready with the map of the hash. It
 * returns NULL and writes the reason when the port cannot be opened or
 * memory runs out.
 */
NetServer* netServerCreate(uint16_t port, const char* mapName, uint64_t mapHash, uint32_t slotCount,
                           uint64_t definitionsHash, char* error, size_t errorCapacity);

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
 * Chooses another map with its hash and number of slots, opening them all
 * again but the humans', who must say again that they are ready.
 */
bool netServerSetMap(NetServer* server, const char* mapName, uint64_t mapHash, uint32_t slotCount);

/*
 * Starts the game with the seed when at least one human holds a slot and
 * every human is ready; open slots are closed. It returns false otherwise.
 */
bool netServerStart(NetServer* server, uint64_t seed);

const NetLobby* netServerLobby(const NetServer* server);

bool netServerStarted(const NetServer* server);

/* Chooses whether the game is played with the fog of war, while it has not started. */
void netServerSetFogOfWar(NetServer* server, bool fogOfWar);

/* Returns how many players are connected and hold a slot. */
uint32_t netServerPlayerCount(const NetServer* server);

/* Returns how many turns the machines have disagreed on so far. */
uint32_t netServerDesyncCount(const NetServer* server);

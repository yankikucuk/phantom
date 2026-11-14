#pragma once

#include "net/netClient.h"
#include "net/netServer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The network side of a multiplayer game on one machine: the client that
 * connects to the relay, and the relay itself on the hosting player's
 * machine, which the host's own client reaches over the loopback address.
 * The program updates the session every frame, in the lobby and in the
 * game.
 */

typedef struct MultiplayerSession {
    /* The relay, on the hosting machine only. */
    NetServer* server;
    NetClient client;
    bool connected;
} MultiplayerSession;

/*
 * Hosts a game of the map on the port, with as many slots as the map has
 * players, and joins it under the player's name. It returns false and
 * writes the reason when the map cannot be read or the port cannot be
 * opened.
 */
bool multiplayerHost(MultiplayerSession* session, const char* gameFolder, const char* mapName,
                     uint16_t port, const char* playerName, char* error, size_t errorCapacity);

/* Joins the game at the address, written as host:port, under the player's name. */
bool multiplayerJoin(MultiplayerSession* session, const char* address, const char* playerName,
                     char* error, size_t errorCapacity);

/* Answers what waits on the network, the relay's side first. */
void multiplayerUpdate(MultiplayerSession* session);

/* Tells whether this machine hosts the relay. */
bool multiplayerHosting(const MultiplayerSession* session);

/* Closes the connection and the relay. */
void multiplayerClose(MultiplayerSession* session);

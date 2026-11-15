#pragma once

#include "strategy/data/mods.h"

#include "network/netClient.h"
#include "network/netServer.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The network side of a multiplayer game on one machine: the client that
 * connects to the relay, and the relay itself on the hosting player's
 * machine, which the host's own client reaches over the loopback address.
 * The program updates the session every frame, in the lobby and in the
 * game.
 *
 * Every machine must play with the same engine, definitions and map, so
 * the session sends the hash of its definitions when it connects and
 * checks its own copy of every map the lobby names; a player whose copy
 * differs from the host's cannot be ready.
 */

enum {
    MULTIPLAYER_FOLDER_CAPACITY = 1024,
};

typedef struct MultiplayerSession {
    /* The relay, on the hosting machine only, and the beacon that announces it on the network. */
    NetServer* server;
    struct NetBeacon* beacon;
    uint16_t port;
    NetClient client;
    bool connected;
    char gameFolder[MULTIPLAYER_FOLDER_CAPACITY];
    GameDefinitions* definitions;
    /* The lobby's map as this machine last checked it, and whether its copy is the host's. */
    char checkedMap[NET_MAP_CAPACITY];
    uint64_t checkedMapHash;
    bool mapMatches;
} MultiplayerSession;

/*
 * Hosts a game of the map on the port, with as many slots as the map has
 * players, and joins it under the player's name. The game's components and
 * systems and the mods, which may be NULL, enter the hash of its
 * definitions, which every machine must share. It returns false and
 * writes the reason when the game or the map cannot be read or the port
 * cannot be opened.
 */
bool multiplayerHost(MultiplayerSession* session, const char* gameFolder,
                     const SimulationCode* code, const ModSet* mods, const char* mapName,
                     uint16_t port, const char* playerName, char* error, size_t errorCapacity);

/* Joins the game at the address, written as host:port, under the player's name. */
bool multiplayerJoin(MultiplayerSession* session, const char* gameFolder,
                     const SimulationCode* code, const ModSet* mods, const char* address,
                     const char* playerName, char* error, size_t errorCapacity);

/* Answers what waits on the network, the relay's side first, and checks a newly named map. */
void multiplayerUpdate(MultiplayerSession* session);

/* Tells the relay whether the player is ready, with this machine's copy of the lobby's map. */
void multiplayerSetReady(MultiplayerSession* session, bool ready);

/* Asks the relay to move the player to an open slot of the lobby. */
void multiplayerChooseSlot(MultiplayerSession* session, uint8_t slot);

/* Tells whether this machine's copy of the lobby's map is the host's. */
bool multiplayerMapMatches(const MultiplayerSession* session);

/* On the hosting machine, chooses whether the game is played with the fog of war. */
void multiplayerSetFogOfWar(MultiplayerSession* session, bool fogOfWar);

/*
 * On the hosting machine, makes the lobby that of the saved multiplayer
 * game at the path, which every player receives when the game starts. It
 * returns false and writes the reason when the file is no saved
 * multiplayer game or is of another map than the hosted one.
 */
bool multiplayerResume(MultiplayerSession* session, const char* path, char* error,
                       size_t errorCapacity);

/*
 * Writes the path of one of this machine's multiplayer files, such as the
 * saved game the relay asks for, into the player's folder of the game,
 * named after the purpose and the player, whose characters that cannot
 * stand in a file name are replaced; or into the current folder when the
 * player's folder cannot be found.
 */
void multiplayerFilePath(const MultiplayerSession* session, const char* purpose, char* path,
                         size_t capacity);

/* Tells whether this machine hosts the relay. */
bool multiplayerHosting(const MultiplayerSession* session);

/* Closes the connection and the relay. */
void multiplayerClose(MultiplayerSession* session);

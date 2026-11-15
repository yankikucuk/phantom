#include "strategy/multiplayer/multiplayerSession.h"

#include "network/netDiscovery.h"

#include "engine/platform/platform.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapLoader.h"
#include "strategy/multiplayer/multiplayerGame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HOST_CAPACITY = 256,
    ERROR_CAPACITY = 512,
};

/* Loads the game's definitions, which every machine must share. */
static bool loadDefinitions(MultiplayerSession* session, const char* gameFolder,
                            const SimulationCode* code, const ModSet* mods, char* error,
                            size_t errorCapacity) {
    snprintf(session->gameFolder, sizeof session->gameFolder, "%s", gameFolder);
    session->definitions = malloc(sizeof *session->definitions);
    return session->definitions != NULL &&
           definitionsLoadForGame(gameFolder, code, mods, session->definitions, error,
                                  errorCapacity);
}

/* Reads this machine's copy of a map: its hash and number of players, or false without one. */
static bool readMap(const MultiplayerSession* session, const char* mapName, uint64_t* hash,
                    uint32_t* players, char* error, size_t errorCapacity) {
    GameMap* map = malloc(sizeof *map);
    bool loaded = map != NULL && mapLoad(session->gameFolder, mapName, session->definitions, map,
                                         error, errorCapacity);
    if (loaded) {
        *hash = mapHash(map);
        *players = map->playerCount;
        mapRelease(map);
    }
    free(map);
    return loaded;
}

bool multiplayerHost(MultiplayerSession* session, const char* gameFolder,
                     const SimulationCode* code, const ModSet* mods, const char* mapName,
                     uint16_t port, const char* playerName, char* error, size_t errorCapacity) {
    memset(session, 0, sizeof *session);
    uint64_t hash = 0;
    uint32_t players = 0;
    if (!loadDefinitions(session, gameFolder, code, mods, error, errorCapacity) ||
        !readMap(session, mapName, &hash, &players, error, errorCapacity)) {
        multiplayerClose(session);
        return false;
    }
    uint64_t definitions = definitionsHash(session->definitions);
    session->server =
        netServerCreate(port, mapName, hash, players, definitions, error, errorCapacity);
    if (session->server == NULL) {
        multiplayerClose(session);
        return false;
    }
    netServerSetTurnLength(session->server,
                           NET_TURN_TICKS * 1000 / session->definitions->ticksPerSecond);
    /* Players on the local network find the game by its beacon; without one they type the address.
     */
    session->beacon = netBeaconCreate(NULL, NET_DISCOVERY_PORT);
    session->port = port;
    if (!netClientCreate(&session->client, "127.0.0.1", port, playerName, definitions)) {
        snprintf(error, errorCapacity, "the host cannot join its own game");
        multiplayerClose(session);
        return false;
    }
    session->connected = true;
    return true;
}

bool multiplayerJoin(MultiplayerSession* session, const char* gameFolder,
                     const SimulationCode* code, const ModSet* mods, const char* address,
                     const char* playerName, char* error, size_t errorCapacity) {
    memset(session, 0, sizeof *session);
    char host[HOST_CAPACITY];
    const char* colon = strrchr(address, ':');
    char* end = NULL;
    unsigned long port = colon != NULL ? strtoul(colon + 1, &end, 10) : 0;
    size_t hostLength = colon != NULL ? (size_t)(colon - address) : 0;
    if (colon == NULL || *end != '\0' || port == 0 || port > 65535 || hostLength == 0 ||
        hostLength >= sizeof host) {
        snprintf(error, errorCapacity, "the address %s must be written as host:port", address);
        return false;
    }
    memcpy(host, address, hostLength);
    host[hostLength] = '\0';
    if (!loadDefinitions(session, gameFolder, code, mods, error, errorCapacity)) {
        multiplayerClose(session);
        return false;
    }
    if (!netClientCreate(&session->client, host, (uint16_t)port, playerName,
                         definitionsHash(session->definitions))) {
        snprintf(error, errorCapacity, "the host %s cannot be found", host);
        multiplayerClose(session);
        return false;
    }
    session->connected = true;
    return true;
}

/* Checks this machine's copy of the lobby's map once the lobby names another. */
static void checkLobbyMap(MultiplayerSession* session) {
    const NetLobby* lobby = &session->client.lobby;
    if (lobby->mapName[0] == '\0' || strcmp(lobby->mapName, session->checkedMap) == 0) {
        return;
    }
    snprintf(session->checkedMap, sizeof session->checkedMap, "%s", lobby->mapName);
    uint32_t players = 0;
    char error[ERROR_CAPACITY];
    session->checkedMapHash = 0;
    session->mapMatches =
        readMap(session, lobby->mapName, &session->checkedMapHash, &players, error, sizeof error) &&
        session->checkedMapHash == lobby->mapHash;
}

void multiplayerUpdate(MultiplayerSession* session) {
    if (session->server != NULL) {
        netServerUpdate(session->server);
    }
    /* The game is announced while it waits in its lobby. */
    if (session->beacon != NULL && session->server != NULL && !netServerStarted(session->server)) {
        NetBeaconInfo info = netBeaconOfLobby(netServerLobby(session->server),
                                              session->definitions->title, session->port);
        netBeaconAnnounce(session->beacon, &info);
    }
    if (session->connected) {
        netClientUpdate(&session->client);
        checkLobbyMap(session);
        /* The host may change the map's file without changing its name. */
        if (session->mapMatches && session->client.lobby.mapHash != session->checkedMapHash) {
            session->mapMatches = false;
        }
    }
}

void multiplayerSetReady(MultiplayerSession* session, bool ready) {
    netClientSetReady(&session->client, ready && session->mapMatches, session->checkedMapHash);
}

void multiplayerChooseSlot(MultiplayerSession* session, uint8_t slot) {
    netClientChooseSlot(&session->client, slot);
}

bool multiplayerMapMatches(const MultiplayerSession* session) {
    return session->mapMatches;
}

void multiplayerSetFogOfWar(MultiplayerSession* session, bool fogOfWar) {
    if (session->server != NULL) {
        netServerSetFogOfWar(session->server, fogOfWar);
    }
}

bool multiplayerResume(MultiplayerSession* session, const char* path, char* error,
                       size_t errorCapacity) {
    NetLobby lobby;
    uint8_t takenOver = 0;
    uint32_t turn = 0;
    uint8_t* bytes = NULL;
    uint32_t size = 0;
    if (session->server == NULL || !multiplayerReadSaved(path, &lobby, &takenOver, &turn, &bytes,
                                                         &size, error, errorCapacity)) {
        return false;
    }
    const NetLobby* hosted = netServerLobby(session->server);
    bool resumed = strcmp(lobby.mapName, hosted->mapName) == 0 &&
                   lobby.mapHash == hosted->mapHash &&
                   netServerSetResumed(session->server, &lobby, takenOver, turn, bytes, size);
    free(bytes);
    if (!resumed) {
        snprintf(error, errorCapacity, "%s was saved on another map or version of it", path);
    }
    return resumed;
}

/*
 * Copies the player's name for a file name, with every character that
 * separates folders or that Windows forbids in file names replaced, so a
 * name such as "a/b" names a file in the player's folder and not a folder.
 */
static void fileNameOfPlayer(const char* name, char* fileName, size_t capacity) {
    snprintf(fileName, capacity, "%s", name);
    for (char* character = fileName; *character != '\0'; character++) {
        if ((unsigned char)*character < 32 || strchr("/\\:*?\"<>|", *character) != NULL) {
            *character = '_';
        }
    }
}

void multiplayerFilePath(const MultiplayerSession* session, const char* purpose, char* path,
                         size_t capacity) {
    char folder[MULTIPLAYER_FOLDER_CAPACITY] = "";
    if (session->definitions == NULL ||
        !platformUserFolder(session->definitions->title, folder, sizeof folder)) {
        folder[0] = '\0';
    }
    char player[sizeof session->client.name];
    fileNameOfPlayer(session->client.name, player, sizeof player);
    snprintf(path, capacity, "%smultiplayer %s %s.phs", folder, purpose, player);
}

bool multiplayerHosting(const MultiplayerSession* session) {
    return session->server != NULL;
}

void multiplayerClose(MultiplayerSession* session) {
    if (session->connected) {
        netClientDestroy(&session->client);
    }
    netBeaconDestroy(session->beacon);
    netServerDestroy(session->server);
    free(session->definitions);
    memset(session, 0, sizeof *session);
}

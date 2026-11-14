#include "multiplayer/multiplayerSession.h"

#include "data/definitionsLoader.h"
#include "data/mapLoader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HOST_CAPACITY = 256,
};

/* Reads the number of players of the map, which becomes the number of slots. */
static uint32_t playersOfMap(const char* gameFolder, const char* mapName, char* error,
                             size_t errorCapacity) {
    GameDefinitions* definitions = malloc(sizeof *definitions);
    GameMap* map = malloc(sizeof *map);
    uint32_t players = 0;
    if (definitions != NULL && map != NULL &&
        definitionsLoad(gameFolder, definitions, error, errorCapacity) &&
        mapLoad(gameFolder, mapName, definitions, map, error, errorCapacity)) {
        players = map->playerCount;
        mapRelease(map);
    }
    free(definitions);
    free(map);
    return players;
}

bool multiplayerHost(MultiplayerSession* session, const char* gameFolder, const char* mapName,
                     uint16_t port, const char* playerName, char* error, size_t errorCapacity) {
    memset(session, 0, sizeof *session);
    uint32_t players = playersOfMap(gameFolder, mapName, error, errorCapacity);
    if (players == 0) {
        return false;
    }
    session->server = netServerCreate(port, mapName, players, error, errorCapacity);
    if (session->server == NULL) {
        return false;
    }
    if (!netClientCreate(&session->client, "127.0.0.1", port, playerName)) {
        snprintf(error, errorCapacity, "the host cannot join its own game");
        multiplayerClose(session);
        return false;
    }
    session->connected = true;
    return true;
}

bool multiplayerJoin(MultiplayerSession* session, const char* address, const char* playerName,
                     char* error, size_t errorCapacity) {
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
    if (!netClientCreate(&session->client, host, (uint16_t)port, playerName)) {
        snprintf(error, errorCapacity, "the host %s cannot be found", host);
        return false;
    }
    session->connected = true;
    return true;
}

void multiplayerUpdate(MultiplayerSession* session) {
    if (session->server != NULL) {
        netServerUpdate(session->server);
    }
    if (session->connected) {
        netClientUpdate(&session->client);
    }
}

bool multiplayerHosting(const MultiplayerSession* session) {
    return session->server != NULL;
}

void multiplayerClose(MultiplayerSession* session) {
    if (session->connected) {
        netClientDestroy(&session->client);
    }
    netServerDestroy(session->server);
    memset(session, 0, sizeof *session);
}

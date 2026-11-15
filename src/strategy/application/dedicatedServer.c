#include "strategy/application/dedicatedServer.h"

#include "engine/platform/platform.h"
#include "network/netDiscovery.h"
#include "network/netServer.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapLoader.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    ERROR_CAPACITY = 512,
    /* The server looks at the network this often, which is well within a turn of three ticks. */
    WAIT_MILLISECONDS = 2,
};

/* Reads the hash of the game's definitions, with its code, and the map's hash and slots. */
static bool readHashes(const DedicatedServerSettings* settings, uint64_t* definitions,
                       uint64_t* map, uint32_t* slots, uint32_t* turnMilliseconds, char* title,
                       size_t titleCapacity) {
    char error[ERROR_CAPACITY];
    GameDefinitions* loaded = malloc(sizeof *loaded);
    GameMap* gameMap = malloc(sizeof *gameMap);
    bool read =
        loaded != NULL && gameMap != NULL &&
        definitionsLoadForGame(settings->gameFolder, gameCodeSimulation(settings->code),
                               settings->mods, loaded, error, sizeof error) &&
        mapLoad(settings->gameFolder, settings->mapName, loaded, gameMap, error, sizeof error);
    if (read) {
        *definitions = definitionsHash(loaded);
        *map = mapHash(gameMap);
        *slots = gameMap->playerCount;
        *turnMilliseconds = NET_TURN_TICKS * 1000 / loaded->ticksPerSecond;
        snprintf(title, titleCapacity, "%s", loaded->title);
        mapRelease(gameMap);
    } else {
        fprintf(stderr, "phantom: %s\n",
                loaded == NULL || gameMap == NULL ? "out of memory" : error);
    }
    free(gameMap);
    free(loaded);
    return read;
}

/* Gives the computer opponents their slots. */
static bool seatOpponents(NetServer* server, const DedicatedServerSettings* settings) {
    for (uint32_t number = 0; number < settings->opponentCount; number++) {
        const MatchOpponent* opponent = &settings->opponents[number];
        if (!netServerSetSlot(server, opponent->player, NET_SLOT_COMPUTER, opponent->script,
                              (uint8_t)opponent->difficulty)) {
            fprintf(stderr, "phantom: the map has no slot %u for an opponent\n",
                    opponent->player + 1);
            return false;
        }
    }
    return true;
}

static bool hasOpenSlot(const NetServer* server) {
    const NetLobby* lobby = netServerLobby(server);
    for (uint32_t slot = 0; slot < lobby->slotCount; slot++) {
        if (lobby->slots[slot].kind == NET_SLOT_OPEN) {
            return true;
        }
    }
    return false;
}

/*
 * Answers the network until the game has started and every player has left
 * it, announcing the game on the local network while its lobby waits.
 */
static void serve(NetServer* server, const DedicatedServerSettings* settings, const char* title) {
    NetBeacon* beacon = netBeaconCreate(NULL, NET_DISCOVERY_PORT);
    while (!netServerStarted(server) || netServerPlayerCount(server) > 0) {
        netServerUpdate(server);
        if (beacon != NULL && !netServerStarted(server)) {
            NetBeaconInfo info = netBeaconOfLobby(netServerLobby(server), title, settings->port);
            netBeaconAnnounce(beacon, &info);
        }
        if (!netServerStarted(server) && !hasOpenSlot(server) &&
            netServerStart(server, settings->seed)) {
            printf("server: the game started; players: %u\n", netServerPlayerCount(server));
            fflush(stdout);
        }
        platformSleep(WAIT_MILLISECONDS);
    }
    netBeaconDestroy(beacon);
}

bool dedicatedServerRun(const DedicatedServerSettings* settings) {
    uint64_t definitions = 0;
    uint64_t map = 0;
    uint32_t slots = 0;
    uint32_t turnMilliseconds = 0;
    char title[NET_NAME_CAPACITY];
    if (!readHashes(settings, &definitions, &map, &slots, &turnMilliseconds, title, sizeof title)) {
        return false;
    }
    char error[ERROR_CAPACITY];
    NetServer* server = netServerCreate(settings->port, settings->mapName, map, slots, definitions,
                                        error, sizeof error);
    if (server == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    netServerSetFogOfWar(server, settings->fogOfWar);
    netServerSetTurnLength(server, turnMilliseconds);
    bool seated = seatOpponents(server, settings);
    if (seated) {
        printf("server: waiting on port %u for players of %s\n", settings->port, settings->mapName);
        fflush(stdout);
        serve(server, settings, title);
        printf("server: every player left; disagreements: %u\n", netServerDesyncCount(server));
    }
    netServerDestroy(server);
    return seated;
}

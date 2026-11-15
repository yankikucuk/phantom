#include "network/netDiscovery.h"

#include "engine/core/byteStream.h"
#include "network/netTransport.h"

#include <enet/enet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    BEACON_VERSION = 1,
    BEACON_CAPACITY = 512,
};

static const uint8_t MAGIC[5] = {'P', 'H', 'L', 'A', 'N'};
static const uint32_t ANNOUNCE_MILLISECONDS = 1000;

struct NetBeacon {
    ENetSocket socket;
    ENetAddress target;
    uint32_t announcedAt;
    bool announced;
};

struct NetDiscovery {
    ENetSocket socket;
    uint32_t gameCount;
    NetFoundGame games[NET_DISCOVERY_MAX_GAMES];
};

static void writeText(ByteWriter* writer, const char* text) {
    size_t length = strlen(text);
    byteWriteNumber(writer, length, 2);
    byteWrite(writer, text, length);
}

static bool readText(ByteReader* reader, char* text, size_t capacity) {
    uint64_t length = byteReadNumber(reader, 2);
    const uint8_t* bytes = byteRead(reader, (size_t)length);
    if (bytes == NULL || length >= capacity) {
        return false;
    }
    memcpy(text, bytes, (size_t)length);
    text[length] = '\0';
    return true;
}

NetBeaconInfo netBeaconOfLobby(const NetLobby* lobby, const char* gameName, uint16_t port) {
    NetBeaconInfo info = {.port = port, .slots = (uint8_t)lobby->slotCount};
    snprintf(info.gameName, sizeof info.gameName, "%s", gameName);
    snprintf(info.gameVersion, sizeof info.gameVersion, "%s", netEngineVersion());
    snprintf(info.mapName, sizeof info.mapName, "%s", lobby->mapName);
    for (uint32_t slot = 0; slot < lobby->slotCount; slot++) {
        info.freeSlots += lobby->slots[slot].kind == NET_SLOT_OPEN;
    }
    return info;
}

size_t netBeaconEncode(const NetBeaconInfo* info, uint8_t* bytes, size_t capacity) {
    ByteWriter writer = {0};
    byteWrite(&writer, MAGIC, sizeof MAGIC);
    byteWriteNumber(&writer, BEACON_VERSION, 1);
    byteWriteNumber(&writer, NET_PROTOCOL_VERSION, 4);
    byteWriteNumber(&writer, info->port, 2);
    byteWriteNumber(&writer, info->freeSlots, 1);
    byteWriteNumber(&writer, info->slots, 1);
    writeText(&writer, info->gameName);
    writeText(&writer, info->gameVersion);
    writeText(&writer, info->mapName);
    size_t size = writer.failed || writer.size > capacity ? 0 : writer.size;
    if (size > 0) {
        memcpy(bytes, writer.bytes, size);
    }
    byteWriterRelease(&writer);
    return size;
}

bool netBeaconDecode(const uint8_t* bytes, size_t size, NetBeaconInfo* info) {
    *info = (NetBeaconInfo){0};
    ByteReader reader = byteReaderOf(bytes, size);
    const uint8_t* magic = byteRead(&reader, sizeof MAGIC);
    bool valid = magic != NULL && memcmp(magic, MAGIC, sizeof MAGIC) == 0 &&
                 byteReadNumber(&reader, 1) == BEACON_VERSION &&
                 byteReadNumber(&reader, 4) == NET_PROTOCOL_VERSION;
    if (!valid) {
        return false;
    }
    info->port = (uint16_t)byteReadNumber(&reader, 2);
    info->freeSlots = (uint8_t)byteReadNumber(&reader, 1);
    info->slots = (uint8_t)byteReadNumber(&reader, 1);
    return readText(&reader, info->gameName, sizeof info->gameName) &&
           readText(&reader, info->gameVersion, sizeof info->gameVersion) &&
           readText(&reader, info->mapName, sizeof info->mapName) && !reader.broken &&
           byteReaderRemaining(&reader) == 0 && info->port != 0 && info->freeSlots <= info->slots;
}

NetBeacon* netBeaconCreate(const char* host, uint16_t port) {
    NetBeacon* beacon = calloc(1, sizeof *beacon);
    if (beacon == NULL) {
        return NULL;
    }
    beacon->socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    beacon->target.port = port;
    beacon->target.host = ENET_HOST_BROADCAST;
    bool ready = beacon->socket != ENET_SOCKET_NULL &&
                 enet_socket_set_option(beacon->socket, ENET_SOCKOPT_NONBLOCK, 1) == 0 &&
                 enet_socket_set_option(beacon->socket, ENET_SOCKOPT_BROADCAST, 1) == 0 &&
                 (host == NULL || enet_address_set_host(&beacon->target, host) == 0);
    if (!ready) {
        netBeaconDestroy(beacon);
        return NULL;
    }
    return beacon;
}

void netBeaconAnnounce(NetBeacon* beacon, const NetBeaconInfo* info) {
    uint32_t now = netTransportTime();
    if (beacon->announced && now - beacon->announcedAt < ANNOUNCE_MILLISECONDS) {
        return;
    }
    uint8_t bytes[BEACON_CAPACITY];
    size_t size = netBeaconEncode(info, bytes, sizeof bytes);
    if (size == 0) {
        return;
    }
    ENetBuffer buffer = {.data = bytes, .dataLength = size};
    /* A beacon that cannot go out now simply goes out with the next. */
    (void)enet_socket_send(beacon->socket, &beacon->target, &buffer, 1);
    beacon->announced = true;
    beacon->announcedAt = now;
}

void netBeaconDestroy(NetBeacon* beacon) {
    if (beacon == NULL) {
        return;
    }
    if (beacon->socket != ENET_SOCKET_NULL) {
        enet_socket_destroy(beacon->socket);
    }
    free(beacon);
}

uint16_t netDiscoveryPort(const NetDiscovery* discovery) {
    ENetAddress address = {0};
    return enet_socket_get_address(discovery->socket, &address) == 0 ? address.port : 0;
}

NetDiscovery* netDiscoveryCreate(uint16_t port) {
    NetDiscovery* discovery = calloc(1, sizeof *discovery);
    if (discovery == NULL) {
        return NULL;
    }
    discovery->socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    ENetAddress address = {.host = ENET_HOST_ANY, .port = port};
    bool ready = discovery->socket != ENET_SOCKET_NULL &&
                 enet_socket_set_option(discovery->socket, ENET_SOCKOPT_NONBLOCK, 1) == 0 &&
                 enet_socket_set_option(discovery->socket, ENET_SOCKOPT_REUSEADDR, 1) == 0 &&
                 enet_socket_set_option(discovery->socket, ENET_SOCKOPT_BROADCAST, 1) == 0 &&
                 enet_socket_bind(discovery->socket, &address) == 0;
    if (!ready) {
        netDiscoveryDestroy(discovery);
        return NULL;
    }
    return discovery;
}

/* Notes a game heard from the address, as a new entry or in place of its older one. */
static void noteGame(NetDiscovery* discovery, const NetBeaconInfo* info, const char* address,
                     uint32_t now) {
    uint32_t place = 0;
    while (place < discovery->gameCount &&
           !(strcmp(discovery->games[place].address, address) == 0 &&
             discovery->games[place].info.port == info->port)) {
        place++;
    }
    if (place == NET_DISCOVERY_MAX_GAMES) {
        return;
    }
    discovery->gameCount += place == discovery->gameCount;
    NetFoundGame* game = &discovery->games[place];
    game->info = *info;
    snprintf(game->address, sizeof game->address, "%s", address);
    game->heardAt = now;
}

uint32_t netDiscoveryPoll(NetDiscovery* discovery, const NetFoundGame** games) {
    uint32_t now = netTransportTime();
    uint8_t bytes[BEACON_CAPACITY];
    for (;;) {
        ENetAddress from;
        ENetBuffer buffer = {.data = bytes, .dataLength = sizeof bytes};
        int received = enet_socket_receive(discovery->socket, &from, &buffer, 1);
        if (received <= 0) {
            break;
        }
        NetBeaconInfo info;
        char address[NET_DISCOVERY_ADDRESS_CAPACITY];
        if (netBeaconDecode(bytes, (size_t)received, &info) &&
            enet_address_get_host_ip(&from, address, sizeof address) == 0) {
            noteGame(discovery, &info, address, now);
        }
    }
    uint32_t kept = 0;
    for (uint32_t number = 0; number < discovery->gameCount; number++) {
        if (now - discovery->games[number].heardAt < NET_DISCOVERY_FORGET_AFTER) {
            discovery->games[kept++] = discovery->games[number];
        }
    }
    discovery->gameCount = kept;
    *games = discovery->games;
    return kept;
}

void netDiscoveryDestroy(NetDiscovery* discovery) {
    if (discovery == NULL) {
        return;
    }
    if (discovery->socket != ENET_SOCKET_NULL) {
        enet_socket_destroy(discovery->socket);
    }
    free(discovery);
}

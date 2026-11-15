#pragma once

#include "network/netProtocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Finding games on the local network, as decision 64 of the project
 * decides. A host whose game waits in its lobby announces it once a second
 * with a beacon, a small UDP datagram to the broadcast address of the
 * discovery port; a player's discovery listens on that port and lists the
 * games it hears, with the address they came from, and forgets a game it
 * has not heard for a few seconds. Beacons travel apart from the game's
 * connections and are not trusted: a player still joins through the
 * relay, which checks everything.
 *
 * A beacon holds, little-endian: the magic "PHLAN", the beacon version
 * (u8), the protocol version (u32), the relay's port (u16), the free and
 * all slots (u8 each), and the texts of the game's name, its version and
 * the map, each a length (u16) and its bytes.
 */

enum {
    /* The port that beacons go to unless a test chooses another. */
    NET_DISCOVERY_PORT = 47321,
    NET_DISCOVERY_MAX_GAMES = 16,
    /* A game not heard for this long, in milliseconds, is forgotten. */
    NET_DISCOVERY_FORGET_AFTER = 4000,
    NET_DISCOVERY_ADDRESS_CAPACITY = 64,
};

/* A game as its beacon tells it. */
typedef struct NetBeaconInfo {
    char gameName[NET_NAME_CAPACITY];
    char gameVersion[NET_NAME_CAPACITY];
    char mapName[NET_MAP_CAPACITY];
    uint16_t port;
    uint8_t freeSlots;
    uint8_t slots;
} NetBeaconInfo;

/* A game that a discovery heard: its beacon, where it came from and when. */
typedef struct NetFoundGame {
    NetBeaconInfo info;
    char address[NET_DISCOVERY_ADDRESS_CAPACITY];
    uint32_t heardAt;
} NetFoundGame;

typedef struct NetBeacon NetBeacon;
typedef struct NetDiscovery NetDiscovery;

/*
 * Opens a beacon that announces to the port of the host, which is NULL for
 * the broadcast address of the local network. It returns NULL when no
 * socket can be opened. ENet must have been started.
 */
NetBeacon* netBeaconCreate(const char* host, uint16_t port);

/* Sends the game's beacon when a second has passed since the last one. */
void netBeaconAnnounce(NetBeacon* beacon, const NetBeaconInfo* info);

void netBeaconDestroy(NetBeacon* beacon);

/*
 * Listens for beacons on the port, NET_DISCOVERY_PORT outside tests. It
 * returns NULL when the port cannot be opened, as when another listener on
 * the machine holds it. Port 0 lets the system choose a free port, which
 * netDiscoveryPort then tells.
 */
NetDiscovery* netDiscoveryCreate(uint16_t port);

/* Returns the port that the listener is bound to, or 0 when the system cannot tell. */
uint16_t netDiscoveryPort(const NetDiscovery* discovery);

/*
 * Reads every beacon that waits, never blocking, forgets the games not
 * heard for a while, and returns the games heard, the newest first heard
 * last, of the protocol version of this engine only.
 */
uint32_t netDiscoveryPoll(NetDiscovery* discovery, const NetFoundGame** games);

void netDiscoveryDestroy(NetDiscovery* discovery);

/*
 * Fills a beacon for a lobby: the game's name, this engine's version, which
 * a player's must match, the relay's port, the map and the open slots.
 */
NetBeaconInfo netBeaconOfLobby(const NetLobby* lobby, const char* gameName, uint16_t port);

/* Writes a beacon's bytes into the buffer and returns their number, or zero when it is too small.
 */
size_t netBeaconEncode(const NetBeaconInfo* info, uint8_t* bytes, size_t capacity);

/* Reads a beacon's bytes; it returns false for anything else or another protocol version. */
bool netBeaconDecode(const uint8_t* bytes, size_t size, NetBeaconInfo* info);

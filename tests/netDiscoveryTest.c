/*
 * Tests finding games on the local network: a beacon's bytes come back as
 * they were written, foreign bytes and beacons of another protocol are not
 * taken, and a beacon sent to the loopback address reaches a discovery,
 * which lists the game once with the address it came from.
 */

#include "network/netDiscovery.h"
#include "check.h"
#include "network/netTransport.h"

#include <stdlib.h>
#include <string.h>

static const NetBeaconInfo CROSSING = {
    .gameName = "Test Game",
    .gameVersion = "1.0.0",
    .mapName = "crossing",
    .port = 40123,
    .freeSlots = 1,
    .slots = 2,
};

static void testBytes(void) {
    uint8_t bytes[512];
    size_t size = netBeaconEncode(&CROSSING, bytes, sizeof bytes);
    CHECK(size > 0);
    NetBeaconInfo read;
    CHECK(netBeaconDecode(bytes, size, &read));
    CHECK(strcmp(read.gameName, "Test Game") == 0 && strcmp(read.mapName, "crossing") == 0);
    CHECK(read.port == 40123 && read.freeSlots == 1 && read.slots == 2);
    CHECK(!netBeaconDecode(bytes, size - 1, &read));
    bytes[0] = 'X';
    CHECK(!netBeaconDecode(bytes, size, &read));
    CHECK(netBeaconEncode(&CROSSING, bytes, 8) == 0);
}

static void testLoopback(void) {
    NetDiscovery* discovery = netDiscoveryCreate(0);
    CHECK(discovery != NULL);
    uint16_t port = netDiscoveryPort(discovery);
    CHECK(port != 0);
    NetBeacon* beacon = netBeaconCreate("127.0.0.1", port);
    CHECK(discovery != NULL && beacon != NULL);
    const NetFoundGame* games = NULL;
    uint32_t count = 0;
    uint32_t started = netTransportTime();
    while (count == 0 && netTransportTime() - started < 3000) {
        netBeaconAnnounce(beacon, &CROSSING);
        count = netDiscoveryPoll(discovery, &games);
    }
    CHECK(count == 1);
    CHECK(strcmp(games[0].address, "127.0.0.1") == 0 && games[0].info.port == 40123);
    /* The same game heard again stays one entry. */
    started = netTransportTime();
    while (netTransportTime() - started < 1200) {
        netBeaconAnnounce(beacon, &CROSSING);
        count = netDiscoveryPoll(discovery, &games);
    }
    CHECK(count == 1);
    netBeaconDestroy(beacon);
    netDiscoveryDestroy(discovery);
}

int main(void) {
    CHECK(netTransportStartup());
    testBytes();
    testLoopback();
    netTransportShutdown();
    return EXIT_SUCCESS;
}

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The transport of multiplayer games over UDP through ENet, which delivers
 * every message reliably and in order. A relay listens for up to its
 * number of peers; a client connects to one relay, which is its peer 0.
 * The transport only moves bytes; netProtocol.h gives them meaning.
 *
 * For tests a transport can pretend to be a poor network: it drops a share
 * of the raw datagrams it receives, which ENet then sends again, and holds
 * every message it receives for a delay before handing it over.
 */

typedef struct NetTransport NetTransport;

typedef enum NetEventKind {
    NET_EVENT_CONNECTED,
    NET_EVENT_DISCONNECTED,
    NET_EVENT_MESSAGE,
} NetEventKind;

/* An event of a peer. A message's bytes stay valid until the next call to netTransportPoll. */
typedef struct NetEvent {
    NetEventKind kind;
    uint32_t peer;
    const uint8_t* bytes;
    size_t size;
} NetEvent;

/* Returns a clock in milliseconds, for timeouts; it wraps after some seven weeks. */
uint32_t netTransportTime(void);

/* Starts ENet once for the process; every successful call needs a call to netTransportShutdown. */
bool netTransportStartup(void);
void netTransportShutdown(void);

/*
 * Listens on the UDP port of every address for up to the number of peers,
 * or returns NULL. Port 0 lets the system choose a free port, which
 * netTransportPort then tells.
 */
NetTransport* netTransportListen(uint16_t port, uint32_t peerCount);

/* Returns the port that a listening transport is bound to. */
uint16_t netTransportPort(const NetTransport* transport);

/*
 * Starts connecting to a relay at the host name or address and port, or
 * returns NULL when the name cannot be resolved. The connection is made
 * when the NET_EVENT_CONNECTED event arrives.
 */
NetTransport* netTransportConnect(const char* host, uint16_t port);

/* Closes every connection, telling the peers, and frees the transport. */
void netTransportClose(NetTransport* transport);

/* Sends a message to a peer. It returns false when the peer is not connected. */
bool netTransportSend(NetTransport* transport, uint32_t peer, const uint8_t* bytes, size_t size);

/* Sends the network what waits to go out, without waiting for anything. */
void netTransportFlush(NetTransport* transport);

/*
 * Disconnects a peer once the messages already sent to it have gone out;
 * both sides then receive NET_EVENT_DISCONNECTED.
 */
void netTransportDrop(NetTransport* transport, uint32_t peer);

/* Writes the next event and returns true, or returns false when none waits. It never blocks. */
bool netTransportPoll(NetTransport* transport, NetEvent* event);

/*
 * Makes the transport drop a share, from 0 to 1, of the datagrams it
 * receives, chosen by the seed, and hold every message it receives for the
 * delay, as tests of a poor network ask.
 */
void netTransportSimulate(NetTransport* transport, float lossShare, uint32_t delayMilliseconds,
                          uint64_t seed);

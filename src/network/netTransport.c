#include "network/netTransport.h"

#include <enet/enet.h>

#include <stdlib.h>
#include <string.h>

enum {
    CHANNEL_COUNT = 1,
    /* A message held back for the simulated delay waits in a list of at most this many. */
    HELD_CAPACITY = 4096,
    /* How long ENet tries to reach a peer before it gives up, in milliseconds. */
    CONNECT_TIMEOUT = 5000,
};

/* A message received while a delay is simulated, held until its time has come. */
typedef struct HeldMessage {
    uint32_t releaseTime;
    uint32_t peer;
    uint8_t* bytes;
    size_t size;
} HeldMessage;

struct NetTransport {
    ENetHost* host;
    bool client;
    /* The message handed out last, freed at the next poll. */
    ENetPacket* lastPacket;
    uint8_t* lastHeld;
    float lossShare;
    uint32_t delay;
    uint64_t random;
    HeldMessage* held;
    uint32_t heldCount;
};

/*
 * ENet's intercept callback gets only the host, so the transports that
 * simulate loss are found through this short list. Only tests use it.
 */
enum { LOSSY_CAPACITY = 16 };
static NetTransport* lossyTransports[LOSSY_CAPACITY];

static int startupCount;

uint32_t netTransportTime(void) {
    return enet_time_get();
}

bool netTransportStartup(void) {
    if (startupCount == 0 && enet_initialize() != 0) {
        return false;
    }
    startupCount++;
    return true;
}

void netTransportShutdown(void) {
    if (startupCount == 0) {
        return;
    }
    startupCount--;
    if (startupCount == 0) {
        enet_deinitialize();
    }
}

static NetTransport* wrap(ENetHost* host, bool client) {
    if (host == NULL) {
        return NULL;
    }
    NetTransport* transport = calloc(1, sizeof *transport);
    if (transport == NULL) {
        enet_host_destroy(host);
        return NULL;
    }
    transport->host = host;
    transport->client = client;
    return transport;
}

NetTransport* netTransportListen(uint16_t port, uint32_t peerCount) {
    ENetAddress address = {.host = ENET_HOST_ANY, .port = port};
    return wrap(enet_host_create(&address, peerCount, CHANNEL_COUNT, 0, 0), false);
}

uint16_t netTransportPort(const NetTransport* transport) {
    return transport->host->address.port;
}

NetTransport* netTransportConnect(const char* host, uint16_t port) {
    ENetAddress address = {.port = port};
    if (enet_address_set_host(&address, host) != 0) {
        return NULL;
    }
    NetTransport* transport = wrap(enet_host_create(NULL, 1, CHANNEL_COUNT, 0, 0), true);
    if (transport == NULL) {
        return NULL;
    }
    ENetPeer* peer = enet_host_connect(transport->host, &address, CHANNEL_COUNT, 0);
    if (peer == NULL) {
        netTransportClose(transport);
        return NULL;
    }
    enet_peer_timeout(peer, 0, CONNECT_TIMEOUT, CONNECT_TIMEOUT);
    return transport;
}

static void forgetLast(NetTransport* transport) {
    if (transport->lastPacket != NULL) {
        enet_packet_destroy(transport->lastPacket);
        transport->lastPacket = NULL;
    }
    free(transport->lastHeld);
    transport->lastHeld = NULL;
}

void netTransportClose(NetTransport* transport) {
    if (transport == NULL) {
        return;
    }
    for (size_t index = 0; index < transport->host->peerCount; index++) {
        ENetPeer* peer = &transport->host->peers[index];
        if (peer->state == ENET_PEER_STATE_CONNECTED) {
            enet_peer_disconnect_now(peer, 0);
        }
    }
    for (uint32_t index = 0; index < LOSSY_CAPACITY; index++) {
        lossyTransports[index] =
            lossyTransports[index] == transport ? NULL : lossyTransports[index];
    }
    forgetLast(transport);
    for (uint32_t index = 0; index < transport->heldCount; index++) {
        free(transport->held[index].bytes);
    }
    free(transport->held);
    enet_host_destroy(transport->host);
    free(transport);
}

static ENetPeer* peerOf(NetTransport* transport, uint32_t peer) {
    if (peer >= transport->host->peerCount) {
        return NULL;
    }
    ENetPeer* found = &transport->host->peers[peer];
    return found->state == ENET_PEER_STATE_CONNECTED ? found : NULL;
}

bool netTransportSend(NetTransport* transport, uint32_t peer, const uint8_t* bytes, size_t size) {
    ENetPeer* target = peerOf(transport, peer);
    ENetPacket* packet =
        target != NULL ? enet_packet_create(bytes, size, ENET_PACKET_FLAG_RELIABLE) : NULL;
    if (packet == NULL) {
        return false;
    }
    if (enet_peer_send(target, 0, packet) != 0) {
        enet_packet_destroy(packet);
        return false;
    }
    return true;
}

void netTransportFlush(NetTransport* transport) {
    enet_host_flush(transport->host);
}

void netTransportDrop(NetTransport* transport, uint32_t peer) {
    ENetPeer* target = peerOf(transport, peer);
    /* The messages already queued for the peer, such as the reason it is refused, go out first. */
    if (target != NULL) {
        enet_peer_disconnect_later(target, 0);
    }
}

/* A small generator of the xorshift family, for choosing the datagrams to lose. */
static uint32_t nextRandom(uint64_t* state) {
    *state ^= *state << 13;
    *state ^= *state >> 7;
    *state ^= *state << 17;
    return (uint32_t)(*state >> 32);
}

static int ENET_CALLBACK loseSome(ENetHost* host, ENetEvent* event) {
    (void)event;
    for (uint32_t index = 0; index < LOSSY_CAPACITY; index++) {
        NetTransport* transport = lossyTransports[index];
        if (transport != NULL && transport->host == host) {
            float roll = (float)(nextRandom(&transport->random) & 0xFFFFU) / 65536.0F;
            return roll < transport->lossShare ? 1 : 0;
        }
    }
    return 0;
}

void netTransportSimulate(NetTransport* transport, float lossShare, uint32_t delayMilliseconds,
                          uint64_t seed) {
    transport->lossShare = lossShare;
    transport->delay = delayMilliseconds;
    transport->random = seed | 1U;
    if (transport->held == NULL && delayMilliseconds > 0) {
        transport->held = calloc(HELD_CAPACITY, sizeof(HeldMessage));
    }
    if (lossShare > 0.0F) {
        for (uint32_t index = 0; index < LOSSY_CAPACITY; index++) {
            if (lossyTransports[index] == NULL || lossyTransports[index] == transport) {
                lossyTransports[index] = transport;
                transport->host->intercept = loseSome;
                break;
            }
        }
    }
}

/* Holds a received message back for the simulated delay; a full list hands it over at once. */
static bool holdBack(NetTransport* transport, uint32_t peer, ENetPacket* packet) {
    if (transport->held == NULL || transport->heldCount == HELD_CAPACITY) {
        return false;
    }
    uint8_t* bytes = malloc(packet->dataLength > 0 ? packet->dataLength : 1);
    if (bytes == NULL) {
        return false;
    }
    memcpy(bytes, packet->data, packet->dataLength);
    transport->held[transport->heldCount++] =
        (HeldMessage){enet_time_get() + transport->delay, peer, bytes, packet->dataLength};
    enet_packet_destroy(packet);
    return true;
}

/* Tells whether one millisecond clock reading comes before another, across the clock's wrap. */
static bool isBefore(uint32_t first, uint32_t second) {
    return (int32_t)(first - second) < 0;
}

/* Hands over the oldest held message once its time has come; messages keep their order. */
static bool releaseHeld(NetTransport* transport, NetEvent* event) {
    if (transport->heldCount == 0 || isBefore(enet_time_get(), transport->held[0].releaseTime)) {
        return false;
    }
    HeldMessage message = transport->held[0];
    memmove(transport->held, transport->held + 1, sizeof(HeldMessage) * (transport->heldCount - 1));
    transport->heldCount--;
    transport->lastHeld = message.bytes;
    *event = (NetEvent){NET_EVENT_MESSAGE, message.peer, message.bytes, message.size};
    return true;
}

bool netTransportPoll(NetTransport* transport, NetEvent* event) {
    forgetLast(transport);
    ENetEvent received;
    while (enet_host_service(transport->host, &received, 0) > 0) {
        uint32_t peer = (uint32_t)(received.peer - transport->host->peers);
        if (received.type == ENET_EVENT_TYPE_CONNECT) {
            /* A machine that stops answering counts as gone within seconds, not half a minute. */
            enet_peer_timeout(received.peer, 0, CONNECT_TIMEOUT, CONNECT_TIMEOUT * 2);
            *event = (NetEvent){.kind = NET_EVENT_CONNECTED, .peer = peer};
            return true;
        }
        if (received.type == ENET_EVENT_TYPE_DISCONNECT) {
            *event = (NetEvent){.kind = NET_EVENT_DISCONNECTED, .peer = peer};
            return true;
        }
        if (received.type != ENET_EVENT_TYPE_RECEIVE) {
            continue;
        }
        if (transport->delay > 0 && holdBack(transport, peer, received.packet)) {
            continue;
        }
        if (transport->heldCount > 0) {
            /* Earlier messages are still held, so this one waits behind them to keep the order. */
            if (holdBack(transport, peer, received.packet)) {
                continue;
            }
        }
        transport->lastPacket = received.packet;
        *event =
            (NetEvent){NET_EVENT_MESSAGE, peer, received.packet->data, received.packet->dataLength};
        return true;
    }
    return releaseHeld(transport, event);
}

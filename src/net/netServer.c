#include "net/netServer.h"

#include "net/netRelay.h"
#include "net/netTransport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    /* The relay accepts a few more connections than slots, to refuse the extra ones politely. */
    SPARE_CONNECTIONS = 4,
    NO_SLOT = 0xFF,
};

struct NetServer {
    NetTransport* transport;
    NetLobby lobby;
    bool started;
    NetRelay relay;
    uint32_t peerCount;
    /* The slot of every connection, or NO_SLOT for one that has none. */
    uint8_t slotOfPeer[NET_MAX_SLOTS + SPARE_CONNECTIONS];
    uint32_t desyncCount;
    uint64_t definitionsHash;
    /* The message being written or read, kept here because a turn is large. */
    NetMessage* message;
    NetTurn* turn;
};

NetServer* netServerCreate(uint16_t port, const char* mapName, uint64_t mapHash, uint32_t slotCount,
                           uint64_t definitionsHash, char* error, size_t errorCapacity) {
    NetServer* server = calloc(1, sizeof *server);
    if (server == NULL || slotCount == 0 || slotCount > NET_MAX_SLOTS || !netTransportStartup()) {
        snprintf(error, errorCapacity, "the relay cannot start");
        free(server);
        return NULL;
    }
    server->peerCount = NET_MAX_SLOTS + SPARE_CONNECTIONS;
    server->transport = netTransportListen(port, server->peerCount);
    server->message = calloc(1, sizeof *server->message);
    server->turn = calloc(1, sizeof *server->turn);
    if (server->transport == NULL || server->message == NULL || server->turn == NULL) {
        snprintf(error, errorCapacity, "the port %u cannot be opened for the game", port);
        netServerDestroy(server);
        return NULL;
    }
    memset(server->slotOfPeer, NO_SLOT, sizeof server->slotOfPeer);
    snprintf(server->lobby.mapName, sizeof server->lobby.mapName, "%s", mapName);
    server->lobby.mapHash = mapHash;
    server->lobby.slotCount = slotCount;
    server->lobby.fogOfWar = true;
    server->definitionsHash = definitionsHash;
    return server;
}

void netServerDestroy(NetServer* server) {
    if (server == NULL) {
        return;
    }
    netTransportClose(server->transport);
    netTransportShutdown();
    netRelayDestroy(&server->relay);
    free(server->message);
    free(server->turn);
    free(server);
}

static void sendMessage(NetServer* server, uint32_t peer, const NetMessage* message) {
    ByteWriter writer = {0};
    if (netEncode(message, &writer)) {
        netTransportSend(server->transport, peer, writer.bytes, writer.size);
    }
    byteWriterRelease(&writer);
}

/* Sends a message to every connection that holds a slot. */
static void sendToPlayers(NetServer* server, const NetMessage* message) {
    ByteWriter writer = {0};
    if (netEncode(message, &writer)) {
        for (uint32_t peer = 0; peer < server->peerCount; peer++) {
            if (server->slotOfPeer[peer] != NO_SLOT) {
                netTransportSend(server->transport, peer, writer.bytes, writer.size);
            }
        }
    }
    byteWriterRelease(&writer);
}

static void sendLobby(NetServer* server) {
    *server->message = (NetMessage){.kind = NET_LOBBY, .lobby = server->lobby};
    sendToPlayers(server, server->message);
}

static void refuse(NetServer* server, uint32_t peer, const char* reason) {
    *server->message = (NetMessage){.kind = NET_REFUSE};
    snprintf(server->message->text, sizeof server->message->text, "%s", reason);
    sendMessage(server, peer, server->message);
    netTransportDrop(server->transport, peer);
}

static void welcome(NetServer* server, uint32_t peer, const NetMessage* hello) {
    char reason[NET_REASON_CAPACITY];
    if (hello->version != NET_PROTOCOL_VERSION ||
        strcmp(hello->engineVersion, netEngineVersion()) != 0) {
        snprintf(reason, sizeof reason, "the host runs Phantom %s, and this machine %s",
                 netEngineVersion(),
                 hello->version == NET_PROTOCOL_VERSION ? hello->engineVersion : "an older one");
        refuse(server, peer, reason);
        return;
    }
    if (hello->number != server->definitionsHash) {
        refuse(server, peer, "the game's definitions differ from the host's");
        return;
    }
    if (server->started || server->slotOfPeer[peer] != NO_SLOT) {
        refuse(server, peer, "the game has started");
        return;
    }
    for (uint32_t slot = 0; slot < server->lobby.slotCount; slot++) {
        NetSlot* place = &server->lobby.slots[slot];
        if (place->kind == NET_SLOT_OPEN) {
            *place = (NetSlot){.kind = NET_SLOT_HUMAN};
            snprintf(place->name, sizeof place->name, "%s", hello->text);
            server->slotOfPeer[peer] = (uint8_t)slot;
            *server->message = (NetMessage){.kind = NET_WELCOME, .slot = (uint8_t)slot};
            sendMessage(server, peer, server->message);
            sendLobby(server);
            return;
        }
    }
    refuse(server, peer, "every slot of the game is taken");
}

/* Hands out every turn that is complete. */
static void handOutTurns(NetServer* server) {
    while (netRelayTakeTurn(&server->relay, server->turn)) {
        server->message->kind = NET_TURN;
        server->message->commands = *server->turn;
        sendToPlayers(server, server->message);
    }
}

static void takeHash(NetServer* server, uint8_t slot, const NetMessage* message) {
    NetHashVerdict verdict =
        netRelayAcceptHash(&server->relay, slot, message->turn, message->number);
    if (verdict == NET_HASH_DISAGREE) {
        server->desyncCount++;
        *server->message = (NetMessage){.kind = NET_DESYNC, .turn = message->turn};
        sendToPlayers(server, server->message);
    }
}

static void answer(NetServer* server, uint32_t peer, const uint8_t* bytes, size_t size) {
    NetMessage* message = server->message;
    if (!netDecode(bytes, size, message)) {
        return;
    }
    uint8_t slot = server->slotOfPeer[peer];
    if (message->kind == NET_HELLO) {
        NetMessage hello = *message;
        welcome(server, peer, &hello);
        return;
    }
    if (slot == NO_SLOT) {
        return;
    }
    if (message->kind == NET_READY && !server->started) {
        /* Only a player with the host's map may be ready; the lobby tells them they are not. */
        server->lobby.slots[slot].ready =
            message->ready && message->number == server->lobby.mapHash;
        sendLobby(server);
    } else if (message->kind == NET_TURN_COMMANDS && server->started) {
        *server->turn = message->commands;
        if (netRelayAccept(&server->relay, slot, server->turn)) {
            handOutTurns(server);
        }
    } else if (message->kind == NET_TURN_HASH && server->started) {
        NetMessage hash = {.kind = NET_TURN_HASH, .turn = message->turn, .number = message->number};
        takeHash(server, slot, &hash);
    }
}

/* A player who leaves the lobby frees the slot; one who leaves the game is replaced. */
static void leave(NetServer* server, uint32_t peer) {
    uint8_t slot = server->slotOfPeer[peer];
    server->slotOfPeer[peer] = NO_SLOT;
    if (slot == NO_SLOT) {
        return;
    }
    if (!server->started) {
        server->lobby.slots[slot] = (NetSlot){.kind = NET_SLOT_OPEN};
        sendLobby(server);
        return;
    }
    uint32_t turn = netRelayRemoveSlot(&server->relay, slot);
    *server->message = (NetMessage){.kind = NET_PLAYER_REPLACED, .slot = slot, .turn = turn};
    sendToPlayers(server, server->message);
    handOutTurns(server);
}

void netServerUpdate(NetServer* server) {
    NetEvent event;
    while (netTransportPoll(server->transport, &event)) {
        if (event.kind == NET_EVENT_MESSAGE) {
            answer(server, event.peer, event.bytes, event.size);
        } else if (event.kind == NET_EVENT_DISCONNECTED) {
            leave(server, event.peer);
        }
    }
    netTransportFlush(server->transport);
}

bool netServerSetSlot(NetServer* server, uint8_t slot, NetSlotKind kind, const char* script,
                      uint8_t difficulty) {
    if (server->started || slot >= server->lobby.slotCount || kind == NET_SLOT_HUMAN ||
        server->lobby.slots[slot].kind == NET_SLOT_HUMAN) {
        return false;
    }
    NetSlot* place = &server->lobby.slots[slot];
    *place = (NetSlot){.kind = (uint8_t)kind, .difficulty = difficulty};
    if (kind == NET_SLOT_COMPUTER) {
        snprintf(place->script, sizeof place->script, "%s", script);
        snprintf(place->name, sizeof place->name, "Computer");
        place->ready = true;
    }
    sendLobby(server);
    return true;
}

bool netServerSetMap(NetServer* server, const char* mapName, uint64_t mapHash, uint32_t slotCount) {
    if (server->started || slotCount == 0 || slotCount > NET_MAX_SLOTS) {
        return false;
    }
    for (uint32_t slot = slotCount; slot < server->lobby.slotCount; slot++) {
        if (server->lobby.slots[slot].kind == NET_SLOT_HUMAN) {
            return false;
        }
    }
    for (uint32_t slot = 0; slot < NET_MAX_SLOTS; slot++) {
        if (slot >= slotCount || server->lobby.slots[slot].kind != NET_SLOT_HUMAN) {
            server->lobby.slots[slot] = (NetSlot){.kind = NET_SLOT_OPEN};
        }
        server->lobby.slots[slot].ready = false;
    }
    snprintf(server->lobby.mapName, sizeof server->lobby.mapName, "%s", mapName);
    server->lobby.mapHash = mapHash;
    server->lobby.slotCount = slotCount;
    sendLobby(server);
    return true;
}

bool netServerStart(NetServer* server, uint64_t seed) {
    uint32_t humans = 0;
    for (uint32_t slot = 0; slot < server->lobby.slotCount; slot++) {
        const NetSlot* place = &server->lobby.slots[slot];
        if (place->kind == NET_SLOT_HUMAN && !place->ready) {
            return false;
        }
        humans += place->kind == NET_SLOT_HUMAN;
    }
    if (server->started || humans == 0) {
        return false;
    }
    for (uint32_t slot = 0; slot < server->lobby.slotCount; slot++) {
        if (server->lobby.slots[slot].kind == NET_SLOT_OPEN) {
            server->lobby.slots[slot].kind = NET_SLOT_CLOSED;
        }
    }
    if (!netRelayCreate(&server->relay, &server->lobby, 0)) {
        return false;
    }
    server->started = true;
    *server->message = (NetMessage){.kind = NET_START, .lobby = server->lobby, .number = seed};
    sendToPlayers(server, server->message);
    netTransportFlush(server->transport);
    return true;
}

const NetLobby* netServerLobby(const NetServer* server) {
    return &server->lobby;
}

bool netServerStarted(const NetServer* server) {
    return server->started;
}

void netServerSetFogOfWar(NetServer* server, bool fogOfWar) {
    if (!server->started) {
        server->lobby.fogOfWar = fogOfWar;
        sendLobby(server);
    }
}

uint32_t netServerPlayerCount(const NetServer* server) {
    uint32_t count = 0;
    for (uint32_t peer = 0; peer < server->peerCount; peer++) {
        count += server->slotOfPeer[peer] != NO_SLOT;
    }
    return count;
}

uint32_t netServerDesyncCount(const NetServer* server) {
    return server->desyncCount;
}

#include "network/netServerInternal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The relay before the game and the work that every message shares: it
 * takes connections, greets players into slots, keeps the lobby, and
 * starts the game, a new one or a resumed one. netServerGame.c runs it.
 */

NetServer* netServerCreate(uint16_t port, const char* mapName, uint64_t mapHash, uint32_t slotCount,
                           uint64_t definitionsHash, char* error, size_t errorCapacity) {
    NetServer* server = calloc(1, sizeof *server);
    if (server == NULL || slotCount == 0 || slotCount > NET_MAX_SLOTS || !netTransportStartup()) {
        snprintf(error, errorCapacity, "the relay cannot start");
        free(server);
        return NULL;
    }
    server->transport = netTransportListen(port, SERVER_PEER_CAPACITY);
    server->message = calloc(1, sizeof *server->message);
    server->turn = calloc(1, sizeof *server->turn);
    if (server->transport == NULL || server->message == NULL || server->turn == NULL) {
        snprintf(error, errorCapacity, "the port %u cannot be opened for the game", port);
        netServerDestroy(server);
        return NULL;
    }
    memset(server->slotOfPeer, SERVER_NO_SLOT, sizeof server->slotOfPeer);
    snprintf(server->lobby.mapName, sizeof server->lobby.mapName, "%s", mapName);
    server->lobby.mapHash = mapHash;
    server->lobby.slotCount = slotCount;
    server->lobby.fogOfWar = true;
    server->definitionsHash = definitionsHash;
    server->patience = SERVER_DEFAULT_PATIENCE;
    server->turnMilliseconds = 100;
    return server;
}

void netServerDestroy(NetServer* server) {
    if (server == NULL) {
        return;
    }
    netTransportClose(server->transport);
    netTransportShutdown();
    netRelayDestroy(&server->relay);
    byteWriterRelease(&server->backlog);
    free(server->resumeState);
    free(server->message);
    free(server->turn);
    free(server);
}

void serverSend(NetServer* server, uint32_t peer, const NetMessage* message) {
    ByteWriter writer = {0};
    if (netEncode(message, &writer)) {
        netTransportSend(server->transport, peer, writer.bytes, writer.size);
    }
    byteWriterRelease(&writer);
}

void serverSendToPlayers(NetServer* server, const NetMessage* message) {
    ByteWriter writer = {0};
    if (netEncode(message, &writer)) {
        for (uint32_t peer = 0; peer < SERVER_PEER_CAPACITY; peer++) {
            if (server->slotOfPeer[peer] != SERVER_NO_SLOT) {
                netTransportSend(server->transport, peer, writer.bytes, writer.size);
            }
        }
    }
    byteWriterRelease(&writer);
}

void serverSendLobby(NetServer* server) {
    *server->message = (NetMessage){.kind = NET_LOBBY, .lobby = server->lobby};
    serverSendToPlayers(server, server->message);
}

void serverRefuse(NetServer* server, uint32_t peer, const char* reason) {
    *server->message = (NetMessage){.kind = NET_REFUSE};
    snprintf(server->message->text, sizeof server->message->text, "%s", reason);
    serverSend(server, peer, server->message);
    netTransportDrop(server->transport, peer);
}

/*
 * Picks a lobby slot for an arriving player: in a resumed game the slot
 * kept for the player's name, or else the first open slot.
 */
static int32_t lobbySlotFor(const NetServer* server, const char* name) {
    int32_t first = -1;
    for (uint32_t slot = 0; slot < server->lobby.slotCount; slot++) {
        if (server->lobby.slots[slot].kind != NET_SLOT_OPEN) {
            continue;
        }
        if (strcmp(server->slots[slot].reservedName, name) == 0) {
            return (int32_t)slot;
        }
        first = first < 0 ? (int32_t)slot : first;
    }
    return first;
}

/*
 * Moves a player of the lobby to an open slot of their choosing, which may
 * be one that a resumed game keeps for a player of another name. The player
 * is no longer ready, the old slot becomes open and keeps whatever name it
 * waits for, and the player is welcomed to the new slot.
 */
static void moveToSlot(NetServer* server, uint32_t peer, uint8_t from, uint8_t to) {
    if (to >= server->lobby.slotCount || to == from ||
        server->lobby.slots[to].kind != NET_SLOT_OPEN) {
        return;
    }
    NetSlot moved = server->lobby.slots[from];
    moved.ready = false;
    server->lobby.slots[to] = moved;
    server->lobby.slots[from] = (NetSlot){.kind = NET_SLOT_OPEN};
    server->slotOfPeer[peer] = to;
    *server->message = (NetMessage){.kind = NET_WELCOME, .slot = to};
    serverSend(server, peer, server->message);
    serverSendLobby(server);
}

static void welcome(NetServer* server, uint32_t peer, const NetMessage* hello) {
    char reason[NET_REASON_CAPACITY];
    if (hello->version != NET_PROTOCOL_VERSION ||
        strcmp(hello->engineVersion, netEngineVersion()) != 0) {
        snprintf(reason, sizeof reason, "the host runs Phantom %s, and this machine %s",
                 netEngineVersion(),
                 hello->version == NET_PROTOCOL_VERSION ? hello->engineVersion
                                                        : "one of another protocol version");
        serverRefuse(server, peer, reason);
        return;
    }
    if (hello->number != server->definitionsHash) {
        serverRefuse(server, peer, "the game's definitions differ from the host's");
        return;
    }
    if (server->slotOfPeer[peer] != SERVER_NO_SLOT) {
        return;
    }
    if (server->started) {
        serverWelcomeToGame(server, peer, hello);
        return;
    }
    int32_t slot = lobbySlotFor(server, hello->text);
    if (slot < 0) {
        serverRefuse(server, peer, "every slot of the game is taken");
        return;
    }
    NetSlot* place = &server->lobby.slots[slot];
    *place = (NetSlot){.kind = NET_SLOT_HUMAN};
    snprintf(place->name, sizeof place->name, "%s", hello->text);
    server->slotOfPeer[peer] = (uint8_t)slot;
    *server->message = (NetMessage){.kind = NET_WELCOME, .slot = (uint8_t)slot};
    serverSend(server, peer, server->message);
    serverSendLobby(server);
}

static void answer(NetServer* server, uint32_t peer, const uint8_t* bytes, size_t size) {
    NetMessage* message = server->message;
    if (!netDecode(bytes, size, message)) {
        return;
    }
    if (message->kind == NET_HELLO) {
        NetMessage hello = *message;
        welcome(server, peer, &hello);
        return;
    }
    uint8_t slot = server->slotOfPeer[peer];
    bool joining = server->joinStage != JOIN_NONE && peer == server->joinPeer;
    if (slot == SERVER_NO_SLOT && !joining) {
        return;
    }
    if (message->kind == NET_PING) {
        if (slot != SERVER_NO_SLOT) {
            serverTakePing(server, slot, (uint32_t)message->number);
        }
        return;
    }
    if (message->kind == NET_CHAT) {
        if (slot != SERVER_NO_SLOT) {
            serverForwardChat(server, slot, message);
        }
        return;
    }
    if (server->started) {
        serverAnswerInGame(server, peer, slot, message);
    } else if (message->kind == NET_READY && slot != SERVER_NO_SLOT) {
        /* Only a player with the host's map may be ready; the lobby tells them they are not. */
        server->lobby.slots[slot].ready =
            message->ready && message->number == server->lobby.mapHash;
        serverSendLobby(server);
    } else if (message->kind == NET_CHOOSE_SLOT && slot != SERVER_NO_SLOT) {
        moveToSlot(server, peer, slot, message->slot);
    }
}

/* A player who leaves the lobby frees the slot; netServerGame.c handles one who leaves the game. */
static void leave(NetServer* server, uint32_t peer) {
    if (server->started) {
        serverLeaveGame(server, peer);
        return;
    }
    uint8_t slot = server->slotOfPeer[peer];
    server->slotOfPeer[peer] = SERVER_NO_SLOT;
    if (slot != SERVER_NO_SLOT) {
        server->lobby.slots[slot] = (NetSlot){.kind = NET_SLOT_OPEN};
        serverSendLobby(server);
    }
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
    if (server->started) {
        serverCheckPatience(server);
        serverCheckDelays(server);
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
    serverSendLobby(server);
    return true;
}

bool netServerSetMap(NetServer* server, const char* mapName, uint64_t mapHash, uint32_t slotCount) {
    if (server->started || server->resumeState != NULL || slotCount == 0 ||
        slotCount > NET_MAX_SLOTS) {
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
    serverSendLobby(server);
    return true;
}

bool netServerSetResumed(NetServer* server, const NetLobby* saved, uint8_t takenOver, uint32_t turn,
                         const uint8_t* state, uint32_t size) {
    if (server->started || saved->slotCount == 0 || saved->slotCount > NET_MAX_SLOTS || size == 0 ||
        size > NET_MAX_PAYLOAD) {
        return false;
    }
    uint8_t* copy = malloc(size);
    if (copy == NULL) {
        return false;
    }
    memcpy(copy, state, size);
    free(server->resumeState);
    server->resumeState = copy;
    server->resumeStateSize = size;
    server->resumeTurn = turn;
    server->lobby = *saved;
    for (uint32_t slot = 0; slot < saved->slotCount; slot++) {
        NetSlot* place = &server->lobby.slots[slot];
        server->slots[slot] = (ServerSlot){0};
        if (place->kind == NET_SLOT_HUMAN) {
            /* A human slot waits for the player of the name it was saved with. */
            snprintf(server->slots[slot].reservedName, sizeof server->slots[slot].reservedName,
                     "%s", place->name);
            *place = (NetSlot){.kind = NET_SLOT_OPEN};
        }
        /* A slot the computer took over stays the computer's until a newcomer joins. */
        server->slots[slot].replaced =
            place->kind == NET_SLOT_COMPUTER && (takenOver & (1U << slot)) != 0;
    }
    serverSendLobby(server);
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
    if (!netRelayCreate(&server->relay, &server->lobby, server->resumeTurn)) {
        return false;
    }
    server->started = true;
    server->seed = seed;
    *server->message = (NetMessage){.kind = NET_START,
                                    .lobby = server->lobby,
                                    .number = seed,
                                    .turn = server->resumeTurn,
                                    .payload = server->resumeState,
                                    .payloadSize = server->resumeStateSize};
    serverSendToPlayers(server, server->message);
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
        serverSendLobby(server);
    }
}

uint32_t netServerPlayerCount(const NetServer* server) {
    uint32_t count = 0;
    for (uint32_t peer = 0; peer < SERVER_PEER_CAPACITY; peer++) {
        count += server->slotOfPeer[peer] != SERVER_NO_SLOT;
    }
    return count;
}

uint32_t netServerDesyncCount(const NetServer* server) {
    return server->desyncCount;
}

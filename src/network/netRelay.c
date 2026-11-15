#include "network/netRelay.h"

#include <stdlib.h>
#include <string.h>

bool netRelayCreate(NetRelay* relay, const NetLobby* lobby, uint32_t firstTurn) {
    *relay = (NetRelay){.slotCount = lobby->slotCount, .nextTurn = firstTurn + NET_INPUT_DELAY};
    for (uint32_t slot = 0; slot < lobby->slotCount; slot++) {
        relay->waitsFor[slot] = lobby->slots[slot].kind == NET_SLOT_HUMAN;
    }
    relay->turns = calloc(NET_RELAY_WINDOW, sizeof(NetRelayTurn));
    return relay->turns != NULL;
}

void netRelayDestroy(NetRelay* relay) {
    free(relay->turns);
    *relay = (NetRelay){0};
}

/* Returns the gathering place of a turn inside the window, starting it when it is new. */
static NetRelayTurn* turnEntry(NetRelay* relay, uint32_t turn) {
    if (turn < relay->nextTurn || turn >= relay->nextTurn + NET_RELAY_WINDOW) {
        return NULL;
    }
    NetRelayTurn* entry = &relay->turns[turn % NET_RELAY_WINDOW];
    if (!entry->used || entry->turn != turn) {
        memset(entry->arrived, 0, sizeof entry->arrived);
        entry->used = true;
        entry->turn = turn;
        entry->commands.turn = turn;
        entry->commands.count = 0;
    }
    return entry;
}

/* Tells whether the relay waits for the slot's commands of the turn. */
static bool waitsAt(const NetRelay* relay, uint8_t slot, uint32_t turn) {
    return slot < relay->slotCount && relay->waitsFor[slot] && turn >= relay->waitsFrom[slot];
}

bool netRelayAccept(NetRelay* relay, uint8_t slot, const NetTurn* commands) {
    NetRelayTurn* entry =
        waitsAt(relay, slot, commands->turn) ? turnEntry(relay, commands->turn) : NULL;
    if (entry == NULL || entry->arrived[slot] || commands->count > NET_MAX_TURN_COMMANDS) {
        return false;
    }
    /*
     * Every player may send a turn's worth, so the parts of all players can
     * hold more than a turn. What does not fit is dropped and the part still
     * counts as arrived; refusing it would leave the turn waiting for good.
     */
    uint32_t room = NET_MAX_TURN_COMMANDS - entry->commands.count;
    uint32_t kept = commands->count < room ? commands->count : room;
    for (uint32_t number = 0; number < kept; number++) {
        NetCommand* command = &entry->commands.commands[entry->commands.count++];
        *command = commands->commands[number];
        command->player = slot;
    }
    entry->arrived[slot] = true;
    return true;
}

/* Orders commands by player and then by sequence, the order of application. */
static int compareCommands(const void* first, const void* second) {
    const NetCommand* a = first;
    const NetCommand* b = second;
    if (a->player != b->player) {
        return a->player < b->player ? -1 : 1;
    }
    return a->sequence < b->sequence ? -1 : (a->sequence > b->sequence ? 1 : 0);
}

bool netRelayTakeTurn(NetRelay* relay, NetTurn* turn) {
    NetRelayTurn* entry = turnEntry(relay, relay->nextTurn);
    for (uint32_t slot = 0; slot < relay->slotCount; slot++) {
        if (waitsAt(relay, (uint8_t)slot, relay->nextTurn) && !entry->arrived[slot]) {
            return false;
        }
    }
    *turn = entry->commands;
    qsort(turn->commands, turn->count, sizeof(NetCommand), compareCommands);
    entry->used = false;
    relay->nextTurn++;
    return true;
}

NetHashVerdict netRelayAcceptHash(NetRelay* relay, uint8_t slot, uint32_t turn, uint64_t hash) {
    if (slot >= relay->slotCount) {
        return NET_HASH_PENDING;
    }
    NetRelayHashes* entry = &relay->hashes[turn % NET_RELAY_WINDOW];
    if (!entry->used || entry->turn != turn) {
        *entry = (NetRelayHashes){.turn = turn, .used = true};
    }
    entry->reported[slot] = true;
    entry->hashes[slot] = hash;
    bool known = false;
    uint64_t first = 0;
    for (uint32_t other = 0; other < relay->slotCount; other++) {
        if (!relay->waitsFor[other]) {
            continue;
        }
        if (!entry->reported[other]) {
            return NET_HASH_PENDING;
        }
        if (known && entry->hashes[other] != first) {
            entry->used = false;
            return NET_HASH_DISAGREE;
        }
        known = true;
        first = entry->hashes[other];
    }
    entry->used = false;
    return NET_HASH_AGREE;
}

void netRelayReturnSlot(NetRelay* relay, uint8_t slot, uint32_t fromTurn) {
    if (slot < relay->slotCount) {
        relay->waitsFor[slot] = true;
        relay->waitsFrom[slot] = fromTurn;
    }
}

uint32_t netRelayFirstMissing(const NetRelay* relay, uint8_t slot) {
    for (uint32_t turn = relay->nextTurn; turn < relay->nextTurn + NET_RELAY_WINDOW; turn++) {
        const NetRelayTurn* entry = &relay->turns[turn % NET_RELAY_WINDOW];
        if (!entry->used || entry->turn != turn || slot >= relay->slotCount ||
            !entry->arrived[slot]) {
            return turn;
        }
    }
    return relay->nextTurn + NET_RELAY_WINDOW;
}

uint32_t netRelayRemoveSlot(NetRelay* relay, uint8_t slot) {
    if (slot < relay->slotCount) {
        relay->waitsFor[slot] = false;
    }
    return relay->nextTurn;
}

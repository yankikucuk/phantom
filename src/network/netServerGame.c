#include "network/netServerInternal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The relay during the game. It hands out whole turns, compares the
 * hashes, waits a while for a player whose connection was lost before a
 * computer opponent takes the slot, and lets a player join the running
 * game into such a slot: it asks a playing machine for the game as it
 * stands before the first tick of the next turn to hand out, sends that
 * and every turn since to the joiner, and, once the joiner has caught up,
 * hands the slot back from a turn every machine learns before it comes.
 * A game whose machines have disagreed cannot be joined at all.
 */

/* Hands out every turn that is complete, and keeps those a joiner will need. */
static void handOutTurns(NetServer* server) {
    while (netRelayTakeTurn(&server->relay, server->turn)) {
        NetMessage* message = server->message;
        message->kind = NET_TURN;
        message->commands = *server->turn;
        serverSendToPlayers(server, message);
        if (server->joinStage == JOIN_WAITING_STATE && server->turn->turn >= server->joinTurn) {
            ByteWriter encoded = {0};
            if (netEncode(message, &encoded)) {
                byteWriteNumber(&server->backlog, encoded.size, 4);
                byteWrite(&server->backlog, encoded.bytes, encoded.size);
            }
            byteWriterRelease(&encoded);
        }
    }
}

static void cancelJoin(NetServer* server) {
    server->joinStage = JOIN_NONE;
    byteWriterRelease(&server->backlog);
    server->backlog = (ByteWriter){0};
}

/* Picks the slot a joiner may take: one waited for under the joiner's name, or one the computer
 * plays. */
static int32_t slotForJoiner(const NetServer* server, const char* name) {
    int32_t replaced = -1;
    for (uint32_t slot = 0; slot < server->lobby.slotCount; slot++) {
        const ServerSlot* place = &server->slots[slot];
        bool sameName = strcmp(server->lobby.slots[slot].name, name) == 0;
        if (place->absent && sameName) {
            return (int32_t)slot;
        }
        if (place->replaced && (replaced < 0 || sameName)) {
            replaced = (int32_t)slot;
        }
    }
    return replaced;
}

/* Returns a playing machine to ask for the game, or SERVER_PEER_CAPACITY when there is none. */
static uint32_t sourceMachine(const NetServer* server) {
    for (uint32_t peer = 0; peer < SERVER_PEER_CAPACITY; peer++) {
        if (server->slotOfPeer[peer] != SERVER_NO_SLOT) {
            return peer;
        }
    }
    return SERVER_PEER_CAPACITY;
}

void serverWelcomeToGame(NetServer* server, uint32_t peer, const NetMessage* hello) {
    if (server->desyncCount > 0) {
        serverRefuse(server, peer, "the machines of this game disagreed, so it cannot be joined");
        return;
    }
    if (server->joinStage != JOIN_NONE) {
        serverRefuse(server, peer, "another player is joining; try again in a moment");
        return;
    }
    int32_t slot = slotForJoiner(server, hello->text);
    uint32_t source = sourceMachine(server);
    if (slot < 0 || source == SERVER_PEER_CAPACITY) {
        serverRefuse(server, peer, "the game has started and no slot is free");
        return;
    }
    server->joinStage = JOIN_WAITING_STATE;
    server->joinPeer = peer;
    server->joinSlot = (uint8_t)slot;
    server->joinTurn = server->relay.nextTurn;
    /* The joiner starts at the first delay, as every new machine does. */
    server->slots[slot].inputDelay = 0;
    server->slots[slot].shorterChecks = 0;
    server->slots[slot].roundTrip = 0;
    server->sourcePeer = source;
    snprintf(server->lobby.slots[slot].name, sizeof server->lobby.slots[slot].name, "%s",
             hello->text);
    *server->message = (NetMessage){.kind = NET_WELCOME, .slot = (uint8_t)slot};
    serverSend(server, peer, server->message);
    *server->message = (NetMessage){.kind = NET_STATE_REQUEST, .turn = server->joinTurn};
    serverSend(server, source, server->message);
}

/* Sends the joiner the game as it stood and every turn since, after which it plays along. */
static void forwardState(NetServer* server, const NetMessage* state) {
    NetMessage* start = server->message;
    *start = (NetMessage){.kind = NET_START,
                          .lobby = server->lobby,
                          .number = server->seed,
                          .turn = server->joinTurn,
                          .ready = true,
                          .payload = state->payload,
                          .payloadSize = state->payloadSize};
    start->lobby.slots[server->joinSlot].kind = NET_SLOT_HUMAN;
    serverSend(server, server->joinPeer, start);
    ByteReader backlog = byteReaderOf(server->backlog.bytes, server->backlog.size);
    while (byteReaderRemaining(&backlog) > 0) {
        uint64_t size = byteReadNumber(&backlog, 4);
        const uint8_t* bytes = backlog.broken ? NULL : byteRead(&backlog, (size_t)size);
        if (bytes == NULL) {
            break;
        }
        netTransportSend(server->transport, server->joinPeer, bytes, (size_t)size);
    }
    byteWriterRelease(&server->backlog);
    server->backlog = (ByteWriter){0};
    server->slotOfPeer[server->joinPeer] = server->joinSlot;
    server->joinStage = JOIN_CATCHING_UP;
}

/*
 * Hands the slot back to the joiner, who has caught up: from the first
 * turn the slot still owes commands for when its player was waited for,
 * or from the turn after the next one handed out when the computer played
 * it, so every machine learns of it before the turn comes.
 */
static void handBack(NetServer* server) {
    uint8_t slot = server->joinSlot;
    ServerSlot* place = &server->slots[slot];
    uint32_t turn =
        place->replaced ? server->relay.nextTurn + 1 : netRelayFirstMissing(&server->relay, slot);
    netRelayReturnSlot(&server->relay, slot, turn);
    place->absent = false;
    place->replaced = false;
    server->lobby.slots[slot].kind = NET_SLOT_HUMAN;
    server->joinStage = JOIN_NONE;
    *server->message = (NetMessage){.kind = NET_PLAYER_RETURNED, .slot = slot, .turn = turn};
    serverSendToPlayers(server, server->message);
    /* The lobby names the slot's new player, so a saved game resumes with them. */
    serverSendLobby(server);
    handOutTurns(server);
}

static void takeHash(NetServer* server, uint8_t slot, uint32_t turn, uint64_t hash) {
    if (netRelayAcceptHash(&server->relay, slot, turn, hash) == NET_HASH_DISAGREE) {
        server->desyncCount++;
        *server->message = (NetMessage){.kind = NET_DESYNC, .turn = turn};
        serverSendToPlayers(server, server->message);
    }
}

void serverAnswerInGame(NetServer* server, uint32_t peer, uint8_t slot, const NetMessage* message) {
    switch (message->kind) {
    case NET_TURN_COMMANDS:
        *server->turn = message->commands;
        if (netRelayAccept(&server->relay, slot, server->turn)) {
            handOutTurns(server);
        }
        break;
    case NET_TURN_HASH:
        takeHash(server, slot, message->turn, message->number);
        break;
    case NET_STATE:
        if (server->joinStage == JOIN_WAITING_STATE && peer == server->sourcePeer &&
            message->turn == server->joinTurn) {
            forwardState(server, message);
        }
        break;
    case NET_CAUGHT_UP:
        if (server->joinStage == JOIN_CATCHING_UP && peer == server->joinPeer) {
            handBack(server);
        }
        break;
    default:
        break;
    }
}

void serverLeaveGame(NetServer* server, uint32_t peer) {
    if (server->joinStage != JOIN_NONE && peer == server->joinPeer) {
        server->slotOfPeer[peer] = SERVER_NO_SLOT;
        cancelJoin(server);
        return;
    }
    uint8_t slot = server->slotOfPeer[peer];
    server->slotOfPeer[peer] = SERVER_NO_SLOT;
    if (server->joinStage == JOIN_WAITING_STATE && peer == server->sourcePeer) {
        serverRefuse(server, server->joinPeer, "the game could not be sent; try again");
        cancelJoin(server);
    }
    if (slot == SERVER_NO_SLOT) {
        return;
    }
    server->slots[slot].absent = true;
    server->slots[slot].absentSince = netTransportTime();
    *server->message =
        (NetMessage){.kind = NET_PLAYER_WAITING, .slot = slot, .number = server->patience / 1000};
    serverSendToPlayers(server, server->message);
    serverCheckPatience(server);
}

void serverCheckPatience(NetServer* server) {
    uint32_t now = netTransportTime();
    for (uint32_t slot = 0; slot < server->lobby.slotCount; slot++) {
        ServerSlot* place = &server->slots[slot];
        bool joining = server->joinStage != JOIN_NONE && server->joinSlot == slot;
        if (!place->absent || joining || now - place->absentSince < server->patience) {
            continue;
        }
        place->absent = false;
        place->replaced = true;
        /* A saved game resumes the slot with its computer opponent rather than waiting for a human.
         */
        NetSlot* lobbySlot = &server->lobby.slots[slot];
        lobbySlot->kind = NET_SLOT_COMPUTER;
        snprintf(lobbySlot->name, sizeof lobbySlot->name, "Computer");
        uint32_t turn = netRelayRemoveSlot(&server->relay, (uint8_t)slot);
        *server->message =
            (NetMessage){.kind = NET_PLAYER_REPLACED, .slot = (uint8_t)slot, .turn = turn};
        serverSendToPlayers(server, server->message);
        serverSendLobby(server);
        handOutTurns(server);
    }
}

bool netServerRequestSave(NetServer* server) {
    if (!server->started) {
        return false;
    }
    *server->message = (NetMessage){.kind = NET_SAVE_AT, .turn = server->relay.nextTurn};
    serverSendToPlayers(server, server->message);
    return true;
}

void netServerSetPatience(NetServer* server, uint32_t milliseconds) {
    server->patience = milliseconds;
}

void netServerSetTurnLength(NetServer* server, uint32_t milliseconds) {
    server->turnMilliseconds = milliseconds > 0 ? milliseconds : 1;
}

void serverForwardChat(NetServer* server, uint8_t slot, const NetMessage* chat) {
    NetMessage line = {.kind = NET_CHAT, .slot = slot};
    snprintf(line.text, sizeof line.text, "%s", chat->text);
    if (line.text[0] == '\0') {
        return;
    }
    *server->message = line;
    serverSendToPlayers(server, server->message);
}

/* The delays are checked this often, and a shorter delay waits for this many checks in a row. */
static const uint32_t DELAY_CHECK_MILLISECONDS = 1000;
enum {
    STEADY_CHECKS = 5,
};
/* The round trip is padded by this much, for the time the relay and the machines take. */
static const uint32_t DELAY_MARGIN_MILLISECONDS = 20;

/*
 * Returns the turns of delay that a round trip needs: the commands must
 * reach the relay and the whole turn come back before the turn is due, so
 * the round trip with a margin, in whole turns, and one turn to spare.
 */
static uint32_t delayFor(const NetServer* server, uint32_t roundTrip) {
    uint32_t turns = (roundTrip + DELAY_MARGIN_MILLISECONDS + server->turnMilliseconds - 1) /
                         server->turnMilliseconds +
                     1;
    if (turns < NET_MIN_INPUT_DELAY) {
        turns = NET_MIN_INPUT_DELAY;
    }
    return turns > NET_MAX_INPUT_DELAY ? NET_MAX_INPUT_DELAY : turns;
}

void serverTakePing(NetServer* server, uint8_t slot, uint32_t sentAt) {
    ServerSlot* place = &server->slots[slot];
    uint32_t sample = netTransportTime() - sentAt;
    /* A quarter of each new measurement joins the old, which rides out a single slow answer. */
    place->roundTrip = place->roundTrip == 0 ? sample : (3 * place->roundTrip + sample) / 4;
}

/* Raises a player's delay at once when the connection needs more, and lowers it when it is steady.
 */
static void checkDelayOf(NetServer* server, uint32_t peer, uint8_t slot) {
    ServerSlot* place = &server->slots[slot];
    *server->message = (NetMessage){.kind = NET_PING, .number = netTransportTime()};
    serverSend(server, peer, server->message);
    if (place->roundTrip == 0) {
        return;
    }
    uint32_t wanted = delayFor(server, place->roundTrip);
    uint32_t current = place->inputDelay != 0 ? place->inputDelay : NET_INPUT_DELAY;
    if (wanted < current) {
        place->shorterChecks++;
        if (place->shorterChecks < STEADY_CHECKS) {
            return;
        }
    }
    place->shorterChecks = 0;
    if (wanted == current) {
        place->inputDelay = current;
        return;
    }
    place->inputDelay = wanted;
    *server->message = (NetMessage){.kind = NET_INPUT_DELAY_SET, .number = wanted};
    serverSend(server, peer, server->message);
}

void serverCheckDelays(NetServer* server) {
    uint32_t now = netTransportTime();
    if (now - server->delayCheckedAt < DELAY_CHECK_MILLISECONDS) {
        return;
    }
    server->delayCheckedAt = now;
    for (uint32_t peer = 0; peer < SERVER_PEER_CAPACITY; peer++) {
        uint8_t slot = server->slotOfPeer[peer];
        if (slot != SERVER_NO_SLOT && !server->slots[slot].absent) {
            checkDelayOf(server, peer, slot);
        }
    }
}

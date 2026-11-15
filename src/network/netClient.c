#include "network/netClient.h"

#include "network/netTransport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The relay is the client's only peer. */
static const uint32_t RELAY = 0;

bool netClientCreate(NetClient* client, const char* host, uint16_t port, const char* name,
                     uint64_t definitionsHash) {
    memset(client, 0, sizeof *client);
    snprintf(client->name, sizeof client->name, "%s", name);
    client->definitionsHash = definitionsHash;
    client->message = calloc(1, sizeof *client->message);
    client->history = calloc(NET_CLIENT_HISTORY_TURNS, sizeof *client->history);
    if (client->message == NULL || client->history == NULL ||
        !netLockstepCreate(&client->lockstep)) {
        free(client->message);
        free(client->history);
        return false;
    }
    if (!netTransportStartup()) {
        netClientDestroy(client);
        return false;
    }
    client->transport = netTransportConnect(host, port);
    if (client->transport == NULL) {
        netTransportShutdown();
        free(client->message);
        free(client->history);
        netLockstepDestroy(&client->lockstep);
        client->message = NULL;
        client->history = NULL;
        return false;
    }
    client->state = NET_CLIENT_CONNECTING;
    return true;
}

void netClientDestroy(NetClient* client) {
    if (client->transport != NULL) {
        netTransportClose(client->transport);
        netTransportShutdown();
    }
    netLockstepDestroy(&client->lockstep);
    free(client->message);
    free(client->startState);
    for (uint32_t number = 0; client->history != NULL && number < NET_CLIENT_HISTORY_TURNS;
         number++) {
        byteWriterRelease(&client->history[number].encoded);
    }
    free(client->history);
    memset(client, 0, sizeof *client);
}

/* Keeps the start of the game: its turn, and the saved game it goes on from, if any. */
static void start(NetClient* client, const NetMessage* message) {
    client->lobby = message->lobby;
    client->seed = message->number;
    client->startTurn = message->turn;
    client->joined = message->ready;
    free(client->startState);
    client->startState = NULL;
    client->startStateSize = 0;
    if (message->payloadSize > 0) {
        client->startState = malloc(message->payloadSize);
        if (client->startState == NULL) {
            client->state = NET_CLIENT_LOST;
            return;
        }
        memcpy(client->startState, message->payload, message->payloadSize);
        client->startStateSize = message->payloadSize;
    }
    netLockstepStartAt(&client->lockstep, message->turn, message->ready);
    client->state = NET_CLIENT_PLAYING;
}

static void sendMessage(NetClient* client, const NetMessage* message) {
    ByteWriter writer = {0};
    if (netEncode(message, &writer)) {
        netTransportSend(client->transport, RELAY, writer.bytes, writer.size);
    }
    byteWriterRelease(&writer);
}

static void sayHello(NetClient* client) {
    NetMessage* message = client->message;
    memset(message, 0, sizeof *message);
    message->kind = NET_HELLO;
    message->version = NET_PROTOCOL_VERSION;
    snprintf(message->text, sizeof message->text, "%s", client->name);
    snprintf(message->engineVersion, sizeof message->engineVersion, "%s", netEngineVersion());
    message->number = client->definitionsHash;
    sendMessage(client, message);
}

static void answer(NetClient* client, const uint8_t* bytes, size_t size) {
    NetMessage* message = client->message;
    if (!netDecode(bytes, size, message)) {
        return;
    }
    switch (message->kind) {
    case NET_WELCOME:
        client->slot = message->slot;
        client->state = NET_CLIENT_LOBBY;
        break;
    case NET_REFUSE:
        snprintf(client->reason, sizeof client->reason, "%s", message->text);
        client->state = NET_CLIENT_REFUSED;
        break;
    case NET_LOBBY:
        client->lobby = message->lobby;
        break;
    case NET_START:
        start(client, message);
        break;
    case NET_SAVE_AT:
        client->saveRequested = true;
        client->saveTurn = message->turn;
        break;
    case NET_STATE_REQUEST:
        client->stateRequested = true;
        client->stateTurn = message->turn;
        break;
    case NET_PLAYER_RETURNED:
        if (client->returnCount < NET_CLIENT_MAX_REPLACEMENTS) {
            client->returns[client->returnCount++] = (NetReplacement){message->slot, message->turn};
        }
        client->waiting = false;
        break;
    case NET_PLAYER_WAITING:
        client->waiting = message->number > 0;
        client->waitingSlot = message->slot;
        client->waitingSeconds = (uint32_t)message->number;
        break;
    case NET_TURN:
        netLockstepDeliver(&client->lockstep, &message->commands);
        break;
    case NET_DESYNC:
        if (!client->desynced) {
            client->desynced = true;
            client->desyncTurn = message->turn;
        }
        break;
    case NET_INPUT_DELAY_SET:
        netLockstepSetDelay(&client->lockstep, (uint32_t)message->number);
        break;
    case NET_PING:
        /* The relay's clock goes straight back, so it measures the way there and back. */
        sendMessage(client, message);
        break;
    case NET_CHAT: {
        NetChatLine* line = &client->chat[client->chatCount % NET_CLIENT_CHAT_LINES];
        line->slot = message->slot;
        snprintf(line->text, sizeof line->text, "%s", message->text);
        client->chatCount++;
        break;
    }
    case NET_PLAYER_REPLACED:
        if (client->replacementCount < NET_CLIENT_MAX_REPLACEMENTS) {
            client->replacements[client->replacementCount++] =
                (NetReplacement){message->slot, message->turn};
        }
        client->waiting = false;
        break;
    default:
        break;
    }
}

void netClientUpdate(NetClient* client) {
    NetEvent event;
    while (client->transport != NULL && netTransportPoll(client->transport, &event)) {
        if (event.kind == NET_EVENT_CONNECTED) {
            sayHello(client);
        } else if (event.kind == NET_EVENT_DISCONNECTED) {
            if (client->state != NET_CLIENT_REFUSED) {
                client->state = NET_CLIENT_LOST;
            }
        } else {
            answer(client, event.bytes, event.size);
        }
    }
    if (client->transport != NULL) {
        netTransportFlush(client->transport);
    }
}

void netClientSetReady(NetClient* client, bool ready, uint64_t mapHash) {
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_READY;
    client->message->ready = ready;
    client->message->number = mapHash;
    sendMessage(client, client->message);
}

void netClientChooseSlot(NetClient* client, uint8_t slot) {
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_CHOOSE_SLOT;
    client->message->slot = slot;
    sendMessage(client, client->message);
}

void netClientSendCommands(NetClient* client, uint32_t tick) {
    NetMessage* message = client->message;
    uint32_t firstEmpty = 0;
    uint32_t lastEmpty = 0;
    if (!netLockstepTakeOutgoing(&client->lockstep, tick, &message->commands, &firstEmpty,
                                 &lastEmpty)) {
        return;
    }
    /* The turns that a grown delay skipped go out first, empty, then the turn with the commands. */
    NetTurn commands = message->commands;
    for (uint32_t turn = firstEmpty; turn <= lastEmpty && firstEmpty <= lastEmpty; turn++) {
        netClientSendEmptyTurn(client, turn);
    }
    memset(message, 0, sizeof *message);
    message->kind = NET_TURN_COMMANDS;
    message->commands = commands;
    sendMessage(client, message);
}

void netClientSendState(NetClient* client, uint32_t turn, const uint8_t* bytes, uint32_t size) {
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_STATE;
    client->message->turn = turn;
    client->message->payload = bytes;
    client->message->payloadSize = size;
    sendMessage(client, client->message);
    client->stateRequested = false;
}

void netClientSendEmptyTurn(NetClient* client, uint32_t turn) {
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_TURN_COMMANDS;
    client->message->commands.turn = turn;
    sendMessage(client, client->message);
}

void netClientSendCaughtUp(NetClient* client, uint32_t turn) {
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_CAUGHT_UP;
    client->message->turn = turn;
    sendMessage(client, client->message);
    client->caughtUpSent = true;
}

void netClientSendChat(NetClient* client, const char* text) {
    if (text == NULL || text[0] == '\0') {
        return;
    }
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_CHAT;
    snprintf(client->message->text, sizeof client->message->text, "%s", text);
    sendMessage(client, client->message);
}

const NetChatLine* netClientChatLine(const NetClient* client, uint32_t number) {
    if (number >= client->chatCount || client->chatCount - number > NET_CLIENT_CHAT_LINES) {
        return NULL;
    }
    return &client->chat[number % NET_CLIENT_CHAT_LINES];
}

void netClientRecordTurn(NetClient* client, const NetTurn* turn) {
    NetTurnRecord* record = &client->history[turn->turn % NET_CLIENT_HISTORY_TURNS];
    NetMessage* message = client->message;
    memset(message, 0, sizeof *message);
    message->kind = NET_TURN;
    message->commands = *turn;
    /* The record's buffer is reused, so a long game remembers its last turns without growing. */
    record->encoded.size = 0;
    record->encoded.failed = false;
    record->turn = turn->turn;
    record->hashed = false;
    record->hash = 0;
    (void)netEncode(message, &record->encoded);
}

bool netClientRecordedTurn(const NetClient* client, uint32_t number, NetTurn* turn,
                           uint64_t* hash) {
    const NetTurnRecord* record = &client->history[number % NET_CLIENT_HISTORY_TURNS];
    if (record->turn != number || record->encoded.size == 0 || record->encoded.failed ||
        !netDecode(record->encoded.bytes, record->encoded.size, client->message)) {
        return false;
    }
    *turn = client->message->commands;
    *hash = record->hashed ? record->hash : 0;
    return true;
}

void netClientSendHash(NetClient* client, uint32_t turn, uint64_t hash) {
    NetTurnRecord* record = &client->history[turn % NET_CLIENT_HISTORY_TURNS];
    if (record->turn == turn) {
        record->hashed = true;
        record->hash = hash;
    }
    memset(client->message, 0, sizeof *client->message);
    client->message->kind = NET_TURN_HASH;
    client->message->turn = turn;
    client->message->number = hash;
    sendMessage(client, client->message);
}

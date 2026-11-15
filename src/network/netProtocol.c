#include "network/netProtocol.h"

#include "network/buildStamp.h"

#include <string.h>

const char* netEngineVersion(void) {
    return PHANTOM_VERSION " (" PHANTOM_BUILD ")";
}

uint32_t netFirstTickOf(uint32_t turn) {
    return turn * NET_TURN_TICKS + 1;
}

uint32_t netTurnOf(uint32_t tick) {
    return tick == 0 ? 0 : (tick - 1) / NET_TURN_TICKS;
}

static void writeLobby(const NetLobby* lobby, ByteWriter* writer) {
    byteWriteText(writer, lobby->mapName);
    byteWriteNumber(writer, lobby->mapHash, 8);
    byteWriteNumber(writer, lobby->fogOfWar, 1);
    byteWriteNumber(writer, lobby->slotCount, 1);
    for (uint32_t number = 0; number < lobby->slotCount; number++) {
        const NetSlot* slot = &lobby->slots[number];
        byteWriteNumber(writer, slot->kind, 1);
        byteWriteNumber(writer, slot->ready, 1);
        byteWriteNumber(writer, slot->difficulty, 1);
        byteWriteText(writer, slot->name);
        byteWriteText(writer, slot->script);
    }
}

static bool readLobby(ByteReader* reader, NetLobby* lobby) {
    byteReadText(reader, lobby->mapName, sizeof lobby->mapName);
    lobby->mapHash = byteReadNumber(reader, 8);
    lobby->fogOfWar = byteReadNumber(reader, 1) != 0;
    uint64_t count = byteReadNumber(reader, 1);
    if (reader->broken || count > NET_MAX_SLOTS) {
        return false;
    }
    lobby->slotCount = (uint32_t)count;
    for (uint32_t number = 0; number < lobby->slotCount; number++) {
        NetSlot* slot = &lobby->slots[number];
        uint64_t kind = byteReadNumber(reader, 1);
        slot->ready = byteReadNumber(reader, 1) != 0;
        slot->difficulty = (uint8_t)byteReadNumber(reader, 1);
        byteReadText(reader, slot->name, sizeof slot->name);
        byteReadText(reader, slot->script, sizeof slot->script);
        if (kind > NET_SLOT_CLOSED) {
            return false;
        }
        slot->kind = (uint8_t)kind;
    }
    return !reader->broken;
}

static void writePayload(const NetMessage* message, ByteWriter* writer) {
    byteWriteNumber(writer, message->payloadSize, 4);
    if (message->payloadSize > 0) {
        byteWrite(writer, message->payload, message->payloadSize);
    }
}

static bool readPayload(ByteReader* reader, NetMessage* message) {
    uint64_t size = byteReadNumber(reader, 4);
    if (reader->broken || size > NET_MAX_PAYLOAD) {
        return false;
    }
    message->payloadSize = (uint32_t)size;
    message->payload = size > 0 ? byteRead(reader, (size_t)size) : NULL;
    return size == 0 || message->payload != NULL;
}

static void writeTurn(const NetTurn* turn, ByteWriter* writer) {
    byteWriteNumber(writer, turn->turn, 4);
    byteWriteNumber(writer, turn->count, 2);
    for (uint32_t number = 0; number < turn->count; number++) {
        const NetCommand* command = &turn->commands[number];
        byteWriteNumber(writer, command->player, 1);
        byteWriteNumber(writer, command->sequence, 4);
        byteWriteNumber(writer, command->size, 2);
        byteWrite(writer, command->bytes, command->size);
    }
}

static bool readTurn(ByteReader* reader, NetTurn* turn) {
    turn->turn = (uint32_t)byteReadNumber(reader, 4);
    uint64_t count = byteReadNumber(reader, 2);
    if (reader->broken || count > NET_MAX_TURN_COMMANDS) {
        return false;
    }
    turn->count = (uint32_t)count;
    for (uint32_t number = 0; number < turn->count; number++) {
        NetCommand* command = &turn->commands[number];
        command->player = (uint8_t)byteReadNumber(reader, 1);
        command->sequence = (uint32_t)byteReadNumber(reader, 4);
        uint64_t size = byteReadNumber(reader, 2);
        if (reader->broken || size > NET_COMMAND_CAPACITY) {
            return false;
        }
        const uint8_t* bytes = byteRead(reader, (size_t)size);
        if (bytes == NULL) {
            return false;
        }
        command->size = (uint16_t)size;
        memcpy(command->bytes, bytes, (size_t)size);
    }
    return true;
}

bool netEncode(const NetMessage* message, ByteWriter* writer) {
    byteWriteNumber(writer, message->kind, 1);
    switch (message->kind) {
    case NET_HELLO:
        byteWriteNumber(writer, message->version, 4);
        byteWriteText(writer, message->text);
        byteWriteText(writer, message->engineVersion);
        byteWriteNumber(writer, message->number, 8);
        break;
    case NET_WELCOME:
        byteWriteNumber(writer, message->slot, 1);
        break;
    case NET_REFUSE:
        byteWriteText(writer, message->text);
        break;
    case NET_LOBBY:
        writeLobby(&message->lobby, writer);
        break;
    case NET_READY:
        byteWriteNumber(writer, message->ready, 1);
        byteWriteNumber(writer, message->number, 8);
        break;
    case NET_START:
        writeLobby(&message->lobby, writer);
        byteWriteNumber(writer, message->number, 8);
        byteWriteNumber(writer, message->turn, 4);
        byteWriteNumber(writer, message->ready, 1);
        writePayload(message, writer);
        break;
    case NET_SAVE_AT:
    case NET_STATE_REQUEST:
    case NET_CAUGHT_UP:
        byteWriteNumber(writer, message->turn, 4);
        break;
    case NET_STATE:
        byteWriteNumber(writer, message->turn, 4);
        writePayload(message, writer);
        break;
    case NET_PLAYER_RETURNED:
        byteWriteNumber(writer, message->slot, 1);
        byteWriteNumber(writer, message->turn, 4);
        break;
    case NET_PLAYER_WAITING:
        byteWriteNumber(writer, message->slot, 1);
        byteWriteNumber(writer, message->number, 4);
        break;
    case NET_CHOOSE_SLOT:
        byteWriteNumber(writer, message->slot, 1);
        break;
    case NET_TURN_COMMANDS:
    case NET_TURN:
        writeTurn(&message->commands, writer);
        break;
    case NET_TURN_HASH:
        byteWriteNumber(writer, message->turn, 4);
        byteWriteNumber(writer, message->number, 8);
        break;
    case NET_DESYNC:
        byteWriteNumber(writer, message->turn, 4);
        break;
    case NET_PLAYER_REPLACED:
        byteWriteNumber(writer, message->slot, 1);
        byteWriteNumber(writer, message->turn, 4);
        break;
    case NET_INPUT_DELAY_SET:
        byteWriteNumber(writer, message->number, 1);
        break;
    case NET_PING:
        byteWriteNumber(writer, message->number, 4);
        break;
    case NET_CHAT:
        byteWriteNumber(writer, message->slot, 1);
        byteWriteText(writer, message->text);
        break;
    default:
        writer->failed = true;
        break;
    }
    return !writer->failed;
}

/*
 * Reads the number of a slot. The machines index their arrays of players
 * with it, so a number beyond the lobby's slots breaks the message.
 */
static uint8_t readSlot(ByteReader* reader) {
    uint64_t slot = byteReadNumber(reader, 1);
    if (slot >= NET_MAX_SLOTS) {
        reader->broken = true;
        return 0;
    }
    return (uint8_t)slot;
}

/* Reads the body of a message whose kind is known. */
static bool readBody(ByteReader* reader, NetMessage* message) {
    switch (message->kind) {
    case NET_HELLO:
        message->version = (uint32_t)byteReadNumber(reader, 4);
        byteReadText(reader, message->text, sizeof message->text);
        if (message->version == NET_PROTOCOL_VERSION) {
            byteReadText(reader, message->engineVersion, sizeof message->engineVersion);
            message->number = byteReadNumber(reader, 8);
        } else {
            /*
             * Another version may write anything after the name, so the rest
             * is passed over; the version check then refuses the client plainly.
             */
            (void)byteRead(reader, byteReaderRemaining(reader));
        }
        return true;
    case NET_WELCOME:
    case NET_CHOOSE_SLOT:
        message->slot = readSlot(reader);
        return true;
    case NET_REFUSE:
        byteReadText(reader, message->text, sizeof message->text);
        return true;
    case NET_LOBBY:
        return readLobby(reader, &message->lobby);
    case NET_READY:
        message->ready = byteReadNumber(reader, 1) != 0;
        message->number = byteReadNumber(reader, 8);
        return true;
    case NET_START:
        if (!readLobby(reader, &message->lobby)) {
            return false;
        }
        message->number = byteReadNumber(reader, 8);
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        message->ready = byteReadNumber(reader, 1) != 0;
        return readPayload(reader, message);
    case NET_SAVE_AT:
    case NET_STATE_REQUEST:
    case NET_CAUGHT_UP:
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        return true;
    case NET_STATE:
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        return readPayload(reader, message);
    case NET_PLAYER_RETURNED:
        message->slot = readSlot(reader);
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        return true;
    case NET_PLAYER_WAITING:
        message->slot = readSlot(reader);
        message->number = byteReadNumber(reader, 4);
        return true;
    case NET_TURN_COMMANDS:
    case NET_TURN:
        return readTurn(reader, &message->commands);
    case NET_TURN_HASH:
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        message->number = byteReadNumber(reader, 8);
        return true;
    case NET_DESYNC:
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        return true;
    case NET_PLAYER_REPLACED:
        message->slot = readSlot(reader);
        message->turn = (uint32_t)byteReadNumber(reader, 4);
        return true;
    case NET_PING:
        message->number = byteReadNumber(reader, 4);
        return true;
    case NET_INPUT_DELAY_SET:
        message->number = byteReadNumber(reader, 1);
        return message->number >= NET_MIN_INPUT_DELAY && message->number <= NET_MAX_INPUT_DELAY;
    case NET_CHAT:
        message->slot = readSlot(reader);
        byteReadText(reader, message->text, sizeof message->text);
        return true;
    default:
        return false;
    }
}

bool netDecode(const uint8_t* bytes, size_t size, NetMessage* message) {
    ByteReader reader = byteReaderOf(bytes, size);
    memset(message, 0, sizeof *message);
    message->kind = (uint8_t)byteReadNumber(&reader, 1);
    return !reader.broken && readBody(&reader, message) && !reader.broken &&
           byteReaderRemaining(&reader) == 0;
}

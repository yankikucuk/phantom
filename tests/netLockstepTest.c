/*
 * Tests the messages and the lockstep of multiplayer games without a
 * network. Every kind of message must survive encoding, and a message cut
 * short or carrying too many commands must be refused. Two clients and a
 * relay then pass turns by hand: no tick may run before its turn has
 * come, a player's commands must take effect NET_INPUT_DELAY turns later
 * marked as that player's own, the relay must wait for every human slot,
 * hashes must agree or be reported as disagreeing, and a slot whose player
 * left must no longer hold the game up. A start may carry a saved game; a
 * resumed game starts at its turn, a joined player waits for the slot to
 * be handed over, and a returning slot is waited for from its turn on.
 */

#include "network/netLockstep.h"
#include "check.h"
#include "network/netRelay.h"

#include <stdlib.h>
#include <string.h>

static NetMessage* newMessage(uint8_t kind) {
    NetMessage* message = calloc(1, sizeof *message);
    CHECK(message != NULL);
    message->kind = kind;
    return message;
}

/* Encodes and decodes a message and returns the copy, which the caller frees. */
static NetMessage* roundTrip(const NetMessage* message) {
    ByteWriter writer = {0};
    CHECK(netEncode(message, &writer));
    NetMessage* copy = newMessage(0);
    CHECK(netDecode(writer.bytes, writer.size, copy));
    /* A message cut short by a byte is refused. */
    if (writer.size > 1) {
        NetMessage* cut = newMessage(0);
        CHECK(!netDecode(writer.bytes, writer.size - 1, cut));
        free(cut);
    }
    byteWriterRelease(&writer);
    return copy;
}

static NetLobby twoPlayerLobby(void) {
    NetLobby lobby = {.mapName = "crossing", .slotCount = 3};
    lobby.slots[0] = (NetSlot){.kind = NET_SLOT_HUMAN, .ready = true, .name = "Yanki"};
    lobby.slots[1] = (NetSlot){.kind = NET_SLOT_HUMAN, .name = "Friend"};
    lobby.slots[2] = (NetSlot){.kind = NET_SLOT_COMPUTER, .difficulty = 2, .script = "standard"};
    return lobby;
}

/*
 * The greeting of a client of another protocol version must still be read,
 * so the relay can refuse it with a reason instead of leaving it waiting.
 * Older clients wrote the engine's version and the definitions hash after
 * the name as this one does, and a newer one may write more.
 */
static void testHelloOfOtherVersions(const NetMessage* hello) {
    NetMessage* other = newMessage(NET_HELLO);
    *other = *hello;
    strcpy(other->engineVersion, "0.1.0 (older)");
    other->number = 99;
    for (uint32_t version = NET_PROTOCOL_VERSION - 1; version <= NET_PROTOCOL_VERSION + 1;
         version += 2) {
        other->version = version;
        ByteWriter writer = {0};
        CHECK(netEncode(other, &writer));
        if (version > NET_PROTOCOL_VERSION) {
            byteWriteNumber(&writer, 0xABCDEF, 4);
        }
        NetMessage* read = newMessage(0);
        CHECK(netDecode(writer.bytes, writer.size, read));
        CHECK(read->kind == NET_HELLO && read->version == version &&
              strcmp(read->text, hello->text) == 0);
        free(read);
        byteWriterRelease(&writer);
    }
    free(other);
}

/* The messages of the tenth milestone: chat, the relay's clock and the input delay it sets. */
static void testChatPingAndDelay(void) {
    NetMessage* chat = newMessage(NET_CHAT);
    chat->slot = 3;
    strcpy(chat->text, "gg");
    NetMessage* copy = roundTrip(chat);
    CHECK(copy->slot == 3 && strcmp(copy->text, "gg") == 0);
    free(copy);
    NetMessage* ping = newMessage(NET_PING);
    ping->number = 0xFEDCBA98;
    copy = roundTrip(ping);
    CHECK(copy->number == 0xFEDCBA98);
    free(copy);
    NetMessage* delay = newMessage(NET_INPUT_DELAY_SET);
    delay->number = NET_MAX_INPUT_DELAY;
    copy = roundTrip(delay);
    CHECK(copy->number == NET_MAX_INPUT_DELAY);
    free(copy);
    /* A delay outside the relay's limits is refused. */
    uint8_t tooLong[] = {NET_INPUT_DELAY_SET, NET_MAX_INPUT_DELAY + 1};
    uint8_t none[] = {NET_INPUT_DELAY_SET, 0};
    CHECK(!netDecode(tooLong, sizeof tooLong, delay) && !netDecode(none, sizeof none, delay));
    free(chat);
    free(ping);
    free(delay);
}

/*
 * A message that names a slot names one of the lobby's, which the machines
 * use to index their arrays of players, so a slot beyond them is refused.
 */
static void testSlotsInRange(void) {
    uint8_t kinds[] = {NET_WELCOME,        NET_CHOOSE_SLOT,     NET_PLAYER_RETURNED,
                       NET_PLAYER_WAITING, NET_PLAYER_REPLACED, NET_CHAT};
    for (size_t index = 0; index < sizeof kinds; index++) {
        NetMessage* message = newMessage(kinds[index]);
        strcpy(message->text, "hi");
        message->slot = NET_MAX_SLOTS - 1;
        NetMessage* copy = roundTrip(message);
        CHECK(copy->slot == NET_MAX_SLOTS - 1);
        free(copy);
        message->slot = NET_MAX_SLOTS;
        ByteWriter writer = {0};
        CHECK(netEncode(message, &writer));
        CHECK(!netDecode(writer.bytes, writer.size, message));
        byteWriterRelease(&writer);
        free(message);
    }
}

static void testMessages(void) {
    NetMessage* hello = newMessage(NET_HELLO);
    hello->version = NET_PROTOCOL_VERSION;
    strcpy(hello->text, "Yankı");
    NetMessage* copy = roundTrip(hello);
    CHECK(copy->kind == NET_HELLO && copy->version == NET_PROTOCOL_VERSION &&
          strcmp(copy->text, "Yankı") == 0);
    free(copy);
    testHelloOfOtherVersions(hello);

    NetMessage* start = newMessage(NET_START);
    start->lobby = twoPlayerLobby();
    start->number = 0x123456789ABCDEFULL;
    copy = roundTrip(start);
    CHECK(copy->number == start->number && copy->lobby.slotCount == 3);
    CHECK(strcmp(copy->lobby.mapName, "crossing") == 0 && copy->lobby.slots[0].ready);
    CHECK(copy->lobby.slots[2].kind == NET_SLOT_COMPUTER && copy->lobby.slots[2].difficulty == 2 &&
          strcmp(copy->lobby.slots[2].script, "standard") == 0);
    free(copy);

    NetMessage* turn = newMessage(NET_TURN);
    turn->commands.turn = 9;
    turn->commands.count = 2;
    /* The network carries a command's bytes without reading them. */
    turn->commands.commands[0] =
        (NetCommand){.player = 1, .sequence = 4, .size = 3, .bytes = {7, 8, 9}};
    turn->commands.commands[1] = (NetCommand){.sequence = 2};
    copy = roundTrip(turn);
    CHECK(copy->commands.turn == 9 && copy->commands.count == 2);
    const NetCommand* carried = &copy->commands.commands[0];
    CHECK(carried->player == 1 && carried->sequence == 4 && carried->size == 3);
    CHECK(carried->bytes[0] == 7 && carried->bytes[1] == 8 && carried->bytes[2] == 9);
    CHECK(copy->commands.commands[1].sequence == 2 && copy->commands.commands[1].size == 0);
    free(copy);

    uint8_t kinds[] = {NET_WELCOME,   NET_REFUSE, NET_LOBBY,          NET_READY,
                       NET_TURN_HASH, NET_DESYNC, NET_PLAYER_REPLACED};
    for (size_t index = 0; index < sizeof kinds; index++) {
        NetMessage* message = newMessage(kinds[index]);
        message->slot = 2;
        message->ready = true;
        message->turn = 77;
        message->number = 42;
        message->lobby = twoPlayerLobby();
        strcpy(message->text, "full");
        copy = roundTrip(message);
        CHECK(copy->kind == kinds[index]);
        free(copy);
        free(message);
    }

    /* An unknown kind and a turn with too many commands are refused. */
    uint8_t unknown[] = {200};
    NetMessage* refused = newMessage(0);
    CHECK(!netDecode(unknown, sizeof unknown, refused));
    uint8_t tooMany[] = {NET_TURN, 1, 0, 0, 0, 0xFF, 0x7F};
    CHECK(!netDecode(tooMany, sizeof tooMany, refused));
    /* So is a command larger than the network carries. */
    uint8_t tooLarge[] = {NET_TURN, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0xFF, 0xFF};
    CHECK(!netDecode(tooLarge, sizeof tooLarge, refused));
    free(refused);
    free(hello);
    free(start);
    free(turn);
}

/* Takes the outgoing turn of the tick, leaving out the empty turns that a grown delay skips. */
static bool takeOutgoing(NetLockstep* client, uint32_t tick, NetTurn* outgoing) {
    uint32_t firstEmpty = 0;
    uint32_t lastEmpty = 0;
    return netLockstepTakeOutgoing(client, tick, outgoing, &firstEmpty, &lastEmpty);
}

/* Moves one turn's commands from a client through the relay, as the network would. */
static void sendTurn(NetLockstep* client, NetRelay* relay, uint8_t slot, uint32_t tick) {
    static NetTurn outgoing;
    if (takeOutgoing(client, tick, &outgoing)) {
        CHECK(netRelayAccept(relay, slot, &outgoing));
    }
}

static void testLockstep(void) {
    NetLobby lobby = twoPlayerLobby();
    NetRelay relay;
    CHECK(netRelayCreate(&relay, &lobby, 0));
    NetLockstep first;
    NetLockstep second;
    CHECK(netLockstepCreate(&first) && netLockstepCreate(&second));

    /* The first turns need nothing from the relay. */
    for (uint32_t tick = 1; tick <= NET_INPUT_DELAY * NET_TURN_TICKS; tick++) {
        CHECK(netLockstepMayRun(&first, tick) && netLockstepTurnStartingAt(&first, tick) == NULL);
    }
    uint32_t firstWaitingTick = netFirstTickOf(NET_INPUT_DELAY);
    CHECK(!netLockstepMayRun(&first, firstWaitingTick));

    /* The first client orders something during turn 0; it pretends to be player 2. */
    NetCommand order = {.player = 2, .sequence = 1, .size = 1, .bytes = {42}};
    CHECK(netLockstepQueue(&first, &order));
    sendTurn(&first, &relay, 0, 1);
    static NetTurn handedOut;
    CHECK(!netRelayTakeTurn(&relay, &handedOut));
    /* A repeat of the same turn is refused. */
    static NetTurn again;
    again.turn = NET_INPUT_DELAY;
    CHECK(!netRelayAccept(&relay, 0, &again));
    sendTurn(&second, &relay, 1, 1);
    CHECK(!takeOutgoing(&second, 1, &again) && !takeOutgoing(&second, 2, &again));
    CHECK(netRelayTakeTurn(&relay, &handedOut));
    CHECK(handedOut.turn == NET_INPUT_DELAY && handedOut.count == 1);
    CHECK(handedOut.commands[0].player == 0 && handedOut.commands[0].bytes[0] == 42);

    CHECK(netLockstepDeliver(&first, &handedOut) && !netLockstepDeliver(&first, &handedOut));
    CHECK(netLockstepMayRun(&first, firstWaitingTick));
    const NetTurn* started = netLockstepTurnStartingAt(&first, firstWaitingTick);
    CHECK(started != NULL && started->count == 1);
    CHECK(netLockstepMayRun(&first, firstWaitingTick + 1) &&
          netLockstepMayRun(&first, firstWaitingTick + 2));
    CHECK(!netLockstepMayRun(&first, firstWaitingTick + 3));

    /* Hashes agree, then disagree. */
    CHECK(netRelayAcceptHash(&relay, 0, 2, 111) == NET_HASH_PENDING);
    CHECK(netRelayAcceptHash(&relay, 1, 2, 111) == NET_HASH_AGREE);
    CHECK(netRelayAcceptHash(&relay, 0, 3, 111) == NET_HASH_PENDING);
    CHECK(netRelayAcceptHash(&relay, 1, 3, 222) == NET_HASH_DISAGREE);

    /* Once the second player leaves, only the first is waited for. */
    sendTurn(&first, &relay, 0, 4);
    CHECK(!netRelayTakeTurn(&relay, &handedOut));
    CHECK(netRelayRemoveSlot(&relay, 1) == NET_INPUT_DELAY + 1);
    CHECK(netRelayTakeTurn(&relay, &handedOut) && handedOut.turn == NET_INPUT_DELAY + 1);
    CHECK(netRelayAcceptHash(&relay, 0, 4, 5) == NET_HASH_AGREE);

    netLockstepDestroy(&first);
    netLockstepDestroy(&second);
    netRelayDestroy(&relay);
}

static void testPayloadAndResuming(void) {
    static const uint8_t saved[] = {'P', 'H', 'S', 1, 2, 3, 4};
    NetMessage* start = newMessage(NET_START);
    start->lobby = twoPlayerLobby();
    start->turn = 40;
    start->payload = saved;
    start->payloadSize = sizeof saved;
    NetMessage* copy = roundTrip(start);
    CHECK(copy->turn == 40 && copy->payloadSize == sizeof saved);
    free(copy);
    free(start);

    /* A game resumed at turn 40 needs nothing for its first turns, then the relay's. */
    NetLockstep resumed;
    CHECK(netLockstepCreate(&resumed));
    netLockstepStartAt(&resumed, 40, false);
    CHECK(netLockstepMayRun(&resumed, netFirstTickOf(40)) &&
          netLockstepMayRun(&resumed, netFirstTickOf(40 + NET_INPUT_DELAY) - 1));
    CHECK(!netLockstepMayRun(&resumed, netFirstTickOf(40 + NET_INPUT_DELAY)));
    static NetTurn outgoing;
    CHECK(takeOutgoing(&resumed, netFirstTickOf(40), &outgoing) &&
          outgoing.turn == 40 + NET_INPUT_DELAY);
    netLockstepDestroy(&resumed);

    /* A player joined at turn 50 needs the relay's turns from 50 and sends nothing yet. */
    NetLockstep joined;
    CHECK(netLockstepCreate(&joined));
    netLockstepStartAt(&joined, 50, true);
    CHECK(!netLockstepMayRun(&joined, netFirstTickOf(50)));
    CHECK(!takeOutgoing(&joined, netFirstTickOf(50), &outgoing));
    /* Handed over from turn 60 while the next tick is the middle of turn 57. */
    uint32_t first = 0;
    uint32_t last = 0;
    netLockstepTakeOver(&joined, 60, netFirstTickOf(57) + 1, &first, &last);
    CHECK(first == 60 && last == 57 + NET_INPUT_DELAY);
    CHECK(takeOutgoing(&joined, netFirstTickOf(58), &outgoing) &&
          outgoing.turn == 58 + NET_INPUT_DELAY);
    netLockstepDestroy(&joined);

    /* A relay of a resumed game hands out from its turn on; a returned slot is waited for. */
    NetLobby lobby = twoPlayerLobby();
    NetRelay relay;
    CHECK(netRelayCreate(&relay, &lobby, 40));
    CHECK(relay.nextTurn == 40 + NET_INPUT_DELAY);
    netRelayRemoveSlot(&relay, 1);
    static NetTurn part;
    part.turn = relay.nextTurn;
    CHECK(netRelayAccept(&relay, 0, &part));
    CHECK(!netRelayAccept(&relay, 1, &part));
    CHECK(netRelayFirstMissing(&relay, 0) == relay.nextTurn + 1);
    netRelayReturnSlot(&relay, 1, relay.nextTurn + 1);
    static NetTurn handed;
    CHECK(netRelayTakeTurn(&relay, &handed));
    part.turn = relay.nextTurn;
    CHECK(netRelayAccept(&relay, 0, &part) && !netRelayTakeTurn(&relay, &handed));
    CHECK(netRelayAccept(&relay, 1, &part) && netRelayTakeTurn(&relay, &handed));
    netRelayDestroy(&relay);
}

/*
 * A grown delay sends the turns it skips empty, and a shrunk one holds the
 * outbox until the turns already sent have passed, so every turn goes out
 * exactly once and no command is lost.
 */
static void testChangingDelay(void) {
    NetLockstep client;
    CHECK(netLockstepCreate(&client));
    static NetTurn outgoing;
    uint32_t firstEmpty = 0;
    uint32_t lastEmpty = 0;
    CHECK(netLockstepTakeOutgoing(&client, netFirstTickOf(0), &outgoing, &firstEmpty, &lastEmpty));
    CHECK(outgoing.turn == NET_INPUT_DELAY && firstEmpty > lastEmpty);
    netLockstepSetDelay(&client, 5);
    CHECK(netLockstepTakeOutgoing(&client, netFirstTickOf(1), &outgoing, &firstEmpty, &lastEmpty));
    CHECK(outgoing.turn == 6 && firstEmpty == 3 && lastEmpty == 5);
    netLockstepSetDelay(&client, 2);
    NetCommand command = {.size = 1, .bytes = {7}};
    CHECK(netLockstepQueue(&client, &command));
    for (uint32_t turn = 2; turn <= 4; turn++) {
        CHECK(!netLockstepTakeOutgoing(&client, netFirstTickOf(turn), &outgoing, &firstEmpty,
                                       &lastEmpty));
    }
    CHECK(netLockstepTakeOutgoing(&client, netFirstTickOf(5), &outgoing, &firstEmpty, &lastEmpty));
    CHECK(outgoing.turn == 7 && firstEmpty > lastEmpty);
    CHECK(outgoing.count == 1 && outgoing.commands[0].bytes[0] == 7);
    /* The delay stays within its limits. */
    netLockstepSetDelay(&client, 50);
    CHECK(client.inputDelay == NET_MAX_INPUT_DELAY);
    netLockstepSetDelay(&client, 0);
    CHECK(client.inputDelay == NET_MIN_INPUT_DELAY);
    netLockstepDestroy(&client);
}

/*
 * Every player may send a turn's worth of commands, more than a whole turn
 * holds together. The relay keeps what fits and still counts each part as
 * arrived, so a player who sends many commands cannot hold up the game.
 */
static void testFullTurn(void) {
    NetLobby lobby = twoPlayerLobby();
    NetRelay relay;
    CHECK(netRelayCreate(&relay, &lobby, 0));
    static NetTurn part;
    part.turn = relay.nextTurn;
    part.count = NET_MAX_TURN_COMMANDS - 1;
    for (uint32_t number = 0; number < part.count; number++) {
        part.commands[number] = (NetCommand){.sequence = number, .size = 1, .bytes = {1}};
    }
    CHECK(netRelayAccept(&relay, 0, &part));
    part.count = 2;
    part.commands[0] = (NetCommand){.sequence = 0, .size = 1, .bytes = {2}};
    part.commands[1] = (NetCommand){.sequence = 1, .size = 1, .bytes = {3}};
    CHECK(netRelayAccept(&relay, 1, &part));
    CHECK(!netRelayAccept(&relay, 1, &part));
    static NetTurn handed;
    CHECK(netRelayTakeTurn(&relay, &handed));
    CHECK(handed.count == NET_MAX_TURN_COMMANDS);
    const NetCommand* last = &handed.commands[NET_MAX_TURN_COMMANDS - 1];
    CHECK(last->player == 1 && last->sequence == 0 && last->bytes[0] == 2);
    netRelayDestroy(&relay);
}

int main(void) {
    testMessages();
    testChatPingAndDelay();
    testSlotsInRange();
    testLockstep();
    testPayloadAndResuming();
    testChangingDelay();
    testFullTurn();
    return EXIT_SUCCESS;
}

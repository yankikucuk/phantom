/*
 * Plays a multiplayer game over the loopback network inside one process:
 * a relay and two clients, each with its own match of the crossing, and
 * each player driven by the standard computer opponent as an autopilot
 * whose orders travel through the network like a human's. The network
 * loses a tenth of its datagrams and delays every message.
 *
 * Before the game, a machine with other game definitions must be refused
 * with the reason, and a player whose map differs from the host's must not
 * become ready. Both machines must reach the same state at the same tick, and the relay
 * must find no disagreement. A change made to one machine's world must be
 * caught as a disagreement. When the second player leaves, the first must
 * play on, with a computer opponent taking over the empty slot.
 */

#include "check.h"
#include "network/netServer.h"
#include "network/netTransport.h"
#include "strategy/multiplayer/multiplayerGame.h"
#include "strategy/opponent/opponent.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    PLAYERS = 2,
    /* The loop gives up after this many rounds, a guard against a game that stalls. */
    ROUND_LIMIT = 4000000,
    AGREEING_TICKS = 600,
    TAMPERED_TICKS = 750,
    LAST_TICKS = 1050,
};

/* One player's machine: its connection, its match and the autopilot that plays for it. */
typedef struct Machine {
    NetClient client;
    Match* match;
    Opponent* autopilot;
    bool playing;
    char statePath[256];
    char savePath[256];
    char scratchPath[256];
} Machine;

/* The hashes the relay compares; the test makes them up, as only their equality counts. */
static const uint64_t DEFINITIONS_HASH = 0x1234;
static const uint64_t MAP_HASH = 0x5678;

static NetServer* server;
static Machine machines[PLAYERS];
static const MatchOpponent REPLACEMENT = {.script = "standard", .difficulty = OPPONENT_NORMAL};

static char* readText(const char* path) {
    FILE* file = fopen(path, "rb");
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    /* The zeroed buffer ends the text, so no index is written from the file's length. */
    char* text = calloc((size_t)length + 1, 1);
    CHECK(text != NULL && fread(text, 1, (size_t)length, file) == (size_t)length);
    fclose(file);
    return text;
}

/* Starts the machine's match from the relay's start and its autopilot for the local slot. */
static void beginGame(Machine* machine) {
    MatchSettings settings;
    CHECK(multiplayerMatchSettings(&machine->client, PHANTOM_GAME_FOLDER, machine->statePath,
                                   &settings));
    machine->match = calloc(1, sizeof(Match));
    CHECK(machine->match != NULL && matchStart(machine->match, &settings));
    char* source = readText(PHANTOM_GAME_FOLDER "/opponents/standard.lua");
    char error[512];
    machine->autopilot =
        opponentCreate(&machine->match->world, machine->client.slot, OPPONENT_NORMAL,
                       "@standard.lua", source, 77 + machine->client.slot, error, sizeof error);
    free(source);
    CHECK(machine->autopilot != NULL);
    Command commands[OPPONENT_MAX_COMMANDS];
    uint32_t count = opponentStart(machine->autopilot, commands, OPPONENT_MAX_COMMANDS);
    for (uint32_t number = 0; number < count; number++) {
        CHECK(commandQueuePush(&machine->match->outbox, &commands[number]));
    }
    machine->playing = true;
}

/* Lets the autopilot think after a tick and puts its orders where a human's would go. */
static void think(Machine* machine) {
    Command commands[OPPONENT_MAX_COMMANDS];
    uint32_t count = opponentThink(machine->autopilot, commands, OPPONENT_MAX_COMMANDS);
    for (uint32_t number = 0; number < count; number++) {
        commandQueuePush(&machine->match->outbox, &commands[number]);
    }
}

/* Runs the network and the machines until every playing machine has reached the tick. */
static void playUntil(uint32_t lastTick) {
    for (uint32_t round = 0; round < ROUND_LIMIT; round++) {
        netServerUpdate(server);
        bool done = true;
        for (uint32_t number = 0; number < PLAYERS; number++) {
            Machine* machine = &machines[number];
            if (!machine->playing) {
                continue;
            }
            netClientUpdate(&machine->client);
            if (machine->match->world.tick >= lastTick) {
                continue;
            }
            done = false;
            MultiplayerStepSettings steps = {PHANTOM_GAME_FOLDER, REPLACEMENT, machine->savePath,
                                             machine->scratchPath};
            MultiplayerStep step = multiplayerStep(&machine->client, machine->match, &steps);
            CHECK(step != MULTIPLAYER_FAILED);
            if (step == MULTIPLAYER_RAN) {
                think(machine);
            }
        }
        if (done) {
            return;
        }
    }
    CHECK(!"the game stalled");
}

/* Lets the network run until the relay's lobby shows the slot as ready or not. */
static void settle(uint8_t slot, bool ready) {
    for (uint32_t round = 0; round < 200000; round++) {
        netServerUpdate(server);
        for (uint32_t number = 0; number < PLAYERS; number++) {
            netClientUpdate(&machines[number].client);
        }
        if (round > 1000 && netServerLobby(server)->slots[slot].ready == ready) {
            return;
        }
    }
    CHECK(netServerLobby(server)->slots[slot].ready == ready);
}

/* A machine with other game definitions is refused, and told why. */
static void refuseStranger(uint16_t port) {
    static NetClient stranger;
    CHECK(netClientCreate(&stranger, "127.0.0.1", port, "Stranger", DEFINITIONS_HASH + 1));
    for (uint32_t round = 0; round < ROUND_LIMIT && stranger.state != NET_CLIENT_REFUSED; round++) {
        netServerUpdate(server);
        netClientUpdate(&stranger);
    }
    CHECK(stranger.state == NET_CLIENT_REFUSED && strstr(stranger.reason, "definitions") != NULL);
    netClientDestroy(&stranger);
}

/* Connects both players, makes them ready and starts the game. */
static void startGame(uint16_t port) {
    char error[256];
    server =
        netServerCreate(port, "crossing", MAP_HASH, PLAYERS, DEFINITIONS_HASH, error, sizeof error);
    CHECK(server != NULL);
    /* The leaver is replaced at once here; waiting for a player is tested on its own. */
    netServerSetPatience(server, 0);
    const char* names[PLAYERS] = {"Host", "Guest"};
    for (uint32_t number = 0; number < PLAYERS; number++) {
        Machine* machine = &machines[number];
        snprintf(machine->statePath, sizeof machine->statePath, "%s/gameStart%u.phs",
                 PHANTOM_TEST_OUTPUT, number);
        snprintf(machine->savePath, sizeof machine->savePath, "%s/gameSave%u.phs",
                 PHANTOM_TEST_OUTPUT, number);
        snprintf(machine->scratchPath, sizeof machine->scratchPath, "%s/gameState%u.phs",
                 PHANTOM_TEST_OUTPUT, number);
        CHECK(netClientCreate(&machines[number].client, "127.0.0.1", port, names[number],
                              DEFINITIONS_HASH));
        netTransportSimulate(machines[number].client.transport, 0.1F, 15, 1000 + number);
    }
    refuseStranger(port);
    bool everyoneReady = false;
    bool wrongMapTried = false;
    for (uint32_t round = 0; round < ROUND_LIMIT && !netServerStarted(server); round++) {
        netServerUpdate(server);
        bool inLobby = true;
        for (uint32_t number = 0; number < PLAYERS; number++) {
            netClientUpdate(&machines[number].client);
            inLobby &= machines[number].client.state == NET_CLIENT_LOBBY;
        }
        if (inLobby && !wrongMapTried) {
            /* With another map the first player cannot become ready. */
            netClientSetReady(&machines[0].client, true, MAP_HASH + 1);
            wrongMapTried = true;
            settle(machines[0].client.slot, false);
        }
        if (inLobby && !everyoneReady) {
            for (uint32_t number = 0; number < PLAYERS; number++) {
                netClientSetReady(&machines[number].client, true, MAP_HASH);
            }
            everyoneReady = true;
        }
        if (everyoneReady) {
            netServerStart(server, 4242);
        }
    }
    CHECK(netServerStarted(server));
    for (uint32_t round = 0; round < ROUND_LIMIT; round++) {
        netServerUpdate(server);
        bool started = true;
        for (uint32_t number = 0; number < PLAYERS; number++) {
            netClientUpdate(&machines[number].client);
            started &= machines[number].client.state == NET_CLIENT_PLAYING;
        }
        if (started) {
            break;
        }
    }
    CHECK(machines[0].client.slot != machines[1].client.slot);
    for (uint32_t number = 0; number < PLAYERS; number++) {
        CHECK(machines[number].client.state == NET_CLIENT_PLAYING &&
              machines[number].client.seed == 4242);
        beginGame(&machines[number]);
    }
}

static void endMachine(Machine* machine) {
    opponentDestroy(machine->autopilot);
    matchEnd(machine->match);
    free(machine->match);
    netClientDestroy(&machine->client);
    machine->playing = false;
}

int main(void) {
    CHECK(netTransportStartup());
    uint16_t port = (uint16_t)(41000 + (uint32_t)time(NULL) % 2000);
    startGame(port);

    playUntil(AGREEING_TICKS);
    CHECK(machines[0].match->world.tick == AGREEING_TICKS &&
          machines[1].match->world.tick == AGREEING_TICKS);
    CHECK(worldHash(&machines[0].match->world) == worldHash(&machines[1].match->world));
    /* The players gave orders through the network, which built something of their own. */
    static WorldSnapshot snapshot;
    worldPublish(&machines[0].match->world, &snapshot);
    CHECK(snapshot.entityCount > machines[0].match->map.unitCount);
    CHECK(netServerDesyncCount(server) == 0 && !machines[0].client.desynced);

    /* One machine's world drifts: a unit of the second player loses health. */
    World* drifting = &machines[1].match->world;
    worldPublish(drifting, &snapshot);
    CHECK(snapshot.entityCount > 0);
    drifting->healths[handleIndex(snapshot.entities[0].entity)] -= FIXED_ONE;
    playUntil(TAMPERED_TICKS);
    for (uint32_t round = 0; round < 200000 && !machines[0].client.desynced; round++) {
        netServerUpdate(server);
        netClientUpdate(&machines[0].client);
        netClientUpdate(&machines[1].client);
    }
    CHECK(netServerDesyncCount(server) > 0);
    CHECK(machines[0].client.desynced && machines[1].client.desynced);
    CHECK(machines[0].client.desyncTurn >= netTurnOf(AGREEING_TICKS));

    /* The second player leaves; the first plays on against a computer opponent in that slot. */
    uint8_t leaverSlot = machines[1].client.slot;
    uint32_t opponentsBefore = machines[0].match->opponentCount;
    endMachine(&machines[1]);
    playUntil(LAST_TICKS);
    CHECK(machines[0].match->world.tick == LAST_TICKS);
    CHECK(machines[0].client.replacementCount == 1 &&
          machines[0].client.replacements[0].slot == leaverSlot);
    CHECK(machines[0].match->opponentCount == opponentsBefore + 1);

    endMachine(&machines[0]);
    netServerDestroy(server);
    netTransportShutdown();
    puts("netGameTest passed");
    return EXIT_SUCCESS;
}

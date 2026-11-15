/*
 * Tests the second part of multiplayer over the loopback network inside
 * one process, with the standard opponent as each player's autopilot:
 *
 * - A player whose connection is lost is waited for: the game stops, the
 *   others are told, and when the player comes back under the same name
 *   the relay sends the game as it stands, the player catches up and plays
 *   on from a turn every machine knows, without a computer taking over.
 * - When the player does not come back in time, a computer takes the slot,
 *   and a new player who joins the running game takes it back from the
 *   computer the same way. Every machine stays in the same state.
 * - The host asks every machine to save; both saved games hold the same
 *   world. A host resumes one of them; a player of another name sits in
 *   the slot kept for a saved name by choosing it, the host takes the slot
 *   saved under the host's name, the saved game reaches every machine, and
 *   the machines play on alike.
 * - A slot the computer took over before the game was saved stays the
 *   computer's in the resumed game until a latecomer joins and takes it
 *   back, as during the saved game.
 * - Once the machines have disagreed, nobody may join the game.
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
    MACHINE_CAPACITY = 3,
    ROUND_LIMIT = 4000000,
    PATH_CAPACITY = 512,
};

static const uint64_t DEFINITIONS_HASH = 0x1234;
static const MatchOpponent REPLACEMENT = {.script = "standard", .difficulty = OPPONENT_NORMAL};

typedef struct Machine {
    NetClient client;
    Match* match;
    Opponent* autopilot;
    bool connected;
    bool playing;
    char statePath[PATH_CAPACITY];
    char savePath[PATH_CAPACITY];
    char scratchPath[PATH_CAPACITY];
} Machine;

static NetServer* server;
static Machine machines[MACHINE_CAPACITY];
static uint16_t port;
static uint64_t lobbyMapHash;

static char* readText(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        CHECK(!"the opponent's script cannot be opened");
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    char* text = NULL;
    if (length > 0 && fseek(file, 0, SEEK_SET) == 0) {
        text = calloc((size_t)length + 1, 1);
    }
    CHECK(text != NULL && fread(text, 1, (size_t)length, file) == (size_t)length);
    fclose(file);
    return text;
}

static void connectMachine(uint32_t number, const char* name) {
    Machine* machine = &machines[number];
    memset(machine, 0, sizeof *machine);
    snprintf(machine->statePath, sizeof machine->statePath, "%s/joinStart%u.phs",
             PHANTOM_TEST_OUTPUT, number);
    snprintf(machine->savePath, sizeof machine->savePath, "%s/joinSave%u.phs", PHANTOM_TEST_OUTPUT,
             number);
    snprintf(machine->scratchPath, sizeof machine->scratchPath, "%s/joinState%u.phs",
             PHANTOM_TEST_OUTPUT, number);
    CHECK(netClientCreate(&machine->client, "127.0.0.1", port, name, DEFINITIONS_HASH));
    netTransportSimulate(machine->client.transport, 0.05F, 10, 500 + number);
    machine->connected = true;
}

/* Starts the machine's match from the relay's start, from a saved game when it brought one. */
static void beginGame(Machine* machine) {
    MatchSettings settings;
    CHECK(multiplayerMatchSettings(&machine->client, PHANTOM_GAME_FOLDER, machine->statePath,
                                   &settings));
    machine->match = calloc(1, sizeof(Match));
    CHECK(machine->match != NULL);
    if (!matchStart(machine->match, &settings)) {
        fprintf(stderr, "%s\n", machine->match->error);
        CHECK(false);
    }
    char* source = readText(PHANTOM_GAME_FOLDER "/opponents/standard.lua");
    char error[512];
    machine->autopilot =
        opponentCreate(&machine->match->world, machine->client.slot, OPPONENT_NORMAL,
                       "@standard.lua", source, 31 + machine->client.slot, error, sizeof error);
    free(source);
    CHECK(machine->autopilot != NULL);
    Command commands[OPPONENT_MAX_COMMANDS];
    uint32_t count = opponentStart(machine->autopilot, commands, OPPONENT_MAX_COMMANDS);
    for (uint32_t number = 0; number < count && !machine->client.joined; number++) {
        commandQueuePush(&machine->match->outbox, &commands[number]);
    }
    machine->playing = true;
}

static void endMachine(Machine* machine) {
    /* A machine that leaves on purpose says goodbye over a network that loses nothing. */
    if (machine->connected) {
        netTransportSimulate(machine->client.transport, 0.0F, 0, 1);
    }
    if (machine->playing) {
        opponentDestroy(machine->autopilot);
        matchEnd(machine->match);
        free(machine->match);
    }
    if (machine->connected) {
        netClientDestroy(&machine->client);
    }
    machine->playing = false;
    machine->connected = false;
}

/* Runs the network and every machine for one round; a machine that has started its game plays. */
static void playRound(uint32_t lastTick) {
    netServerUpdate(server);
    for (uint32_t number = 0; number < MACHINE_CAPACITY; number++) {
        Machine* machine = &machines[number];
        if (!machine->connected) {
            continue;
        }
        netClientUpdate(&machine->client);
        if (!machine->playing && machine->client.state == NET_CLIENT_PLAYING) {
            beginGame(machine);
        }
        if (!machine->playing || machine->match->world.tick >= lastTick) {
            continue;
        }
        MultiplayerStepSettings steps = {PHANTOM_GAME_FOLDER, REPLACEMENT, machine->savePath,
                                         machine->scratchPath};
        MultiplayerStep step = multiplayerStep(&machine->client, machine->match, &steps);
        CHECK(step != MULTIPLAYER_FAILED);
        if (step == MULTIPLAYER_RAN && machine->client.tookOver == machine->client.joined) {
            Command commands[OPPONENT_MAX_COMMANDS];
            uint32_t count = opponentThink(machine->autopilot, commands, OPPONENT_MAX_COMMANDS);
            for (uint32_t order = 0; order < count; order++) {
                commandQueuePush(&machine->match->outbox, &commands[order]);
            }
        }
    }
}

static bool everyoneAt(uint32_t tick) {
    for (uint32_t number = 0; number < MACHINE_CAPACITY; number++) {
        const Machine* machine = &machines[number];
        if (machine->connected && (!machine->playing || machine->match->world.tick < tick)) {
            return false;
        }
    }
    return true;
}

static void playUntil(uint32_t tick) {
    for (uint32_t number = 0; number < ROUND_LIMIT && !everyoneAt(tick); number++) {
        playRound(tick);
    }
    CHECK(everyoneAt(tick));
}

/* Plays rounds while the condition does not hold, giving up after many. */
static void playWhile(bool (*waiting)(void), uint32_t lastTick) {
    for (uint32_t number = 0; number < ROUND_LIMIT && waiting(); number++) {
        playRound(lastTick);
    }
    CHECK(!waiting());
}

static void checkSameWorld(uint32_t first, uint32_t second) {
    CHECK(machines[first].match->world.tick == machines[second].match->world.tick);
    CHECK(worldHash(&machines[first].match->world) == worldHash(&machines[second].match->world));
}

static void createServer(void) {
    char error[256];
    server =
        netServerCreate(port, "crossing", lobbyMapHash, 2, DEFINITIONS_HASH, error, sizeof error);
    CHECK(server != NULL);
}

/* Lets the connected players into the lobby, makes them ready and starts the game. */
/* Starts the game once the given number of human players are ready in the lobby. */
static void startGame(uint64_t seed, uint32_t humans) {
    bool started = false;
    for (uint32_t number = 0; number < ROUND_LIMIT && !started; number++) {
        playRound(0);
        bool inLobby = true;
        for (uint32_t index = 0; index < MACHINE_CAPACITY; index++) {
            if (machines[index].connected) {
                inLobby &= machines[index].client.state == NET_CLIENT_LOBBY;
            }
        }
        if (inLobby && netServerPlayerCount(server) == humans) {
            for (uint32_t index = 0; index < MACHINE_CAPACITY; index++) {
                if (machines[index].connected) {
                    netClientSetReady(&machines[index].client, true, lobbyMapHash);
                }
            }
            for (uint32_t settle = 0; settle < 20000; settle++) {
                playRound(0);
            }
            started = netServerStart(server, seed);
        }
    }
    CHECK(started);
}

static bool hostNotWaiting(void) {
    return !machines[0].client.waiting;
}

static bool guestNotPlaying(void) {
    return !machines[2].playing || !machines[2].client.tookOver;
}

/* The guest drops out and comes back under the same name while the game waits. */
static void testComingBack(void) {
    netServerSetPatience(server, 60000);
    playUntil(300);
    uint32_t stopped = machines[0].match->world.tick;
    endMachine(&machines[1]);
    playWhile(hostNotWaiting, 2000);
    for (uint32_t number = 0; number < 200000; number++) {
        playRound(2000);
    }
    /* The host cannot go on without the guest's turns. */
    CHECK(machines[0].match->world.tick < stopped + 3 * NET_TURN_TICKS * 4);
    connectMachine(2, "Guest");
    playWhile(guestNotPlaying, 2000);
    CHECK(machines[2].client.joined && machines[2].client.slot == 1);
    playUntil(600);
    checkSameWorld(0, 2);
    CHECK(machines[0].client.replacementCount == 0 && !machines[0].client.waiting);
    CHECK(netServerDesyncCount(server) == 0);
}

static bool replacementMissing(void) {
    return machines[0].client.replacementsDone == 0;
}

/* The guest leaves for good; a computer takes the slot, and a newcomer takes it back. */
static void testJoiningRunningGame(void) {
    netServerSetPatience(server, 0);
    uint32_t opponents = machines[0].match->opponentCount;
    endMachine(&machines[2]);
    playWhile(replacementMissing, 2000);
    CHECK(machines[0].match->opponentCount == opponents + 1);
    playUntil(780);
    connectMachine(1, "Newcomer");
    for (uint32_t number = 0; number < ROUND_LIMIT && !machines[1].client.tookOver; number++) {
        playRound(2000);
    }
    CHECK(machines[1].client.joined && machines[1].client.slot == 1);
    /* The host may have run ahead while the newcomer caught up; both play past the handover. */
    uint32_t handover = netFirstTickOf(machines[1].client.returns[0].turn);
    uint32_t ahead = machines[0].match->world.tick;
    playUntil((ahead > handover ? ahead : handover) + 300);
    checkSameWorld(0, 1);
    /* The computer handed the slot back on every machine. */
    CHECK(machines[0].match->opponentCount == opponents &&
          machines[1].match->opponentCount == opponents);
}

static bool savesMissing(void) {
    return machines[0].client.savesWritten == 0 || machines[1].client.savesWritten == 0;
}

/* Returns the world hash of a saved game, loaded alone. */
static uint64_t savedWorldHash(const char* path) {
    Match* match = calloc(1, sizeof *match);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = path};
    CHECK(match != NULL && matchStart(match, &settings));
    uint64_t hash = worldHash(&match->world);
    matchEnd(match);
    free(match);
    return hash;
}

static void testSaving(void) {
    CHECK(netServerRequestSave(server));
    playWhile(savesMissing, 4000);
    CHECK(savedWorldHash(machines[0].savePath) == savedWorldHash(machines[1].savePath));
}

/* A host resumes the saved game; the players of the saved names take their slots back. */
static void testResuming(void) {
    char saved[PATH_CAPACITY];
    snprintf(saved, sizeof saved, "%s/joinResume.phs", PHANTOM_TEST_OUTPUT);
    CHECK(rename(machines[0].savePath, saved) == 0);
    uint64_t savedHash = savedWorldHash(saved);
    for (uint32_t number = 0; number < MACHINE_CAPACITY; number++) {
        endMachine(&machines[number]);
    }
    netServerDestroy(server);
    port++;
    createServer();
    NetLobby lobby;
    uint8_t takenOver = 0xFF;
    uint32_t turn = 0;
    uint8_t* bytes = NULL;
    uint32_t size = 0;
    char error[256];
    CHECK(
        multiplayerReadSaved(saved, &lobby, &takenOver, &turn, &bytes, &size, error, sizeof error));
    CHECK(strcmp(lobby.slots[1].name, "Newcomer") == 0 && turn > 0);
    /* The newcomer had taken the slot back from the computer, so nothing was taken over. */
    CHECK(takenOver == 0);
    CHECK(netServerSetResumed(server, &lobby, takenOver, turn, bytes, size));
    free(bytes);
    /*
     * A player of another name arrives first and gets the first open slot,
     * the host's; the player then sits in the slot kept for the newcomer.
     */
    connectMachine(1, "Stranger");
    for (uint32_t number = 0; number < ROUND_LIMIT && machines[1].client.state != NET_CLIENT_LOBBY;
         number++) {
        playRound(0);
    }
    CHECK(machines[1].client.slot == 0);
    netClientChooseSlot(&machines[1].client, 1);
    for (uint32_t number = 0; number < ROUND_LIMIT && machines[1].client.slot != 1; number++) {
        playRound(0);
    }
    CHECK(machines[1].client.slot == 1);
    connectMachine(0, "Host");
    startGame(1, 2);
    playUntil(netFirstTickOf(turn));
    CHECK(machines[0].client.slot == 0 && machines[1].client.slot == 1);
    CHECK(savedWorldHash(saved) == savedHash);
    playUntil(netFirstTickOf(turn) + 300);
    checkSameWorld(0, 1);
}

static bool hostSaveMissing(void) {
    return machines[0].client.savesWritten == 0;
}

/*
 * The second player leaves for good and the computer takes the slot; the
 * host saves, then resumes the game alone, and a latecomer joins the
 * resumed game and takes the slot back from the computer.
 */
static void testResumingTakenOverSlot(void) {
    netServerSetPatience(server, 0);
    endMachine(&machines[1]);
    playWhile(replacementMissing, machines[0].match->world.tick + 2000);
    CHECK(netServerRequestSave(server));
    playWhile(hostSaveMissing, machines[0].match->world.tick + 4000);
    char saved[PATH_CAPACITY];
    snprintf(saved, sizeof saved, "%s/joinTakenOver.phs", PHANTOM_TEST_OUTPUT);
    CHECK(rename(machines[0].savePath, saved) == 0);
    endMachine(&machines[0]);
    netServerDestroy(server);
    port++;
    createServer();
    NetLobby lobby;
    uint8_t takenOver = 0;
    uint32_t turn = 0;
    uint8_t* bytes = NULL;
    uint32_t size = 0;
    char error[256];
    CHECK(
        multiplayerReadSaved(saved, &lobby, &takenOver, &turn, &bytes, &size, error, sizeof error));
    CHECK(takenOver == 1U << 1 && lobby.slots[1].kind == NET_SLOT_COMPUTER);
    CHECK(netServerSetResumed(server, &lobby, takenOver, turn, bytes, size));
    free(bytes);
    connectMachine(0, "Host");
    startGame(3, 1);
    playUntil(netFirstTickOf(turn) + 60);
    /* The computer that took the slot over plays it in the resumed game. */
    uint32_t opponents = machines[0].match->opponentCount;
    connectMachine(1, "Latecomer");
    for (uint32_t number = 0; number < ROUND_LIMIT && !machines[1].client.tookOver; number++) {
        playRound(machines[0].match->world.tick + 2000);
    }
    CHECK(machines[1].client.joined && machines[1].client.slot == 1);
    uint32_t handover = netFirstTickOf(machines[1].client.returns[0].turn);
    uint32_t ahead = machines[0].match->world.tick;
    playUntil((ahead > handover ? ahead : handover) + 300);
    checkSameWorld(0, 1);
    CHECK(machines[0].match->opponentCount == opponents - 1 &&
          machines[1].match->opponentCount == opponents - 1);
}

static bool desyncMissing(void) {
    return !machines[0].client.desynced;
}

/* Once the machines disagree, a newcomer is refused. */
static void testNoJoiningAfterDisagreement(void) {
    World* drifting = &machines[1].match->world;
    static WorldSnapshot snapshot;
    worldPublish(drifting, &snapshot);
    drifting->healths[handleIndex(snapshot.entities[0].entity)] -= FIXED_ONE;
    playWhile(desyncMissing, machines[0].match->world.tick + 200);
    netServerSetPatience(server, 0);
    endMachine(&machines[1]);
    connectMachine(2, "Latecomer");
    for (uint32_t number = 0;
         number < ROUND_LIMIT && machines[2].client.state != NET_CLIENT_REFUSED; number++) {
        playRound(0);
    }
    CHECK(machines[2].client.state == NET_CLIENT_REFUSED &&
          strstr(machines[2].client.reason, "disagreed") != NULL);
}

int main(void) {
    CHECK(netTransportStartup());
    port = (uint16_t)(43000 + (uint32_t)time(NULL) % 1000);
    lobbyMapHash = 0x77;
    createServer();
    connectMachine(0, "Host");
    connectMachine(1, "Guest");
    startGame(5, 2);
    testComingBack();
    testJoiningRunningGame();
    testSaving();
    testResuming();
    testResumingTakenOverSlot();
    testNoJoiningAfterDisagreement();
    for (uint32_t number = 0; number < MACHINE_CAPACITY; number++) {
        endMachine(&machines[number]);
    }
    netServerDestroy(server);
    netTransportShutdown();
    puts("netJoinTest passed");
    return EXIT_SUCCESS;
}

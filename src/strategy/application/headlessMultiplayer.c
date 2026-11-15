#include "strategy/application/headlessMultiplayer.h"

#include "phantom/game.h"

#include "engine/platform/platform.h"
#include "strategy/data/mods.h"
#include "strategy/multiplayer/multiplayerGame.h"
#include "strategy/multiplayer/multiplayerSession.h"
#include "strategy/opponent/opponent.h"
#include "strategy/simulation/world.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ERROR_CAPACITY = 512,
    PATH_CAPACITY = 1024,
};

/* Writes the dump of the last turns beside the multiplayer files, and says where. */
static void writeDump(const MultiplayerSession* session, const Match* match) {
    char path[PATH_CAPACITY];
    multiplayerFilePath(session, "desync", path, sizeof path);
    size_t length = strlen(path);
    if (length > 4 && strcmp(path + length - 4, ".phs") == 0) {
        snprintf(path + length - 4, 5, ".txt");
    }
    if (multiplayerWriteDesyncDump(&session->client, match, path)) {
        printf("multiplayer: the last turns were written to %s\n", path);
    }
}

/* The run gives up when the game makes no progress for this long, in nanoseconds. */
static const uint64_t PATIENCE = 60ULL * 1000000000ULL;

static char* readText(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    char* text = NULL;
    if (length >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        text = calloc((size_t)length + 1, 1);
    }
    if (text != NULL && fread(text, 1, (size_t)length, file) != (size_t)length) {
        free(text);
        text = NULL;
    }
    fclose(file);
    return text;
}

/* Waits in the lobby, ready at once, until the game starts; the host starts it when it can. */
static bool waitForStart(MultiplayerSession* session, const HeadlessMultiplayerSettings* settings) {
    bool readySent = false;
    uint64_t since = platformNanoseconds();
    while (platformNanoseconds() - since < PATIENCE) {
        multiplayerUpdate(session);
        NetClient* client = &session->client;
        if (client->state == NET_CLIENT_PLAYING) {
            return true;
        }
        if (client->state == NET_CLIENT_REFUSED || client->state == NET_CLIENT_LOST) {
            fprintf(stderr, "phantom: %s\n",
                    client->state == NET_CLIENT_REFUSED ? client->reason : "the connection failed");
            return false;
        }
        if (client->state == NET_CLIENT_LOBBY && client->lobby.mapName[0] != '\0' && !readySent) {
            if (!multiplayerMapMatches(session)) {
                fprintf(stderr, "phantom: this machine's copy of %s differs from the host's\n",
                        client->lobby.mapName);
                return false;
            }
            multiplayerSetReady(session, true);
            readySent = true;
        }
        if (multiplayerHosting(session)) {
            const NetLobby* lobby = netServerLobby(session->server);
            bool open = false;
            for (uint32_t slot = 0; slot < lobby->slotCount; slot++) {
                open |= lobby->slots[slot].kind == NET_SLOT_OPEN;
            }
            if (!open) {
                netServerStart(session->server, settings->seed);
            }
        }
    }
    fprintf(stderr, "phantom: the game did not start in time\n");
    return false;
}

/*
 * Creates the autopilot of the local player: the game's opponent in C of
 * the name, or else the script of the name in the opponents folder.
 */
static Opponent* createAutopilot(const Match* match, const HeadlessMultiplayerSettings* settings,
                                 uint8_t player) {
    char error[ERROR_CAPACITY];
    const PhantomOpponentDefinition* native =
        gameCodeOpponent(settings->code, settings->autopilot.script);
    if (native != NULL) {
        Opponent* autopilot =
            opponentCreateNative(&match->world, player, settings->autopilot.difficulty, native,
                                 match->seed, error, sizeof error);
        if (autopilot == NULL) {
            fprintf(stderr, "phantom: %s\n", error);
        }
        return autopilot;
    }
    if (!gameCodeAllowsMods(settings->code, PHANTOM_MOD_OPPONENTS)) {
        fprintf(stderr, "phantom: the game has no opponent called %s and lets no mod add one\n",
                settings->autopilot.script);
        return NULL;
    }
    /* The script comes from the last mod that brings it, or else the game, as a slot's does. */
    char path[PATH_CAPACITY];
    modsOpponentPath(settings->mods, settings->gameFolder, settings->autopilot.script, path,
                     sizeof path);
    char* source = readText(path);
    if (source == NULL) {
        fprintf(stderr, "phantom: %s cannot be read\n", path);
        return NULL;
    }
    char chunkName[PATH_CAPACITY + 1];
    snprintf(chunkName, sizeof chunkName, "@%s", path);
    Opponent* autopilot = opponentCreate(&match->world, player, settings->autopilot.difficulty,
                                         chunkName, source, match->seed, error, sizeof error);
    free(source);
    if (autopilot == NULL) {
        fprintf(stderr, "phantom: %s\n", error);
    }
    return autopilot;
}

/* Puts the autopilot's orders where a human's would go. */
static void giveOrders(Match* match, const Command* commands, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        commandQueuePush(&match->outbox, &commands[number]);
    }
}

/* Plays until the tick limit, giving up when no tick runs for too long. */
static bool play(MultiplayerSession* session, Match* match, Opponent* autopilot,
                 const HeadlessMultiplayerSettings* settings,
                 const MultiplayerStepSettings* steps) {
    Command commands[OPPONENT_MAX_COMMANDS];
    giveOrders(match, commands, opponentStart(autopilot, commands, OPPONENT_MAX_COMMANDS));
    uint64_t lastProgress = platformNanoseconds();
    bool saveAsked = settings->saveTick == 0;
    while (match->world.tick < settings->tickLimit) {
        multiplayerUpdate(session);
        if (!saveAsked && multiplayerHosting(session) && match->world.tick >= settings->saveTick) {
            saveAsked = netServerRequestSave(session->server);
        }
        if (session->client.state == NET_CLIENT_LOST) {
            fprintf(stderr, "phantom: the connection to the host was lost\n");
            return false;
        }
        MultiplayerStep step = multiplayerStep(&session->client, match, steps);
        if (step == MULTIPLAYER_FAILED) {
            fprintf(stderr, "phantom: the game could not go on: %s\n", match->error);
            return false;
        }
        if (step == MULTIPLAYER_RAN) {
            giveOrders(match, commands, opponentThink(autopilot, commands, OPPONENT_MAX_COMMANDS));
            lastProgress = platformNanoseconds();
        } else if (platformNanoseconds() - lastProgress > PATIENCE) {
            fprintf(stderr, "phantom: the other players stopped answering\n");
            return false;
        }
    }
    return true;
}

/* The host serves the relay until the other players have left, so they can finish too. */
static void serveTheRest(MultiplayerSession* session) {
    uint64_t since = platformNanoseconds();
    while (multiplayerHosting(session) && netServerPlayerCount(session->server) > 1 &&
           platformNanoseconds() - since < PATIENCE) {
        multiplayerUpdate(session);
    }
}

bool headlessMultiplayerRun(const HeadlessMultiplayerSettings* settings) {
    MultiplayerSession session;
    char error[ERROR_CAPACITY];
    bool connected =
        settings->hostPort != 0
            ? multiplayerHost(&session, settings->gameFolder, gameCodeSimulation(settings->code),
                              settings->mods, settings->mapName, settings->hostPort,
                              settings->playerName, error, sizeof error)
            : multiplayerJoin(&session, settings->gameFolder, gameCodeSimulation(settings->code),
                              settings->mods, settings->joinAddress, settings->playerName, error,
                              sizeof error);
    if (!connected) {
        fprintf(stderr, "phantom: %s\n", error);
        return false;
    }
    multiplayerSetFogOfWar(&session, settings->fogOfWar);
    if (settings->loadPath != NULL &&
        !multiplayerResume(&session, settings->loadPath, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        multiplayerClose(&session);
        return false;
    }
    char statePath[PATH_CAPACITY];
    char savePath[PATH_CAPACITY];
    char scratchPath[PATH_CAPACITY];
    multiplayerFilePath(&session, "start", statePath, sizeof statePath);
    if (settings->savePath != NULL) {
        snprintf(savePath, sizeof savePath, "%s", settings->savePath);
    } else {
        multiplayerFilePath(&session, "save", savePath, sizeof savePath);
    }
    multiplayerFilePath(&session, "state", scratchPath, sizeof scratchPath);
    MultiplayerStepSettings steps = {settings->gameFolder, settings->replacement, savePath,
                                     scratchPath};
    bool played = false;
    Match* match = NULL;
    Opponent* autopilot = NULL;
    if (waitForStart(&session, settings)) {
        MatchSettings matchSettings;
        bool prepared = multiplayerMatchSettings(&session.client, settings->gameFolder, statePath,
                                                 &matchSettings);
        matchSettings.code = settings->code;
        matchSettings.mods = settings->mods;
        match = prepared ? malloc(sizeof *match) : NULL;
        if (match != NULL && !matchStart(match, &matchSettings)) {
            fprintf(stderr, "phantom: %s\n", match->error);
            free(match);
            match = NULL;
        }
        autopilot = match != NULL ? createAutopilot(match, settings, session.client.slot) : NULL;
        played = autopilot != NULL && play(&session, match, autopilot, settings, &steps);
    }
    if (played) {
        printf("tick %" PRIu32 " hash 0x%016" PRIx64 "\n", match->world.tick,
               worldHash(&match->world));
        printf("multiplayer: player %u, %s\n", session.client.slot + 1,
               session.client.desynced ? "the machines disagreed" : "the machines agreed");
        if (session.client.desynced) {
            writeDump(&session, match);
        }
        if (session.client.joined) {
            printf("multiplayer: joined the running game\n");
        } else if (session.client.startTurn > 0) {
            printf("multiplayer: went on from a saved game\n");
        }
        serveTheRest(&session);
    }
    bool agreed = !session.client.desynced;
    opponentDestroy(autopilot);
    if (match != NULL) {
        matchEnd(match);
        free(match);
    }
    multiplayerClose(&session);
    return played && agreed;
}

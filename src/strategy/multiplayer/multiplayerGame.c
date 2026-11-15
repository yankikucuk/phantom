#include "strategy/multiplayer/multiplayerGame.h"

#include "engine/save/saveFile.h"
#include "strategy/simulation/commands.h"
#include "strategy/simulation/world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char MULTIPLAYER_TAG[4] = {'M', 'U', 'L', 'T'};

enum {
    /*
     * The first version held the local player's slot and the lobby; the
     * second holds, between them, the slots the computer took over from
     * players who left, one bit per slot.
     */
    MULTIPLAYER_SECTION_VERSION = 2,
    ERROR_CAPACITY = 512,
};

/* Reads a whole file, which the caller frees, or returns NULL. */
static uint8_t* readFile(const char* path, uint32_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    uint8_t* bytes = NULL;
    if (length > 0 && length <= NET_MAX_PAYLOAD && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)length);
    }
    if (bytes != NULL && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
        free(bytes);
        bytes = NULL;
    }
    fclose(file);
    *size = bytes != NULL ? (uint32_t)length : 0;
    return bytes;
}

static bool writeFile(const char* path, const uint8_t* bytes, uint32_t size) {
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = fwrite(bytes, 1, size, file) == size;
    return fclose(file) == 0 && written;
}

bool multiplayerMatchSettings(const NetClient* client, const char* gameFolder,
                              const char* statePath, MatchSettings* settings) {
    *settings = (MatchSettings){
        .gameFolder = gameFolder,
        .mapName = client->lobby.mapName,
        .seed = client->seed,
        .fogDisabled = !client->lobby.fogOfWar,
    };
    if (client->startState != NULL) {
        /* A saved game brings its own map, seed, fog and opponents. */
        settings->loadPath = statePath;
        return writeFile(statePath, client->startState, client->startStateSize);
    }
    for (uint32_t slot = 0; slot < client->lobby.slotCount; slot++) {
        const NetSlot* place = &client->lobby.slots[slot];
        if (place->kind != NET_SLOT_COMPUTER) {
            continue;
        }
        /* The difficulty came over the network; the opponents name only the ones they know. */
        if (place->difficulty > OPPONENT_HARD) {
            return false;
        }
        MatchOpponent* opponent = &settings->opponents[settings->opponentCount++];
        *opponent = (MatchOpponent){.player = (uint8_t)slot,
                                    .difficulty = (OpponentDifficulty)place->difficulty};
        snprintf(opponent->script, sizeof opponent->script, "%s", place->script);
    }
    return true;
}

/*
 * Returns the slots that the computer plays because their players left and
 * did not come back, one bit per slot: a slot left more often than it was
 * handed back.
 */
static uint8_t takenOverSlots(const NetClient* client) {
    int32_t balance[NET_MAX_SLOTS] = {0};
    for (uint32_t number = 0; number < client->replacementCount; number++) {
        balance[client->replacements[number].slot % NET_MAX_SLOTS]++;
    }
    for (uint32_t number = 0; number < client->returnCount; number++) {
        balance[client->returns[number].slot % NET_MAX_SLOTS]--;
    }
    uint8_t slots = 0;
    for (uint32_t slot = 0; slot < NET_MAX_SLOTS; slot++) {
        slots |= balance[slot] > 0 ? (uint8_t)(1U << slot) : 0;
    }
    return slots;
}

bool multiplayerSave(const NetClient* client, Match* match, const char* path, char* error,
                     size_t errorCapacity) {
    ByteWriter section = {0};
    byteWriteNumber(&section, client->slot, 1);
    byteWriteNumber(&section, takenOverSlots(client), 1);
    NetMessage* lobby = calloc(1, sizeof *lobby);
    if (lobby == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory to save");
        return false;
    }
    lobby->kind = NET_LOBBY;
    lobby->lobby = client->lobby;
    netEncode(lobby, &section);
    free(lobby);
    SaveSection extra = {
        .version = MULTIPLAYER_SECTION_VERSION, .bytes = section.bytes, .size = section.size};
    memcpy(extra.tag, MULTIPLAYER_TAG, sizeof extra.tag);
    MatchSaveExtras extras = {.sections = &extra, .sectionCount = 1};
    bool saved = !section.failed && matchSave(match, path, &extras, error, errorCapacity);
    byteWriterRelease(&section);
    return saved;
}

bool multiplayerReadSaved(const char* path, NetLobby* lobby, uint8_t* takenOver, uint32_t* turn,
                          uint8_t** bytes, uint32_t* size, char* error, size_t errorCapacity) {
    SaveFile file;
    if (!saveFileRead(path, &file, error, errorCapacity)) {
        return false;
    }
    const SaveSection* section = NULL;
    for (uint32_t number = 0; number < file.sectionCount; number++) {
        if (memcmp(file.sections[number].tag, MULTIPLAYER_TAG, sizeof MULTIPLAYER_TAG) == 0) {
            section = &file.sections[number];
        }
    }
    /* The second version holds the slots taken over after the local player's slot. */
    size_t lobbyStart = section != NULL && section->version >= 2 ? 2 : 1;
    NetMessage* message = calloc(1, sizeof *message);
    bool read = section != NULL && section->version >= 1 &&
                section->version <= MULTIPLAYER_SECTION_VERSION && section->size > lobbyStart &&
                message != NULL &&
                netDecode(section->bytes + lobbyStart, section->size - lobbyStart, message) &&
                message->kind == NET_LOBBY;
    if (read) {
        *lobby = message->lobby;
        *takenOver = lobbyStart == 2 ? section->bytes[1] : 0;
        *turn = netTurnOf(file.header.tick + 1);
    }
    free(message);
    saveFileRelease(&file);
    if (!read) {
        snprintf(error, errorCapacity, "%s is no saved multiplayer game", path);
        return false;
    }
    *bytes = readFile(path, size);
    if (*bytes == NULL) {
        snprintf(error, errorCapacity, "%s cannot be read", path);
        return false;
    }
    return true;
}

_Static_assert(COMMAND_MAX_ENCODED_SIZE <= NET_COMMAND_CAPACITY,
               "every encoded command fits the network's command");

bool multiplayerEncodeCommand(const Command* command, NetCommand* encoded) {
    *encoded = (NetCommand){.player = command->player, .sequence = command->sequence};
    encoded->size = (uint16_t)commandEncode(command, encoded->bytes);
    return encoded->size > 0;
}

bool multiplayerDecodeCommand(const NetCommand* encoded, uint32_t turn, Command* command) {
    if (commandDecode(encoded->bytes, encoded->size, command) != encoded->size) {
        return false;
    }
    /* The relay's stamps win over whatever the sender wrote inside. */
    command->player = encoded->player;
    command->sequence = encoded->sequence;
    command->tick = netFirstTickOf(turn);
    return true;
}

/* Puts the commands of the turn that the tick starts into the match's queue. */
static bool queueTurn(NetClient* client, Match* match, uint32_t tick) {
    const NetTurn* turn = netLockstepTurnStartingAt(&client->lockstep, tick);
    if (turn != NULL) {
        netClientRecordTurn(client, turn);
    }
    for (uint32_t number = 0; turn != NULL && number < turn->count; number++) {
        Command command;
        if (!multiplayerDecodeCommand(&turn->commands[number], turn->turn, &command) ||
            !commandQueuePush(&match->queue, &command)) {
            return false;
        }
    }
    return true;
}

/*
 * Moves the local player's commands from the match's outbox into the
 * lockstep's, encoded, in the order they were given; commands beyond a
 * turn's worth are dropped, as the relay would refuse them.
 */
static void sendOutbox(NetClient* client, Match* match) {
    for (uint32_t number = 0; number < match->outbox.count; number++) {
        NetCommand encoded;
        if (multiplayerEncodeCommand(&match->outbox.commands[number], &encoded)) {
            (void)netLockstepQueue(&client->lockstep, &encoded);
        }
    }
    match->outbox.count = 0;
}

/* Lets computer opponents take over the slots whose players left, from the turn the relay named. */
static bool replaceLeavers(NetClient* client, Match* match, uint32_t tick,
                           const MultiplayerStepSettings* settings) {
    while (client->replacementsDone < client->replacementCount) {
        const NetReplacement* leaver = &client->replacements[client->replacementsDone];
        if (tick != netFirstTickOf(leaver->turn)) {
            /* A replacement for a turn the match has passed would split the machines apart. */
            return tick < netFirstTickOf(leaver->turn);
        }
        MatchOpponent opponent = settings->replacement;
        opponent.player = leaver->slot;
        if (!matchAddOpponent(match, settings->gameFolder, &opponent)) {
            return false;
        }
        client->replacementsDone++;
    }
    return true;
}

/* Stops the computer opponents of the slots whose players came back, from the turn named. */
static bool handBack(NetClient* client, Match* match, uint32_t tick) {
    while (client->returnsDone < client->returnCount) {
        const NetReplacement* back = &client->returns[client->returnsDone];
        if (tick != netFirstTickOf(back->turn)) {
            return tick < netFirstTickOf(back->turn);
        }
        /* A player who came back within the wait had no opponent to stop. */
        matchRemoveOpponent(match, back->slot);
        client->returnsDone++;
    }
    return true;
}

/*
 * Takes this player's slot back as soon as the relay names the turn: the
 * player's commands go out from then on, and the turns until the usual
 * sending catches up go out at once, empty.
 */
static void takeOver(NetClient* client, Match* match, uint32_t nextTick) {
    for (uint32_t number = 0; number < client->returnCount && !client->tookOver; number++) {
        const NetReplacement* back = &client->returns[number];
        if (back->slot != client->slot) {
            continue;
        }
        uint32_t first = 0;
        uint32_t last = 0;
        netLockstepTakeOver(&client->lockstep, back->turn, nextTick, &first, &last);
        /* Orders given while the slot was not the player's are dropped. */
        match->outbox.count = 0;
        for (uint32_t turn = first; turn <= last && last >= first; turn++) {
            netClientSendEmptyTurn(client, turn);
        }
        client->tookOver = true;
    }
}

/* Sends the game as it stands to the relay, which asked for it for a joining player. */
static bool sendState(NetClient* client, Match* match, const MultiplayerStepSettings* settings) {
    char error[ERROR_CAPACITY];
    if (!multiplayerSave(client, match, settings->scratchPath, error, sizeof error)) {
        fprintf(stderr, "phantom: the game could not be sent to a joining player: %s\n", error);
        return false;
    }
    uint32_t size = 0;
    uint8_t* bytes = readFile(settings->scratchPath, &size);
    if (bytes == NULL) {
        return false;
    }
    netClientSendState(client, client->stateTurn, bytes, size);
    free(bytes);
    remove(settings->scratchPath);
    return true;
}

/* Does what the relay asked for before the first tick of a turn: a save, or the game for a joiner.
 */
static bool answerRequests(NetClient* client, Match* match, uint32_t tick,
                           const MultiplayerStepSettings* settings) {
    if (client->stateRequested && tick == netFirstTickOf(client->stateTurn) &&
        !sendState(client, match, settings)) {
        return false;
    }
    if (client->saveRequested && tick == netFirstTickOf(client->saveTurn)) {
        client->saveRequested = false;
        char error[ERROR_CAPACITY];
        if (!multiplayerSave(client, match, settings->savePath, error, sizeof error)) {
            fprintf(stderr, "phantom: the multiplayer game could not be saved: %s\n", error);
            return true;
        }
        client->savesWritten++;
    }
    return true;
}

MultiplayerStep multiplayerStep(NetClient* client, Match* match,
                                const MultiplayerStepSettings* settings) {
    uint32_t tick = match->world.tick + 1;
    if (client->joined && !client->tookOver) {
        takeOver(client, match, tick);
    }
    sendOutbox(client, match);
    netClientSendCommands(client, tick);
    /* A requested state goes out before the turn's tick even while the tick waits for its turn. */
    if (!answerRequests(client, match, tick, settings)) {
        return MULTIPLAYER_FAILED;
    }
    if (!netLockstepMayRun(&client->lockstep, tick)) {
        /*
         * A joined player whose turns have run out has caught up: the relay
         * sent the turns since the saved game right after it, so they were
         * all here before the first step.
         */
        if (client->joined && !client->caughtUpSent) {
            netClientSendCaughtUp(client, netTurnOf(tick));
        }
        return MULTIPLAYER_WAITING;
    }
    if (!queueTurn(client, match, tick) || !replaceLeavers(client, match, tick, settings) ||
        !handBack(client, match, tick)) {
        return MULTIPLAYER_FAILED;
    }
    matchStep(match);
    if (tick % NET_TURN_TICKS == 0) {
        netClientSendHash(client, netTurnOf(tick), worldHash(&match->world));
    }
    return MULTIPLAYER_RAN;
}

static const char* const COMMAND_NAMES[] = {
    "?",    "move",   "attack", "produce", "cancel",  "place",
    "sell", "repair", "rally",  "ability", "primary",
};

/* Writes one command of a turn as a line: its player, sequence, kind, entities and target. */
static void dumpCommand(FILE* file, const NetCommand* encoded, uint32_t turn) {
    Command command;
    if (!multiplayerDecodeCommand(encoded, turn, &command)) {
        fprintf(file, "    player %u: %u bytes that are no command\n", encoded->player + 1,
                encoded->size);
        return;
    }
    const char* name = command.type < sizeof COMMAND_NAMES / sizeof COMMAND_NAMES[0]
                           ? COMMAND_NAMES[command.type]
                           : "?";
    fprintf(file,
            "    player %u, sequence %u: %s, flags %u, parameter %u, target entity %u, "
            "target cell (%.2f, %.2f), entities",
            command.player + 1, command.sequence, name, command.flags, command.parameter,
            command.targetEntity.value, (double)command.targetPosition.x / FIXED_ONE,
            (double)command.targetPosition.y / FIXED_ONE);
    for (uint16_t number = 0; number < command.entityCount; number++) {
        fprintf(file, " %u", command.entities[number].value);
    }
    fprintf(file, "\n");
}

bool multiplayerWriteDesyncDump(const NetClient* client, const Match* match, const char* path) {
    FILE* file = fopen(path, "w");
    if (file == NULL) {
        return false;
    }
    fprintf(file, "Phantom desync dump\n");
    fprintf(file, "engine %s, player %u (%s), the relay found the machines disagree at turn %u\n",
            netEngineVersion(), client->slot + 1, client->name, client->desyncTurn);
    fprintf(file, "this machine stands at tick %u with the state hash 0x%016llx\n\n",
            match->world.tick, (unsigned long long)worldHash(&match->world));
    NetTurn* turn = malloc(sizeof *turn);
    uint32_t last = netTurnOf(match->world.tick);
    uint32_t first = last >= NET_CLIENT_HISTORY_TURNS ? last - NET_CLIENT_HISTORY_TURNS + 1 : 0;
    for (uint32_t number = first; turn != NULL && number <= last; number++) {
        uint64_t hash = 0;
        if (!netClientRecordedTurn(client, number, turn, &hash)) {
            continue;
        }
        fprintf(file, "turn %u, ticks %u to %u, hash after it 0x%016llx, %u commands\n", number,
                netFirstTickOf(number), netFirstTickOf(number) + NET_TURN_TICKS - 1,
                (unsigned long long)hash, turn->count);
        for (uint32_t command = 0; command < turn->count; command++) {
            dumpCommand(file, &turn->commands[command], number);
        }
    }
    free(turn);
    return fclose(file) == 0;
}

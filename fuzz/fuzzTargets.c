#include "fuzzTargets.h"

#include "engine/core/byteStream.h"
#include "engine/save/saveFile.h"
#include "network/netDiscovery.h"
#include "network/netProtocol.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapLoader.h"
#include "strategy/data/mapPackage.h"
#include "strategy/match/match.h"
#include "strategy/replay/replay.h"
#include "strategy/simulation/world.h"

#include <miniz.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1100,
    ERROR_CAPACITY = 512,
    /* The seed game runs this many ticks with two computer opponents. */
    SEED_TICKS = 240,
};

static const char FUZZ_MAP[] = "crossing";

/* What the targets share: the game, its map and where scratch files go. */
static struct {
    char gameFolder[PATH_CAPACITY];
    char scratchFile[PATH_CAPACITY];
    GameDefinitions* definitions;
    GameMap map;
    bool mapLoaded;
    char* mapDescription;
    NetMessage* message;
} shared;

bool fuzzTargetsPrepare(const char* gameFolder, const char* scratchFolder) {
    snprintf(shared.gameFolder, sizeof shared.gameFolder, "%s", gameFolder);
    snprintf(shared.scratchFile, sizeof shared.scratchFile, "%s/fuzzInput.bin", scratchFolder);
    shared.definitions = malloc(sizeof *shared.definitions);
    shared.message = malloc(sizeof *shared.message);
    char error[ERROR_CAPACITY];
    if (shared.definitions == NULL || shared.message == NULL ||
        !definitionsLoad(gameFolder, shared.definitions, error, sizeof error) ||
        !mapLoad(gameFolder, FUZZ_MAP, shared.definitions, &shared.map, error, sizeof error)) {
        fprintf(stderr, "fuzz: %s\n", error);
        return false;
    }
    shared.mapLoaded = true;
    shared.mapDescription = mapPackageDescribe(&shared.map, shared.definitions);
    return shared.mapDescription != NULL;
}

void fuzzTargetsRelease(void) {
    if (shared.mapLoaded) {
        mapRelease(&shared.map);
    }
    free(shared.definitions);
    free(shared.message);
    free(shared.mapDescription);
    memset(&shared, 0, sizeof shared);
}

static bool writeScratch(const uint8_t* bytes, size_t size) {
    FILE* file = fopen(shared.scratchFile, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = size == 0 || fwrite(bytes, 1, size, file) == size;
    return fclose(file) == 0 && written;
}

static void fuzzNetMessage(const uint8_t* bytes, size_t size) {
    if (netDecode(bytes, size, shared.message)) {
        /* What was read must write again. */
        ByteWriter writer = {0};
        netEncode(shared.message, &writer);
        byteWriterRelease(&writer);
    }
}

/* Reads a datagram as a beacon of a game on the local network, which anyone there can send. */
static void fuzzNetBeacon(const uint8_t* bytes, size_t size) {
    NetBeaconInfo info;
    if (netBeaconDecode(bytes, size, &info)) {
        /* What was read must write again. */
        uint8_t written[1024];
        if (netBeaconEncode(&info, written, sizeof written) == 0) {
            abort();
        }
    }
}

static void fuzzCommand(const uint8_t* bytes, size_t size) {
    Command command;
    size_t used = commandDecode(bytes, size, &command);
    if (used > size) {
        abort();
    }
}

static void fuzzReplay(const uint8_t* bytes, size_t size) {
    if (!writeScratch(bytes, size)) {
        return;
    }
    static ReplayReader reader;
    char error[ERROR_CAPACITY];
    if (!replayReaderOpen(&reader, shared.scratchFile, error, sizeof error)) {
        return;
    }
    static Command commands[WORLD_MAX_COMMANDS_PER_TICK];
    for (uint32_t tick = 1; tick <= 10000 && !reader.broken; tick++) {
        replayReadCommands(&reader, tick, commands, WORLD_MAX_COMMANDS_PER_TICK);
        uint64_t hash = 0;
        replayReadHash(&reader, tick, &hash);
    }
    replayReaderClose(&reader);
}

static void fuzzSaveFile(const uint8_t* bytes, size_t size) {
    if (!writeScratch(bytes, size)) {
        return;
    }
    SaveFile file;
    char error[ERROR_CAPACITY];
    if (saveFileRead(shared.scratchFile, &file, error, sizeof error)) {
        saveFileRelease(&file);
    }
}

/* Restores a world's saved state into a fresh world of the map, as loading a game does. */
static void fuzzWorldState(const uint8_t* bytes, size_t size) {
    static World world;
    const GameMap* map = &shared.map;
    if (!worldCreate(&world, shared.definitions, map->width, map->height, map->terrain,
                     map->playerCount, 1)) {
        return;
    }
    worldSetHeights(&world, map->cornerHeights);
    worldSetResources(&world, map->resourceTypes, map->resourceAmounts);
    ByteReader reader = byteReaderOf(bytes, size);
    if (worldRestore(&world, WORLD_STATE_VERSION, &reader)) {
        /* A restored world must be able to run. */
        worldTick(&world, NULL, 0);
    }
    worldDestroy(&world);
}

/*
 * Packs the bytes as the terrain.bin of a package of the map, with the
 * map's real description, so the reader of the cells is reached past the
 * zip's own checks, and loads the package.
 */
static void fuzzMapTerrain(const uint8_t* bytes, size_t size) {
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_writer_init_file(&zip, shared.scratchFile, 0)) {
        return;
    }
    bool written = mz_zip_writer_add_mem(&zip, "map.lua", shared.mapDescription,
                                         strlen(shared.mapDescription), MZ_NO_COMPRESSION) &&
                   mz_zip_writer_add_mem(&zip, "terrain.bin", bytes, size, MZ_NO_COMPRESSION) &&
                   mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);
    if (!written) {
        return;
    }
    GameMap map;
    char error[ERROR_CAPACITY];
    if (mapPackageLoad(shared.scratchFile, shared.definitions, &map, error, sizeof error)) {
        mapRelease(&map);
    }
}

const FuzzTargetInfo FUZZ_TARGETS[FUZZ_TARGET_COUNT] = {
    {"netMessage", fuzzNetMessage}, {"netBeacon", fuzzNetBeacon}, {"command", fuzzCommand},
    {"replay", fuzzReplay},         {"saveFile", fuzzSaveFile},   {"worldState", fuzzWorldState},
    {"mapTerrain", fuzzMapTerrain},
};

FuzzTarget fuzzTargetNamed(const char* name) {
    for (uint32_t index = 0; index < FUZZ_TARGET_COUNT; index++) {
        if (strcmp(FUZZ_TARGETS[index].name, name) == 0) {
            return FUZZ_TARGETS[index].target;
        }
    }
    return NULL;
}

/* Reads a whole file, which the caller frees, or returns NULL. */
static uint8_t* readFile(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    uint8_t* bytes = NULL;
    if (length > 0 && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)length);
    }
    if (bytes != NULL && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
        free(bytes);
        bytes = NULL;
    }
    fclose(file);
    *size = bytes != NULL ? (size_t)length : 0;
    return bytes;
}

static bool sinkFile(const char* path, FuzzSeedSink sink, void* context) {
    size_t size = 0;
    uint8_t* bytes = readFile(path, &size);
    if (bytes != NULL) {
        sink(bytes, size, context);
    }
    free(bytes);
    return bytes != NULL;
}

/* Plays a short game of two computer opponents, recording it and saving it at the end. */
static Match* playSeedGame(const char* replayPath, const char* savePath) {
    MatchSettings settings = {
        .gameFolder = shared.gameFolder,
        .mapName = FUZZ_MAP,
        .seed = 9,
        .recordPath = replayPath,
        .opponentCount = 2,
        .opponents = {{.player = 0, .script = "standard", .difficulty = OPPONENT_NORMAL},
                      {.player = 1, .script = "standard", .difficulty = OPPONENT_HARD}},
    };
    Match* match = malloc(sizeof *match);
    if (match == NULL || !matchStart(match, &settings)) {
        free(match);
        return NULL;
    }
    while (match->world.tick < SEED_TICKS) {
        matchStep(match);
    }
    char error[ERROR_CAPACITY];
    if (savePath != NULL && !matchSave(match, savePath, NULL, error, sizeof error)) {
        matchEnd(match);
        free(match);
        return NULL;
    }
    return match;
}

/* Encodes the shared message and hands it over as a seed. */
static void sinkMessage(FuzzSeedSink sink, void* context) {
    ByteWriter writer = {0};
    if (netEncode(shared.message, &writer)) {
        sink(writer.bytes, writer.size, context);
    }
    byteWriterRelease(&writer);
}

/*
 * Seeds of the network: a greeting, a lobby, a turn that carries a move
 * command, a line of chat, the relay's clock and the input delay it sets.
 * None needs a game to be played.
 */
static void netSeeds(FuzzSeedSink sink, void* context) {
    NetMessage* message = shared.message;
    memset(message, 0, sizeof *message);
    message->kind = NET_HELLO;
    message->version = NET_PROTOCOL_VERSION;
    snprintf(message->text, sizeof message->text, "Player");
    snprintf(message->engineVersion, sizeof message->engineVersion, "%s", netEngineVersion());
    sinkMessage(sink, context);
    memset(message, 0, sizeof *message);
    message->kind = NET_LOBBY;
    snprintf(message->lobby.mapName, sizeof message->lobby.mapName, "%s", FUZZ_MAP);
    message->lobby.slotCount = 2;
    message->lobby.slots[0] = (NetSlot){.kind = NET_SLOT_HUMAN, .name = "Host", .ready = true};
    message->lobby.slots[1] = (NetSlot){.kind = NET_SLOT_COMPUTER, .script = "standard"};
    sinkMessage(sink, context);
    memset(message, 0, sizeof *message);
    message->kind = NET_TURN;
    message->commands.turn = 4;
    message->commands.count = 1;
    Command move = {.tick = 13, .type = COMMAND_MOVE, .entityCount = 1};
    move.entities[0] = handleMake(3, 1);
    NetCommand* carried = &message->commands.commands[0];
    carried->sequence = 1;
    carried->size = (uint16_t)commandEncode(&move, carried->bytes);
    sinkMessage(sink, context);
    memset(message, 0, sizeof *message);
    message->kind = NET_CHAT;
    message->slot = 1;
    snprintf(message->text, sizeof message->text, "Well played");
    sinkMessage(sink, context);
    memset(message, 0, sizeof *message);
    message->kind = NET_PING;
    message->number = 123456;
    sinkMessage(sink, context);
    memset(message, 0, sizeof *message);
    message->kind = NET_INPUT_DELAY_SET;
    message->number = NET_INPUT_DELAY + 1;
    sinkMessage(sink, context);
}

/* Seeds of the local network: the beacon of a game that waits in its lobby. */
static void beaconSeeds(FuzzSeedSink sink, void* context) {
    NetLobby lobby = {.mapName = "crossing", .slotCount = 2};
    lobby.slots[0] = (NetSlot){.kind = NET_SLOT_HUMAN, .name = "Host"};
    NetBeaconInfo info = netBeaconOfLobby(&lobby, "Phantom", 40123);
    uint8_t bytes[1024];
    size_t size = netBeaconEncode(&info, bytes, sizeof bytes);
    if (size > 0) {
        sink(bytes, size, context);
    }
}

static void commandSeeds(FuzzSeedSink sink, void* context) {
    uint8_t buffer[COMMAND_MAX_ENCODED_SIZE];
    Command command = {.tick = 5, .type = COMMAND_MOVE, .entityCount = 2, .sequence = 3};
    command.entities[0] = handleMake(1, 1);
    command.entities[1] = handleMake(2, 1);
    sink(buffer, commandEncode(&command, buffer), context);
}

static void worldSeeds(const Match* match, FuzzSeedSink sink, void* context) {
    ByteWriter writer = {0};
    worldSave(&match->world, &writer);
    sink(writer.bytes, writer.size, context);
    byteWriterRelease(&writer);
}

/* Seeds of the cells: the terrain.bin of the map's own package. */
static bool terrainSeeds(FuzzSeedSink sink, void* context) {
    char package[PATH_CAPACITY];
    snprintf(package, sizeof package, "%s/maps/%s.phx", shared.gameFolder, FUZZ_MAP);
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_reader_init_file(&zip, package, 0)) {
        return false;
    }
    size_t size = 0;
    void* bytes = mz_zip_reader_extract_file_to_heap(&zip, "terrain.bin", &size, 0);
    mz_zip_reader_end(&zip);
    if (bytes == NULL) {
        return false;
    }
    sink(bytes, size, context);
    mz_free(bytes);
    return true;
}

bool fuzzTargetSeeds(const char* name, FuzzSeedSink sink, void* context) {
    if (strcmp(name, "command") == 0) {
        commandSeeds(sink, context);
        return true;
    }
    if (strcmp(name, "mapTerrain") == 0) {
        return terrainSeeds(sink, context);
    }
    if (strcmp(name, "netMessage") == 0) {
        netSeeds(sink, context);
        return true;
    }
    if (strcmp(name, "netBeacon") == 0) {
        beaconSeeds(sink, context);
        return true;
    }
    char replayPath[PATH_CAPACITY];
    char savePath[PATH_CAPACITY];
    snprintf(replayPath, sizeof replayPath, "%s.seed.phr", shared.scratchFile);
    snprintf(savePath, sizeof savePath, "%s.seed.phs", shared.scratchFile);
    Match* match = playSeedGame(replayPath, savePath);
    if (match == NULL) {
        return false;
    }
    bool made = true;
    if (strcmp(name, "worldState") == 0) {
        worldSeeds(match, sink, context);
    }
    matchEnd(match);
    free(match);
    if (strcmp(name, "replay") == 0) {
        made = sinkFile(replayPath, sink, context);
    } else if (strcmp(name, "saveFile") == 0) {
        made = sinkFile(savePath, sink, context);
    }
    remove(replayPath);
    remove(savePath);
    return made;
}

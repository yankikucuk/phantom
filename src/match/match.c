#include "match/match.h"

#include "core/stateHash.h"
#include "data/definitionsLoader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    PATH_CAPACITY = 1024,
};

static bool fail(Match* match, const char* message) {
    snprintf(match->error, sizeof match->error, "%s", message);
    return false;
}

static void spawnStartingUnits(Match* match) {
    for (uint32_t index = 0; index < match->map.unitCount; index++) {
        const MapUnit* unit = &match->map.units[index];
        WorldPosition position = {unit->x, unit->y, 0};
        worldSpawn(&match->world, unit->entityType, unit->player, position, unit->facing);
    }
}

/* Reads a whole text file into memory that the caller frees, or returns NULL. */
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

/*
 * Reads the map's mission script and creates its runtime, which the caller
 * starts or restores. The script's hash goes into replays and saved games,
 * so neither is ever continued with another script.
 */
static bool createMission(Match* match, const char* gameFolder, const char* mapName,
                          uint64_t seed) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/maps/%s/mission.lua", gameFolder, mapName);
    char* source = readText(path);
    if (source == NULL) {
        snprintf(match->error, sizeof match->error, "%s cannot be read", path);
        return false;
    }
    StateHash hash = stateHashBegin();
    stateHashBytes(&hash, source, strlen(source));
    match->missionHash = hash.value;
    char chunkName[PATH_CAPACITY + 1];
    snprintf(chunkName, sizeof chunkName, "@%s", path);
    match->mission =
        missionCreate(&match->world, chunkName, source, seed, match->error, sizeof match->error);
    free(source);
    return match->mission != NULL;
}

/* Makes sure that a replay was recorded with these definitions and this map. */
static bool replayFits(Match* match) {
    const ReplayHeader* header = &match->reader.header;
    if (header->definitionsHash != definitionsHash(&match->definitions) ||
        header->ticksPerSecond != match->definitions.ticksPerSecond) {
        return fail(match, "the replay was recorded with other game definitions");
    }
    if (header->mapHash != mapHash(&match->map)) {
        return fail(match, "the replay was recorded on another version of its map");
    }
    if (header->mission && header->missionHash != match->missionHash) {
        return fail(match, "the replay was recorded with another version of its mission");
    }
    return true;
}

/* The map, seed and kind of game that a match starts with. */
typedef struct StartPlan {
    const char* mapName;
    uint64_t seed;
    bool isMission;
} StartPlan;

static const char SIMULATION_TAG[4] = {'S', 'I', 'M', 'U'};
static const char QUEUE_TAG[4] = {'Q', 'U', 'E', 'U'};
static const char MISSION_TAG[4] = {'M', 'I', 'S', 'S'};

enum {
    QUEUE_SECTION_VERSION = 1,
    MISSION_SECTION_VERSION = 1,
};

static SaveSection sectionOf(const char tag[4], uint32_t version, const uint8_t* bytes,
                             size_t size) {
    SaveSection section = {.version = version, .bytes = bytes, .size = size};
    memcpy(section.tag, tag, 4);
    return section;
}

/* Makes sure that a saved game was made with these definitions, this map and this mission. */
static bool savedGameFits(Match* match) {
    const SaveHeader* header = &match->loadedFile.header;
    if (header->definitionsHash != definitionsHash(&match->definitions) ||
        header->ticksPerSecond != match->definitions.ticksPerSecond) {
        return fail(match, "the game was saved with other game definitions");
    }
    if (header->mapHash != mapHash(&match->map)) {
        return fail(match, "the game was saved on another version of its map");
    }
    if (header->mission && header->missionHash != match->missionHash) {
        return fail(match, "the game was saved with another version of its mission");
    }
    return true;
}

/* Writes the commands that wait in the queue for a later tick, in the queue's order. */
static void writeQueue(const CommandQueue* queue, ByteWriter* writer) {
    byteWriteNumber(writer, queue->count, 4);
    for (uint32_t index = 0; index < queue->count; index++) {
        uint8_t encoded[COMMAND_MAX_ENCODED_SIZE];
        size_t size = commandEncode(&queue->commands[index], encoded);
        byteWrite(writer, encoded, size);
    }
}

static bool readQueue(CommandQueue* queue, const SaveSection* section) {
    ByteReader reader = byteReaderOf(section->bytes, section->size);
    uint64_t count = byteReadNumber(&reader, 4);
    if (section->version != QUEUE_SECTION_VERSION || reader.broken ||
        count > COMMAND_QUEUE_CAPACITY) {
        return false;
    }
    queue->count = 0;
    for (uint32_t index = 0; index < count; index++) {
        Command command;
        size_t used =
            commandDecode(reader.bytes + reader.offset, byteReaderRemaining(&reader), &command);
        if (used == 0) {
            return false;
        }
        byteRead(&reader, used);
        queue->commands[queue->count++] = command;
    }
    return byteReaderRemaining(&reader) == 0;
}

/* Restores the simulation, the queue and the mission from the loaded file. */
static bool restoreSavedGame(Match* match) {
    if (!savedGameFits(match)) {
        return false;
    }
    const SaveFile* file = &match->loadedFile;
    const SaveSection* simulation = saveFileSection(file, SIMULATION_TAG);
    const SaveSection* queue = saveFileSection(file, QUEUE_TAG);
    const SaveSection* mission = saveFileSection(file, MISSION_TAG);
    if (simulation == NULL || queue == NULL || (match->mission != NULL) != (mission != NULL)) {
        return fail(match, "the saved game is incomplete");
    }
    if (simulation->version > WORLD_STATE_VERSION || queue->version > QUEUE_SECTION_VERSION ||
        (mission != NULL && mission->version > MISSION_SECTION_VERSION)) {
        return fail(match, "the saved game comes from a newer version of the engine");
    }
    ByteReader reader = byteReaderOf(simulation->bytes, simulation->size);
    if (!worldRestore(&match->world, simulation->version, &reader) ||
        match->world.tick != file->header.tick || !readQueue(&match->queue, queue)) {
        return fail(match, "the saved game is damaged");
    }
    return mission == NULL || missionRestore(match->mission, mission->bytes, mission->size,
                                             match->error, sizeof match->error);
}

static void fillHeader(const Match* match, const MatchSaveExtras* extras, SaveHeader* header) {
    *header = (SaveHeader){
        .definitionsHash = definitionsHash(&match->definitions),
        .mapHash = mapHash(&match->map),
        .mission = match->mission != NULL,
        .missionHash = match->missionHash,
        .seed = match->seed,
        .ticksPerSecond = match->definitions.ticksPerSecond,
        .tick = match->world.tick,
        .savedAt = (int64_t)time(NULL),
    };
    snprintf(header->mapName, sizeof header->mapName, "%s", match->mapName);
    if (extras != NULL && extras->thumbnail != NULL) {
        header->thumbnail = extras->thumbnail;
        header->thumbnailWidth = extras->thumbnailWidth;
        header->thumbnailHeight = extras->thumbnailHeight;
    }
}

bool matchSave(Match* match, const char* path, const MatchSaveExtras* extras, char* error,
               size_t errorCapacity) {
    uint32_t extraCount = extras != NULL ? extras->sectionCount : 0;
    if (match->replaying) {
        snprintf(error, errorCapacity, "a replay cannot be saved");
        return false;
    }
    if (extraCount > SAVE_MAX_SECTIONS - 4) {
        snprintf(error, errorCapacity, "a saved game holds at most %d extra sections",
                 SAVE_MAX_SECTIONS - 4);
        return false;
    }
    ByteWriter world = {0};
    worldSave(&match->world, &world);
    ByteWriter queue = {0};
    writeQueue(&match->queue, &queue);
    MissionBytes mission = {0};
    bool saved =
        match->mission == NULL || missionSave(match->mission, &mission, error, errorCapacity);
    if (saved && (world.failed || queue.failed)) {
        snprintf(error, errorCapacity, "there is not enough memory to save the game");
        saved = false;
    }
    if (saved) {
        SaveSection sections[SAVE_MAX_SECTIONS];
        uint32_t count = 0;
        sections[count++] = sectionOf(SIMULATION_TAG, WORLD_STATE_VERSION, world.bytes, world.size);
        sections[count++] = sectionOf(QUEUE_TAG, QUEUE_SECTION_VERSION, queue.bytes, queue.size);
        if (match->mission != NULL) {
            sections[count++] =
                sectionOf(MISSION_TAG, MISSION_SECTION_VERSION, mission.bytes, mission.size);
        }
        for (uint32_t number = 0; number < extraCount; number++) {
            sections[count++] = extras->sections[number];
        }
        SaveHeader header;
        fillHeader(match, extras, &header);
        saved = saveFileWrite(path, &header, sections, count, error, errorCapacity);
    }
    missionFreeBytes(&mission);
    byteWriterRelease(&queue);
    byteWriterRelease(&world);
    return saved;
}

const SaveSection* matchLoadedSection(const Match* match, const char tag[4]) {
    return match->loaded ? saveFileSection(&match->loadedFile, tag) : NULL;
}

static bool loadGame(Match* match, const char* gameFolder, const char* mapName) {
    if (!definitionsLoad(gameFolder, &match->definitions, match->error, sizeof match->error)) {
        return false;
    }
    return mapLoad(gameFolder, mapName, &match->definitions, &match->map, match->error,
                   sizeof match->error);
}

static bool startRecording(Match* match, const char* path, const char* mapName, uint64_t seed) {
    ReplayHeader header = {
        .ticksPerSecond = match->definitions.ticksPerSecond,
        .seed = seed,
        .definitionsHash = definitionsHash(&match->definitions),
        .mapHash = mapHash(&match->map),
        .hashInterval = match->hashInterval,
        .mission = match->mission != NULL,
        .missionHash = match->missionHash,
    };
    snprintf(header.mapName, sizeof header.mapName, "%s", mapName);
    if (!replayWriterOpen(&match->writer, path, &header)) {
        return fail(match, "the replay file cannot be created");
    }
    match->recording = true;
    return true;
}

/* Undoes whatever matchStart had done before it failed. */
static bool abandon(Match* match) {
    if (match->replaying) {
        replayReaderClose(&match->reader);
    }
    missionDestroy(match->mission);
    match->mission = NULL;
    worldDestroy(&match->world);
    mapRelease(&match->map);
    saveFileRelease(&match->loadedFile);
    return false;
}

/* Opens the replay to play back, which names its own map, seed and mission. */
static bool openReplay(Match* match, const char* path, StartPlan* plan) {
    if (!replayReaderOpen(&match->reader, path, match->error, sizeof match->error)) {
        return false;
    }
    match->replaying = true;
    plan->mapName = match->reader.header.mapName;
    plan->seed = match->reader.header.seed;
    plan->isMission = match->reader.header.mission;
    return true;
}

/*
 * Opens the saved game to continue, which names its own map, seed and
 * mission. Recording a loaded game would need a replay that starts from a
 * saved state, which does not exist yet.
 */
static bool openSavedGame(Match* match, const MatchSettings* settings, StartPlan* plan) {
    if (settings->recordPath != NULL || settings->replayPath != NULL) {
        return fail(match, "a loaded game can be neither recorded nor replayed yet");
    }
    if (!saveFileRead(settings->loadPath, &match->loadedFile, match->error, sizeof match->error)) {
        return false;
    }
    match->loaded = true;
    const SaveHeader* header = &match->loadedFile.header;
    plan->mapName = header->mapName;
    plan->seed = header->seed;
    plan->isMission = header->mission;
    return true;
}

/* Creates the world for the map, with its resources and, for a new game, its starting units. */
static bool createWorld(Match* match, uint64_t seed) {
    if (!worldCreate(&match->world, &match->definitions, match->map.width, match->map.height,
                     match->map.terrain, match->map.playerCount, seed)) {
        return fail(match, "the world could not be created");
    }
    if (!worldSetResources(&match->world, match->map.resourceTypes, match->map.resourceAmounts)) {
        return fail(match, "the map holds resources in too many cells");
    }
    if (!match->loaded) {
        spawnStartingUnits(match);
    }
    return true;
}

bool matchStart(Match* match, const MatchSettings* settings) {
    *match = (Match){0};
    StartPlan plan = {
        .mapName = settings->missionName != NULL ? settings->missionName : settings->mapName,
        .seed = settings->seed,
        .isMission = settings->missionName != NULL,
    };
    if ((settings->replayPath != NULL && !openReplay(match, settings->replayPath, &plan)) ||
        (settings->loadPath != NULL && !openSavedGame(match, settings, &plan))) {
        return abandon(match);
    }
    if (!loadGame(match, settings->gameFolder, plan.mapName)) {
        return abandon(match);
    }
    match->seed = plan.seed;
    snprintf(match->mapName, sizeof match->mapName, "%s", plan.mapName);
    /* A state hash once per second of play catches a drifting replay quickly. */
    match->hashInterval =
        match->replaying ? match->reader.header.hashInterval : match->definitions.ticksPerSecond;
    if (!createWorld(match, plan.seed) ||
        (plan.isMission && !createMission(match, settings->gameFolder, plan.mapName, plan.seed)) ||
        (match->replaying && !replayFits(match)) || (match->loaded && !restoreSavedGame(match))) {
        return abandon(match);
    }
    if (match->mission != NULL && !match->loaded) {
        missionStart(match->mission);
    }
    if (settings->recordPath != NULL &&
        !startRecording(match, settings->recordPath, plan.mapName, plan.seed)) {
        return abandon(match);
    }
    return true;
}

/* Compares every hash that the replay stored after the tick with the world's. */
static void checkReplayHashes(Match* match) {
    uint64_t expected = 0;
    uint64_t actual = worldHash(&match->world);
    while (replayReadHash(&match->reader, match->world.tick, &expected)) {
        match->hashesChecked++;
        if (expected != actual && match->firstMismatchTick == 0) {
            match->firstMismatchTick = match->world.tick;
        }
    }
    const ReplayReader* reader = &match->reader;
    if (reader->ended || reader->broken || reader->offset == reader->size) {
        match->replayFinished = true;
    }
}

bool matchMissionOver(const Match* match) {
    return match->mission != NULL && missionStatus(match->mission)->over;
}

const MissionStatus* matchMissionStatus(const Match* match) {
    return match->mission != NULL ? missionStatus(match->mission) : NULL;
}

void matchStep(Match* match) {
    if (match->replayFinished || matchMissionOver(match)) {
        return;
    }
    uint32_t tick = match->world.tick + 1;
    Command commands[WORLD_MAX_COMMANDS_PER_TICK];
    uint32_t count = 0;
    if (match->replaying) {
        count = replayReadCommands(&match->reader, tick, commands, WORLD_MAX_COMMANDS_PER_TICK);
    } else {
        count = commandQueueTake(&match->queue, tick, commands, WORLD_MAX_COMMANDS_PER_TICK);
    }
    if (match->recording && count > 0) {
        replayWriteCommands(&match->writer, tick, commands, count);
    }
    worldTick(&match->world, commands, count);
    if (match->mission != NULL) {
        missionTick(match->mission);
    }
    if (match->recording && match->hashInterval != 0 && tick % match->hashInterval == 0) {
        replayWriteHash(&match->writer, tick, worldHash(&match->world));
    }
    if (match->replaying) {
        checkReplayHashes(match);
    }
}

bool matchEnd(Match* match) {
    bool written = true;
    if (match->recording) {
        written = replayWriterClose(&match->writer, match->world.tick, worldHash(&match->world));
    }
    if (match->replaying) {
        replayReaderClose(&match->reader);
    }
    missionDestroy(match->mission);
    match->mission = NULL;
    worldDestroy(&match->world);
    mapRelease(&match->map);
    saveFileRelease(&match->loadedFile);
    return written;
}

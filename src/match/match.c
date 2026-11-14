#include "match/match.h"

#include "core/stateHash.h"
#include "data/definitionsLoader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 * Reads the map's mission script, creates its runtime and starts it. The
 * script's hash goes into replays, so a replay is never played back with
 * another script.
 */
static bool startMission(Match* match, const char* gameFolder, const char* mapName, uint64_t seed) {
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
    if (match->mission == NULL) {
        return false;
    }
    missionStart(match->mission);
    return true;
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
    return false;
}

bool matchStart(Match* match, const MatchSettings* settings) {
    *match = (Match){0};
    const char* mapName = settings->missionName != NULL ? settings->missionName : settings->mapName;
    bool isMission = settings->missionName != NULL;
    uint64_t seed = settings->seed;
    if (settings->replayPath != NULL) {
        if (!replayReaderOpen(&match->reader, settings->replayPath, match->error,
                              sizeof match->error)) {
            return false;
        }
        match->replaying = true;
        mapName = match->reader.header.mapName;
        seed = match->reader.header.seed;
        isMission = match->reader.header.mission;
    }
    if (!loadGame(match, settings->gameFolder, mapName)) {
        return abandon(match);
    }
    /* A state hash once per second of play catches a drifting replay quickly. */
    match->hashInterval =
        match->replaying ? match->reader.header.hashInterval : match->definitions.ticksPerSecond;
    if (!worldCreate(&match->world, &match->definitions, match->map.width, match->map.height,
                     match->map.terrain, match->map.playerCount, seed)) {
        fail(match, "the world could not be created");
        return abandon(match);
    }
    if (!worldSetResources(&match->world, match->map.resourceTypes, match->map.resourceAmounts)) {
        fail(match, "the map holds resources in too many cells");
        return abandon(match);
    }
    spawnStartingUnits(match);
    if ((isMission && !startMission(match, settings->gameFolder, mapName, seed)) ||
        (match->replaying && !replayFits(match))) {
        return abandon(match);
    }
    if (settings->recordPath != NULL &&
        !startRecording(match, settings->recordPath, mapName, seed)) {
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
    return written;
}

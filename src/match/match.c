#include "match/match.h"

#include "data/definitionsLoader.h"

#include <stdio.h>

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
    worldDestroy(&match->world);
    mapRelease(&match->map);
    return false;
}

bool matchStart(Match* match, const MatchSettings* settings) {
    *match = (Match){0};
    const char* mapName = settings->mapName;
    uint64_t seed = settings->seed;
    if (settings->replayPath != NULL) {
        if (!replayReaderOpen(&match->reader, settings->replayPath, match->error,
                              sizeof match->error)) {
            return false;
        }
        match->replaying = true;
        mapName = match->reader.header.mapName;
        seed = match->reader.header.seed;
    }
    if (!loadGame(match, settings->gameFolder, mapName) ||
        (match->replaying && !replayFits(match))) {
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

void matchStep(Match* match) {
    if (match->replayFinished) {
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
    worldDestroy(&match->world);
    mapRelease(&match->map);
    return written;
}

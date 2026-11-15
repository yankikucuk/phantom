#include "strategy/match/match.h"

#include "phantom/game.h"

#include "engine/core/stateHash.h"
#include "strategy/data/definitionsLoader.h"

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
 * Creates the runtime of a mission that the game wrote in C. Its hash
 * stands for code that cannot be read, so it is made of the game's name
 * and version and the mission's name; a replay or a saved game therefore
 * continues only with the same build of the game.
 */
static bool createNativeMission(Match* match, const GameCode* code, uint64_t seed) {
    const char* name = match->map.mission;
    const PhantomMissionDefinition* definition = gameCodeMission(code, name);
    if (definition == NULL) {
        snprintf(match->error, sizeof match->error,
                 "the map names the mission %s, which the game does not have", name);
        return false;
    }
    match->missionHash = gameCodeHash(code, name);
    match->mission =
        missionCreateNative(&match->world, definition, seed, match->error, sizeof match->error);
    return match->mission != NULL;
}

/*
 * Reads the map's mission script and creates its runtime. The script's
 * hash goes into replays and saved games, so neither is ever continued
 * with another script.
 */
static bool createScriptedMission(Match* match, const char* gameFolder, const char* mapName,
                                  uint64_t seed) {
    if (!gameCodeAllowsMods(match->code, PHANTOM_MOD_MISSIONS)) {
        snprintf(match->error, sizeof match->error,
                 "the map %s names no mission of the game, and the game lets no mod add one",
                 mapName);
        return false;
    }
    /* A map that a mod brings keeps its mission beside it in the mod. */
    gameFolder = modsMapSource(match->mods, gameFolder, mapName);
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/maps/%s/mission.lua", gameFolder, mapName);
    char* source = mapReadFile(gameFolder, mapName, "mission.lua");
    if (source == NULL) {
        snprintf(match->error, sizeof match->error,
                 "the map %s names no mission and has no mission.lua", mapName);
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

/*
 * Creates the runtime of the map's mission, which the caller starts or
 * restores: the game's mission in C that map.lua names, or else the
 * script mission.lua in the map's folder.
 */
static bool createMission(Match* match, const MatchSettings* settings, const char* mapName,
                          uint64_t seed) {
    bool created = match->map.mission[0] != '\0'
                       ? createNativeMission(match, settings->code, seed)
                       : createScriptedMission(match, settings->gameFolder, mapName, seed);
    if (!created) {
        return false;
    }
    MissionPlace places[MAP_MAX_AREAS];
    for (uint32_t number = 0; number < match->map.areaCount; number++) {
        const MapArea* area = &match->map.areas[number];
        places[number] = (MissionPlace){
            .x = area->x, .y = area->y, .width = area->width, .height = area->height};
        snprintf(places[number].name, sizeof places[number].name, "%s", area->name);
    }
    missionSetPlaces(match->mission, places, match->map.areaCount);
    return true;
}

/* An opponent's script name may only hold letters and digits, so it cannot leave its folder. */
static bool isPlainName(const char* name) {
    if (name[0] == '\0') {
        return false;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return false;
        }
    }
    return true;
}

/* Creates the runtime of the game's opponent in C, whose hash stands for its code. */
static Opponent* createNativeOpponent(Match* match, const MatchOpponent* settings,
                                      const PhantomOpponentDefinition* definition, uint64_t* hash) {
    *hash = gameCodeHash(match->code, settings->script);
    return opponentCreateNative(&match->world, settings->player, settings->difficulty, definition,
                                match->seed, match->error, sizeof match->error);
}

/* Reads an opponent's script from the game's opponents folder and creates its runtime. */
static Opponent* createScriptedOpponent(Match* match, const char* gameFolder,
                                        const MatchOpponent* settings, uint64_t* hash) {
    if (!gameCodeAllowsMods(match->code, PHANTOM_MOD_OPPONENTS)) {
        snprintf(match->error, sizeof match->error,
                 "the game has no opponent called %s and lets no mod add one", settings->script);
        return NULL;
    }
    char path[PATH_CAPACITY];
    modsOpponentPath(match->mods, gameFolder, settings->script, path, sizeof path);
    char* source = readText(path);
    if (source == NULL) {
        snprintf(match->error, sizeof match->error, "%s cannot be read", path);
        return NULL;
    }
    StateHash scriptHash = stateHashBegin();
    stateHashBytes(&scriptHash, source, strlen(source));
    *hash = scriptHash.value;
    char chunkName[PATH_CAPACITY + 1];
    snprintf(chunkName, sizeof chunkName, "@%s", path);
    Opponent* opponent =
        opponentCreate(&match->world, settings->player, settings->difficulty, chunkName, source,
                       match->seed, match->error, sizeof match->error);
    free(source);
    return opponent;
}

/*
 * Creates the runtime of an opponent, which the caller starts or restores:
 * the game's opponent in C of the name, or else the script of the name in
 * the game's opponents folder. Its hash goes into saved games, so a game
 * is never continued with another opponent.
 */
static bool createOpponent(Match* match, const char* gameFolder, const MatchOpponent* settings) {
    if (!isPlainName(settings->script)) {
        return fail(match, "an opponent's name may only hold letters and digits");
    }
    if (settings->player >= match->map.playerCount) {
        return fail(match, "an opponent plays a player that the map does not have");
    }
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        if (match->opponentSettings[number].player == settings->player) {
            return fail(match, "two opponents play the same player");
        }
    }
    uint64_t hash = 0;
    const PhantomOpponentDefinition* native = gameCodeOpponent(match->code, settings->script);
    Opponent* opponent = native != NULL
                             ? createNativeOpponent(match, settings, native, &hash)
                             : createScriptedOpponent(match, gameFolder, settings, &hash);
    if (opponent == NULL) {
        return false;
    }
    uint32_t number = match->opponentCount++;
    match->opponentSettings[number] = *settings;
    match->opponents[number] = opponent;
    match->opponentHashes[number] = hash;
    return true;
}

/* Puts the commands that an opponent gave into the queue, which takes as many as it can. */
static void queueOpponentCommands(Match* match, const Command* commands, uint32_t count) {
    for (uint32_t number = 0; number < count; number++) {
        commandQueuePush(&match->queue, &commands[number]);
    }
}

/* Creates the opponents of a new game and starts them. */
static bool startOpponents(Match* match, const MatchSettings* settings) {
    for (uint32_t number = 0; number < settings->opponentCount; number++) {
        if (!createOpponent(match, settings->gameFolder, &settings->opponents[number])) {
            return false;
        }
    }
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        Command commands[OPPONENT_MAX_COMMANDS];
        uint32_t count = opponentStart(match->opponents[number], commands, OPPONENT_MAX_COMMANDS);
        queueOpponentCommands(match, commands, count);
    }
    return true;
}

bool matchAddOpponent(Match* match, const char* gameFolder, const MatchOpponent* settings) {
    if (match->replaying || match->opponentCount == WORLD_MAX_PLAYERS ||
        !createOpponent(match, gameFolder, settings)) {
        return false;
    }
    Command commands[OPPONENT_MAX_COMMANDS];
    uint32_t count =
        opponentStart(match->opponents[match->opponentCount - 1], commands, OPPONENT_MAX_COMMANDS);
    queueOpponentCommands(match, commands, count);
    return true;
}

bool matchRemoveOpponent(Match* match, uint8_t player) {
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        if (match->opponentSettings[number].player != player) {
            continue;
        }
        opponentDestroy(match->opponents[number]);
        /* The others keep their order, which is the order they think in. */
        for (uint32_t later = number + 1; later < match->opponentCount; later++) {
            match->opponentSettings[later - 1] = match->opponentSettings[later];
            match->opponents[later - 1] = match->opponents[later];
            match->opponentHashes[later - 1] = match->opponentHashes[later];
        }
        match->opponentCount--;
        match->opponents[match->opponentCount] = NULL;
        return true;
    }
    return false;
}

static void destroyOpponents(Match* match) {
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        opponentDestroy(match->opponents[number]);
        match->opponents[number] = NULL;
    }
    match->opponentCount = 0;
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
    bool fogOfWar;
} StartPlan;

static const char SIMULATION_TAG[4] = {'S', 'I', 'M', 'U'};
static const char QUEUE_TAG[4] = {'Q', 'U', 'E', 'U'};
static const char MISSION_TAG[4] = {'M', 'I', 'S', 'S'};
static const char OPPONENTS_TAG[4] = {'O', 'P', 'P', 'O'};
/* The craters of play, which belong to the picture and stay outside the simulation. */
static const char CRATERS_TAG[4] = {'C', 'R', 'A', 'T'};
/* The states of the mods' Lua behaviours, which a game with behaviours always holds. */
static const char BEHAVIOURS_TAG[4] = {'B', 'E', 'H', 'V'};

enum {
    QUEUE_SECTION_VERSION = 1,
    MISSION_SECTION_VERSION = 1,
    OPPONENTS_SECTION_VERSION = 1,
    BEHAVIOURS_SECTION_VERSION = 1,
    /* The header and the match's own six sections leave this many for the caller's. */
    EXTRA_SECTIONS = SAVE_MAX_SECTIONS - 7,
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

/*
 * Writes the opponents' section: their number (u32) and, for each, its
 * player (u8), the name of its script, its difficulty (u8), the hash of
 * its script (u64) and the size (u32) and bytes of what opponentSave wrote.
 */
static bool writeOpponents(Match* match, ByteWriter* writer, char* error, size_t errorCapacity) {
    byteWriteNumber(writer, match->opponentCount, 4);
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        const MatchOpponent* settings = &match->opponentSettings[number];
        byteWriteNumber(writer, settings->player, 1);
        byteWriteText(writer, settings->script);
        byteWriteNumber(writer, settings->difficulty, 1);
        byteWriteNumber(writer, match->opponentHashes[number], 8);
        ByteWriter own = {0};
        bool saved = opponentSave(match->opponents[number], &own, error, errorCapacity);
        byteWriteNumber(writer, own.size, 4);
        byteWrite(writer, own.bytes, own.size);
        byteWriterRelease(&own);
        if (!saved) {
            return false;
        }
    }
    return true;
}

/* Creates the opponents of a saved game from the same scripts and restores them. */
static bool readOpponents(Match* match, const char* gameFolder, const SaveSection* section) {
    ByteReader reader = byteReaderOf(section->bytes, section->size);
    uint64_t count = byteReadNumber(&reader, 4);
    if (section->version != OPPONENTS_SECTION_VERSION || reader.broken ||
        count > WORLD_MAX_PLAYERS) {
        return fail(match, "the saved game is damaged");
    }
    for (uint32_t number = 0; number < count; number++) {
        MatchOpponent settings = {.player = (uint8_t)byteReadNumber(&reader, 1)};
        byteReadText(&reader, settings.script, sizeof settings.script);
        uint64_t difficulty = byteReadNumber(&reader, 1);
        uint64_t hash = byteReadNumber(&reader, 8);
        uint64_t size = byteReadNumber(&reader, 4);
        const uint8_t* bytes = reader.broken ? NULL : byteRead(&reader, (size_t)size);
        if (bytes == NULL || difficulty > OPPONENT_HARD) {
            return fail(match, "the saved game is damaged");
        }
        settings.difficulty = (OpponentDifficulty)difficulty;
        if (!createOpponent(match, gameFolder, &settings)) {
            return false;
        }
        if (match->opponentHashes[match->opponentCount - 1] != hash) {
            return fail(match, "the game was saved with another version of an opponent");
        }
        if (!opponentRestore(match->opponents[match->opponentCount - 1], bytes, (size_t)size,
                             match->error, sizeof match->error)) {
            return false;
        }
    }
    return byteReaderRemaining(&reader) == 0 || fail(match, "the saved game is damaged");
}

/* Restores the simulation, the queue, the mission and the opponents from the loaded file. */
static bool restoreSavedGame(Match* match, const char* gameFolder) {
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
    const SaveSection* behaviours = saveFileSection(file, BEHAVIOURS_TAG);
    if (simulation->version > WORLD_STATE_VERSION || queue->version > QUEUE_SECTION_VERSION ||
        (mission != NULL && mission->version > MISSION_SECTION_VERSION) ||
        (behaviours != NULL && behaviours->version > BEHAVIOURS_SECTION_VERSION)) {
        return fail(match, "the saved game comes from a newer version of the engine");
    }
    ByteReader reader = byteReaderOf(simulation->bytes, simulation->size);
    if (!worldRestore(&match->world, simulation->version, &reader) ||
        match->world.tick != file->header.tick || !readQueue(&match->queue, queue)) {
        return fail(match, "the saved game is damaged");
    }
    if (mission != NULL && !missionRestore(match->mission, mission->bytes, mission->size,
                                           match->error, sizeof match->error)) {
        return false;
    }
    if ((behaviours != NULL) != (match->behaviours != NULL)) {
        return fail(match, "the saved game was played with other behaviours");
    }
    if (behaviours != NULL &&
        !behavioursRestore(match->behaviours, behaviours->bytes, behaviours->size, match->error,
                           sizeof match->error)) {
        return false;
    }
    /* Games saved before craters were kept have none. */
    const SaveSection* craters = saveFileSection(file, CRATERS_TAG);
    if (craters != NULL) {
        ByteReader craterReader = byteReaderOf(craters->bytes, craters->size);
        if (craters->version != CRATER_LOG_VERSION ||
            !craterLogRestore(&match->craters, &match->world, &craterReader)) {
            return fail(match, "the saved game is damaged");
        }
    }
    /* A replay holds the opponents' commands, so a replay of a loaded game runs no opponent. */
    const SaveSection* opponents = saveFileSection(file, OPPONENTS_TAG);
    return opponents == NULL || match->replaying || readOpponents(match, gameFolder, opponents);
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
    if (extraCount > EXTRA_SECTIONS) {
        snprintf(error, errorCapacity, "a saved game holds at most %d extra sections",
                 EXTRA_SECTIONS);
        return false;
    }
    ByteWriter world = {0};
    worldSave(&match->world, &world);
    ByteWriter queue = {0};
    writeQueue(&match->queue, &queue);
    MissionBytes mission = {0};
    bool saved =
        match->mission == NULL || missionSave(match->mission, &mission, error, errorCapacity);
    ByteWriter opponents = {0};
    saved = saved && writeOpponents(match, &opponents, error, errorCapacity);
    ByteWriter craters = {0};
    craterLogSave(&match->craters, &craters);
    ByteWriter behaviours = {0};
    saved = saved && (match->behaviours == NULL ||
                      behavioursSave(match->behaviours, &behaviours, error, errorCapacity));
    if (saved &&
        (world.failed || queue.failed || opponents.failed || craters.failed || behaviours.failed)) {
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
        if (match->opponentCount > 0) {
            sections[count++] = sectionOf(OPPONENTS_TAG, OPPONENTS_SECTION_VERSION, opponents.bytes,
                                          opponents.size);
        }
        sections[count++] = sectionOf(CRATERS_TAG, CRATER_LOG_VERSION, craters.bytes, craters.size);
        if (match->behaviours != NULL) {
            sections[count++] = sectionOf(BEHAVIOURS_TAG, BEHAVIOURS_SECTION_VERSION,
                                          behaviours.bytes, behaviours.size);
        }
        for (uint32_t number = 0; number < extraCount; number++) {
            sections[count++] = extras->sections[number];
        }
        SaveHeader header;
        fillHeader(match, extras, &header);
        saved = saveFileWrite(path, &header, sections, count, error, errorCapacity);
    }
    missionFreeBytes(&mission);
    byteWriterRelease(&behaviours);
    byteWriterRelease(&craters);
    byteWriterRelease(&opponents);
    byteWriterRelease(&queue);
    byteWriterRelease(&world);
    return saved;
}

const SaveSection* matchLoadedSection(const Match* match, const char tag[4]) {
    return match->loaded ? saveFileSection(&match->loadedFile, tag) : NULL;
}

static bool loadGame(Match* match, const char* gameFolder, const char* mapName) {
    if (!definitionsLoadForGame(gameFolder, match->simulation, match->mods, &match->definitions,
                                match->error, sizeof match->error)) {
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
        .fogOfWar = match->world.fogOfWar,
    };
    /* A loaded game is recorded from the saved game it went on from. */
    if (match->loaded) {
        header.startState = match->loadedFile.bytes;
        header.startStateSize = (uint32_t)match->loadedFile.size;
    }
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
    destroyOpponents(match);
    missionDestroy(match->mission);
    match->mission = NULL;
    behavioursDestroy(match->behaviours);
    match->behaviours = NULL;
    worldDestroy(&match->world);
    mapRelease(&match->map);
    saveFileRelease(&match->loadedFile);
    return false;
}

/*
 * Opens the replay to play back, which names its own map, seed and mission;
 * a replay of a loaded game goes on from the saved game it holds.
 */
static bool openReplay(Match* match, const char* path, StartPlan* plan) {
    if (!replayReaderOpen(&match->reader, path, match->error, sizeof match->error)) {
        return false;
    }
    match->replaying = true;
    const ReplayHeader* header = &match->reader.header;
    if (header->startState != NULL) {
        if (!saveFileReadBytes(header->startState, header->startStateSize, &match->loadedFile,
                               match->error, sizeof match->error)) {
            return false;
        }
        match->loaded = true;
    }
    plan->mapName = match->reader.header.mapName;
    plan->seed = match->reader.header.seed;
    plan->isMission = match->reader.header.mission;
    return true;
}

/*
 * Opens the saved game to continue, which names its own map, seed and
 * mission. A loaded game may be recorded, as a replay that starts from the
 * saved game, but a replay brings its own start, so it cannot be loaded too.
 */
static bool openSavedGame(Match* match, const MatchSettings* settings, StartPlan* plan) {
    if (settings->replayPath != NULL) {
        return fail(match, "a replay brings its own start, so no saved game is loaded with it");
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

/*
 * Creates the world for the map, with its resources and, for a new game,
 * its starting units and the fog of war; a saved game brings its own.
 */
static bool createWorld(Match* match, uint64_t seed, bool fogOfWar) {
    if (!worldCreate(&match->world, &match->definitions, match->map.width, match->map.height,
                     match->map.terrain, match->map.playerCount, seed)) {
        return fail(match, "the world could not be created");
    }
    worldSetHeights(&match->world, match->map.cornerHeights);
    /* A replay recorded before hills hid anything plays back as it was recorded. */
    match->world.heightsBlockSight = !match->replaying || match->reader.header.heightsBlockSight;
    /* So does one recorded before waiting units walked toward their goals. */
    match->world.waitingUnitsWalk = !match->replaying || match->reader.header.waitingUnitsWalk;
    worldSetResources(&match->world, match->map.resourceTypes, match->map.resourceAmounts);
    if (match->behaviours != NULL) {
        behavioursAttach(match->behaviours, &match->world);
    }
    if (!match->loaded) {
        spawnStartingUnits(match);
        worldSetFogOfWar(&match->world, fogOfWar);
    }
    return true;
}

/*
 * Runs the behaviour files of the mods, if any brings them, and makes the
 * code that the world runs: the game's components and systems, followed
 * by the behaviours'. A replay or a saved game brings its own seed, which
 * only the behaviours' random numbers need, and restores them with it.
 */
static bool prepareBehaviours(Match* match, uint64_t seed) {
    match->simulation = gameCodeSimulation(match->code);
    if (!behavioursWanted(match->mods)) {
        return true;
    }
    match->behaviours = behavioursCreate(match->mods, seed, match->error, sizeof match->error);
    if (match->behaviours == NULL) {
        return false;
    }
    match->simulation =
        behavioursCode(match->behaviours, match->simulation, match->error, sizeof match->error);
    return match->simulation != NULL;
}

bool matchStart(Match* match, const MatchSettings* settings) {
    *match = (Match){0};
    match->code = settings->code;
    match->mods = settings->mods;
    StartPlan plan = {
        .mapName = settings->missionName != NULL ? settings->missionName : settings->mapName,
        .seed = settings->seed,
        .isMission = settings->missionName != NULL,
    };
    if (settings->opponentCount > 0 &&
        (settings->replayPath != NULL || settings->loadPath != NULL)) {
        return fail(match, "a replay or a saved game brings its own opponents");
    }
    if ((settings->replayPath != NULL && !openReplay(match, settings->replayPath, &plan)) ||
        (settings->loadPath != NULL && !openSavedGame(match, settings, &plan))) {
        return abandon(match);
    }
    if (!prepareBehaviours(match, plan.seed) ||
        !loadGame(match, settings->gameFolder, plan.mapName)) {
        return abandon(match);
    }
    match->seed = plan.seed;
    snprintf(match->mapName, sizeof match->mapName, "%s", plan.mapName);
    plan.fogOfWar = match->replaying ? match->reader.header.fogOfWar
                                     : match->definitions.fogOfWar && !settings->fogDisabled;
    /* A state hash once per second of play catches a drifting replay quickly. */
    match->hashInterval =
        match->replaying ? match->reader.header.hashInterval : match->definitions.ticksPerSecond;
    if (!createWorld(match, plan.seed, plan.fogOfWar) ||
        (plan.isMission && !createMission(match, settings, plan.mapName, plan.seed)) ||
        (match->replaying && !replayFits(match)) ||
        (match->loaded && !restoreSavedGame(match, settings->gameFolder))) {
        return abandon(match);
    }
    if (match->mission != NULL && !match->loaded) {
        missionStart(match->mission);
    }
    if (!match->loaded && !match->replaying && !startOpponents(match, settings)) {
        return abandon(match);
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
    /* Hashing the world is costly on large maps, so it waits for a tick that has a hash stored. */
    uint64_t actual = 0;
    bool hashed = false;
    while (replayReadHash(&match->reader, match->world.tick, &expected)) {
        if (!hashed) {
            actual = worldHash(&match->world);
            hashed = true;
        }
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
    craterLogRecord(&match->craters, &match->world);
    if (match->mission != NULL) {
        missionTick(match->mission);
    }
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        Command thought[OPPONENT_MAX_COMMANDS];
        uint32_t given = opponentThink(match->opponents[number], thought, OPPONENT_MAX_COMMANDS);
        queueOpponentCommands(match, thought, given);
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
    destroyOpponents(match);
    missionDestroy(match->mission);
    match->mission = NULL;
    behavioursDestroy(match->behaviours);
    match->behaviours = NULL;
    worldDestroy(&match->world);
    mapRelease(&match->map);
    saveFileRelease(&match->loadedFile);
    return written;
}

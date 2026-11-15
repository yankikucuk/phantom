#include "strategy/data/audioDefinitions.h"

#include "engine/data/loader.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1024,
};

/* The measure of the battle when audio.lua leaves it out. */
static const Fixed DEFAULT_ATTACKED_POINTS = 2 * FIXED_ONE;
static const Fixed DEFAULT_COMBAT_POINTS = FIXED_ONE;
static const Fixed DEFAULT_NEAR_CELLS = 12 * FIXED_ONE;
static const Fixed DEFAULT_HALF_LIFE_SECONDS = 8 * FIXED_ONE;
static const Fixed DEFAULT_LINGER_SECONDS = 15 * FIXED_ONE;

static float floatOf(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static const char* const ENTITY_SOUND_NAMES[ENTITY_SOUND_COUNT] = {
    "fire", "death", "select", "move", "attack", "impact",
};

static const char* const GAME_SOUND_NAMES[GAME_SOUND_COUNT] = {
    "buildingPlaced", "buildingReady", "unitReady", "click", "cannot", "underAttack",
};

const char* audioEntitySoundName(EntitySound sound) {
    return ENTITY_SOUND_NAMES[sound];
}

const char* audioGameSoundName(GameSound sound) {
    return GAME_SOUND_NAMES[sound];
}

/* A path must stay inside the game folder: relative, without ".." and without a drive. */
static bool staysInsideFolder(const char* path) {
    return path[0] != '\0' && path[0] != '/' && path[0] != '\\' && strstr(path, "..") == NULL &&
           strchr(path, ':') == NULL;
}

static bool checkPath(Loader* loader, const char* place, const char* key, const char* path) {
    if (!staysInsideFolder(path)) {
        return loaderFail(loader, "%s: %s must be a path inside the game folder", place, key);
    }
    return true;
}

/* Reads the files of a sound given as a list of paths, whose table is open. */
static bool readVariants(Loader* loader, const char* place, const char* key, SoundChoice* choice) {
    uint32_t length = scriptLength(loader->script);
    if (length == 0 || length > AUDIO_MAX_VARIANTS) {
        return loaderFail(loader, "%s: %s must list from 1 to %d paths", place, key,
                          AUDIO_MAX_VARIANTS);
    }
    for (uint32_t position = 1; position <= length; position++) {
        char* path = choice->paths[position - 1];
        if (scriptReadElementText(loader->script, position, path, AUDIO_PATH_CAPACITY) !=
            SCRIPT_READ_FOUND) {
            return loaderFail(loader, "%s: %s must list paths shorter than %d characters", place,
                              key, AUDIO_PATH_CAPACITY);
        }
        if (!checkPath(loader, place, key, path)) {
            return false;
        }
    }
    choice->count = length;
    return true;
}

/*
 * Reads a sound under the key of the open table: a path, a list of paths or
 * nothing. It returns false only when the value is malformed.
 */
static bool readChoice(Loader* loader, const char* place, const char* key, SoundChoice* choice) {
    *choice = (SoundChoice){0};
    ScriptRead read = scriptReadText(loader->script, key, choice->paths[0], AUDIO_PATH_CAPACITY);
    if (read == SCRIPT_READ_MISSING) {
        return true;
    }
    if (read == SCRIPT_READ_FOUND) {
        choice->count = 1;
        return checkPath(loader, place, key, choice->paths[0]);
    }
    if (!scriptOpenField(loader->script, key)) {
        return loaderFail(loader, "%s: %s must be a path or a list of paths", place, key);
    }
    bool valid = readVariants(loader, place, key, choice);
    scriptClose(loader->script);
    return valid;
}

/* Reads the sounds of one table whose keys must all be among the names. */
static bool readChoices(Loader* loader, const char* place, const char* const* names,
                        uint32_t nameCount, SoundChoice* choices) {
    uint32_t present = 0;
    for (uint32_t number = 0; number < nameCount; number++) {
        if (!readChoice(loader, place, names[number], &choices[number])) {
            return false;
        }
        present += scriptHasField(loader->script, names[number]);
    }
    if (scriptFieldCount(loader->script) != present) {
        return loaderFail(loader, "%s holds a name that is not a sound the engine knows", place);
    }
    return true;
}

/* Reads the sounds of every entity type that has an entry, and refuses names of no type. */
static bool readTypes(Loader* loader, const GameDefinitions* definitions, AudioDefinitions* audio) {
    if (!scriptHasField(loader->script, "types")) {
        return true;
    }
    if (!loaderOpenTable(loader, "audio", "types")) {
        return false;
    }
    uint32_t present = 0;
    bool valid = true;
    for (uint32_t type = 0; valid && type < definitions->entityTypeCount; type++) {
        const char* name = definitions->entityTypes[type].name;
        if (!scriptOpenField(loader->script, name)) {
            continue;
        }
        char place[PATH_CAPACITY];
        snprintf(place, sizeof place, "audio.types.%s", name);
        valid = readChoices(loader, place, ENTITY_SOUND_NAMES, ENTITY_SOUND_COUNT,
                            audio->entities[type]);
        scriptClose(loader->script);
        present++;
    }
    if (valid && scriptFieldCount(loader->script) != present) {
        valid = loaderFail(loader, "audio.types holds a name that is no entity type");
    }
    scriptClose(loader->script);
    return valid;
}

static bool readGame(Loader* loader, AudioDefinitions* audio) {
    if (!scriptHasField(loader->script, "game")) {
        return true;
    }
    if (!loaderOpenTable(loader, "audio", "game")) {
        return false;
    }
    bool valid = readChoices(loader, "audio.game", GAME_SOUND_NAMES, GAME_SOUND_COUNT, audio->game);
    scriptClose(loader->script);
    return valid;
}

static bool readMusic(Loader* loader, AudioDefinitions* audio) {
    if (!scriptHasField(loader->script, "music")) {
        return true;
    }
    if (!loaderOpenTable(loader, "audio", "music")) {
        return false;
    }
    uint32_t length = scriptLength(loader->script);
    bool valid = length <= AUDIO_MAX_MUSIC ||
                 loaderFail(loader, "audio.music lists more than %d pieces", AUDIO_MAX_MUSIC);
    for (uint32_t position = 1; valid && position <= length; position++) {
        MusicPiece* piece = &audio->music[position - 1];
        char place[64];
        snprintf(place, sizeof place, "audio.music[%u]", position);
        valid = scriptOpenElement(loader->script, position) ||
                loaderFail(loader, "%s must be a table", place);
        if (!valid) {
            break;
        }
        valid = loaderText(loader, place, "name", piece->name, sizeof piece->name) &&
                loaderText(loader, place, "file", piece->path, sizeof piece->path) &&
                checkPath(loader, place, "file", piece->path);
        scriptClose(loader->script);
        audio->musicCount = valid ? position : audio->musicCount;
    }
    scriptClose(loader->script);
    return valid;
}

/* Finds the number of the piece of music of the name, or returns false when there is none. */
static bool findPiece(const AudioDefinitions* audio, const char* name, uint8_t* piece) {
    for (uint32_t number = 0; number < audio->musicCount; number++) {
        if (strcmp(audio->music[number].name, name) == 0) {
            *piece = (uint8_t)number;
            return true;
        }
    }
    return false;
}

/* Reads the names of a level's pieces, whose table music is the innermost open table's field. */
static bool readLevelPieces(Loader* loader, const char* place, const AudioDefinitions* audio,
                            BattleLevel* level) {
    if (!loaderOpenTable(loader, place, "music")) {
        return false;
    }
    uint32_t length = scriptLength(loader->script);
    bool valid =
        (length >= 1 && length <= AUDIO_MAX_VARIANTS) ||
        loaderFail(loader, "%s: music must list from 1 to %d pieces", place, AUDIO_MAX_VARIANTS);
    for (uint32_t position = 1; valid && position <= length; position++) {
        char name[AUDIO_NAME_CAPACITY];
        valid = (scriptReadElementText(loader->script, position, name, sizeof name) ==
                     SCRIPT_READ_FOUND &&
                 findPiece(audio, name, &level->pieces[position - 1])) ||
                loaderFail(loader, "%s: music must name pieces of audio.music", place);
    }
    level->pieceCount = valid ? length : 0;
    scriptClose(loader->script);
    return valid;
}

/*
 * Reads when a level after the calmest begins and ends: enter must exceed
 * the level before, and leave, half of enter unless given, may not exceed
 * enter, so a level is always left below where it is entered.
 */
static bool readLevelBounds(Loader* loader, const char* place, uint32_t ticksPerSecond,
                            float calmerEnter, BattleLevel* level) {
    Fixed enter = 0;
    Fixed linger = 0;
    if (!loaderPositive(loader, place, "enter", &enter) ||
        !loaderOptionalPositive(loader, place, "linger", DEFAULT_LINGER_SECONDS, &linger)) {
        return false;
    }
    Fixed leave = 0;
    if (!loaderOptionalPositive(loader, place, "leave", enter / 2, &leave)) {
        return false;
    }
    level->enter = floatOf(enter);
    level->leave = floatOf(leave);
    level->lingerTicks = loaderSecondsToTicks(linger, ticksPerSecond);
    if (level->enter <= calmerEnter) {
        return loaderFail(loader, "%s: enter must be greater than the calmer level's", place);
    }
    if (level->leave > level->enter) {
        return loaderFail(loader, "%s: leave may not be greater than enter", place);
    }
    return true;
}

/* Reads the levels of battle music, the calmest first, whose table is open. */
static bool readLevels(Loader* loader, const AudioDefinitions* audio, uint32_t ticksPerSecond,
                       BattleMusic* battle) {
    uint32_t length = scriptLength(loader->script);
    if (length < 2 || length > AUDIO_MAX_BATTLE_LEVELS) {
        return loaderFail(loader, "audio.battleMusic.levels must list from 2 to %d levels",
                          AUDIO_MAX_BATTLE_LEVELS);
    }
    bool valid = true;
    for (uint32_t position = 1; valid && position <= length; position++) {
        char place[64];
        snprintf(place, sizeof place, "audio.battleMusic.levels[%u]", position);
        if (!scriptOpenElement(loader->script, position)) {
            return loaderFail(loader, "%s must be a table", place);
        }
        BattleLevel* level = &battle->levels[position - 1];
        valid = readLevelPieces(loader, place, audio, level);
        if (valid && position == 1) {
            /* The calmest level plays whenever no fiercer one does, so it has no bounds. */
            valid = (!scriptHasField(loader->script, "enter") &&
                     !scriptHasField(loader->script, "leave")) ||
                    loaderFail(loader, "%s is the calmest level and has no enter or leave", place);
        } else if (valid) {
            float calmerEnter = position == 2 ? 0.0F : battle->levels[position - 2].enter;
            valid = readLevelBounds(loader, place, ticksPerSecond, calmerEnter, level);
        }
        scriptClose(loader->script);
    }
    battle->levelCount = valid ? length : 0;
    return valid;
}

/* Reads the optional battleMusic table, after the music whose pieces it names. */
static bool readBattleMusic(Loader* loader, const GameDefinitions* definitions,
                            AudioDefinitions* audio) {
    if (!scriptHasField(loader->script, "battleMusic")) {
        return true;
    }
    if (!loaderOpenTable(loader, "audio", "battleMusic")) {
        return false;
    }
    const char* place = "audio.battleMusic";
    Fixed attacked = 0;
    Fixed combat = 0;
    Fixed near = 0;
    Fixed halfLife = 0;
    bool valid =
        loaderOptionalPositive(loader, place, "attacked", DEFAULT_ATTACKED_POINTS, &attacked) &&
        loaderOptionalPositive(loader, place, "combat", DEFAULT_COMBAT_POINTS, &combat) &&
        loaderOptionalPositive(loader, place, "near", DEFAULT_NEAR_CELLS, &near) &&
        loaderOptionalPositive(loader, place, "halfLife", DEFAULT_HALF_LIFE_SECONDS, &halfLife) &&
        loaderOpenTable(loader, place, "levels");
    if (valid) {
        BattleMusic* battle = &audio->battle;
        battle->attackedPoints = floatOf(attacked);
        battle->combatPoints = floatOf(combat);
        battle->nearCells = floatOf(near);
        float halfLifeTicks = floatOf(halfLife) * (float)definitions->ticksPerSecond;
        battle->keepPerTick = powf(0.5F, 1.0F / halfLifeTicks);
        valid = readLevels(loader, audio, definitions->ticksPerSecond, battle);
        scriptClose(loader->script);
    }
    scriptClose(loader->script);
    return valid;
}

bool audioDefinitionsLoad(const ContentFolders* content, const GameDefinitions* definitions,
                          AudioDefinitions* audio, char* error, size_t errorCapacity) {
    memset(audio, 0, sizeof *audio);
    const char* gameFolder = contentFolderOf(content, "audio.lua");
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/audio.lua", gameFolder);
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        error[0] = '\0';
        return true;
    }
    fclose(file);
    Loader loader;
    if (!loaderBegin(&loader, error, errorCapacity)) {
        return false;
    }
    bool valid = loaderRun(&loader, gameFolder, "audio.lua") && loaderOpenGlobal(&loader, "audio");
    if (valid) {
        valid = readTypes(&loader, definitions, audio) && readGame(&loader, audio) &&
                readMusic(&loader, audio) && readBattleMusic(&loader, definitions, audio);
        scriptClose(loader.script);
    }
    loaderEnd(&loader);
    return valid;
}

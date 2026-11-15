#include "strategy/data/audioDefinitions.h"

#include "engine/data/loader.h"

#include <stdio.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1024,
};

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
                readMusic(&loader, audio);
        scriptClose(loader.script);
    }
    loaderEnd(&loader);
    return valid;
}

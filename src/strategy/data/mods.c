#include "strategy/data/mods.h"

#include "engine/data/loader.h"
#include "phantom/game.h"
#include "strategy/data/luaInterface.h"

#include <miniz.h>

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#endif

/*
 * The manifest of a mod is read in the same sandbox as every other data
 * file. Everything a mod brings is listed there, so the engine never has
 * to search a folder: it hashes exactly the files it will read.
 */

/* Writes the reason of a failure and returns false. */
static bool fail(char* error, size_t errorCapacity, const char* format, ...)
    __attribute__((format(printf, 3, 4)));

static bool fail(char* error, size_t errorCapacity, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(error, errorCapacity, format, arguments);
    va_end(arguments);
    return false;
}

/* Tells whether a name holds from 1 to 31 letters and digits. */
static bool isPlainName(const char* name) {
    size_t length = strlen(name);
    if (length == 0 || length >= MOD_NAME_CAPACITY) {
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

/* Tells whether a relative path stays inside the folder it is taken from. */
static bool staysInside(const char* path) {
    return path[0] != '\0' && path[0] != '/' && path[0] != '\\' && strstr(path, "..") == NULL &&
           strchr(path, ':') == NULL;
}

static bool fileExists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

/* Reads a whole file into memory that the caller frees, or returns NULL. */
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
    if (length >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)length + 1);
    }
    if (bytes != NULL && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
        free(bytes);
        bytes = NULL;
    }
    fclose(file);
    *size = bytes != NULL ? (size_t)length : 0;
    return bytes;
}

/* Reads one list of the manifest, which may be missing, into the entries. */
static bool readList(Loader* loader, const char* key, ModEntry* entries, uint32_t* count) {
    *count = 0;
    if (!scriptHasField(loader->script, key)) {
        return true;
    }
    if (!loaderOpenTable(loader, "mod", key)) {
        return false;
    }
    uint32_t length = scriptLength(loader->script);
    bool valid = length <= MOD_MAX_ENTRIES ||
                 loaderFail(loader, "mod: %s lists more than %d entries", key, MOD_MAX_ENTRIES);
    for (uint32_t position = 1; valid && position <= length; position++) {
        valid = scriptReadElementText(loader->script, position, entries[*count],
                                      MOD_FILE_CAPACITY) == SCRIPT_READ_FOUND ||
                loaderFail(loader, "mod: %s[%u] must be a name", key, position);
        if (valid) {
            (*count)++;
        }
    }
    scriptClose(loader->script);
    return valid;
}

/* The names of the mods that a mod requires, which the manifest lists. */
typedef struct Requirements {
    uint32_t count;
    ModEntry names[MOD_MAX_ENTRIES];
} Requirements;

/* Reads the version of the Lua interfaces that the mod needs, which may not be newer than ours. */
static bool readInterface(Loader* loader, Mod* mod) {
    int64_t version = 1;
    if (scriptHasField(loader->script, "interface") &&
        !loaderInteger(loader, "mod", "interface", 1, INT32_MAX, &version)) {
        return false;
    }
    if (version > LUA_INTERFACE_VERSION) {
        return loaderFail(loader,
                          "mod %s: it needs version %lld of the Lua interfaces, and this engine "
                          "has version %d",
                          mod->name, (long long)version, LUA_INTERFACE_VERSION);
    }
    return true;
}

static bool readManifest(const char* folder, Mod* mod, Requirements* requirements, char* error,
                         size_t errorCapacity) {
    Loader loader;
    bool valid = loaderBegin(&loader, error, errorCapacity) &&
                 loaderRun(&loader, folder, "mod.lua") && loaderOpenGlobal(&loader, "mod") &&
                 loaderText(&loader, "mod", "name", mod->name, sizeof mod->name) &&
                 loaderText(&loader, "mod", "version", mod->version, sizeof mod->version) &&
                 readInterface(&loader, mod) &&
                 readList(&loader, "requires", requirements->names, &requirements->count) &&
                 readList(&loader, "definitions", mod->definitions, &mod->definitionCount) &&
                 readList(&loader, "maps", mod->maps, &mod->mapCount) &&
                 readList(&loader, "opponents", mod->opponents, &mod->opponentCount) &&
                 readList(&loader, "behaviours", mod->behaviours, &mod->behaviourCount) &&
                 readList(&loader, "assets", mod->assets, &mod->assetCount);
    loaderEnd(&loader);
    return valid;
}

/* Checks the names and paths of the manifest, which must stay inside the mod's folder. */
static bool checkEntries(const Mod* mod, char* error, size_t errorCapacity) {
    if (!isPlainName(mod->name)) {
        return fail(error, errorCapacity, "mod %s: a mod's name holds 1 to 31 letters and digits",
                    mod->name);
    }
    for (uint32_t number = 0; number < mod->definitionCount; number++) {
        if (!staysInside(mod->definitions[number])) {
            return fail(error, errorCapacity, "mod %s: the file %s leaves the mod's folder",
                        mod->name, mod->definitions[number]);
        }
    }
    for (uint32_t number = 0; number < mod->behaviourCount; number++) {
        if (!staysInside(mod->behaviours[number])) {
            return fail(error, errorCapacity, "mod %s: the file %s leaves the mod's folder",
                        mod->name, mod->behaviours[number]);
        }
    }
    for (uint32_t number = 0; number < mod->assetCount; number++) {
        if (!staysInside(mod->assets[number])) {
            return fail(error, errorCapacity, "mod %s: the asset %s leaves the mod's folder",
                        mod->name, mod->assets[number]);
        }
    }
    for (uint32_t number = 0; number < mod->mapCount; number++) {
        if (!isPlainName(mod->maps[number])) {
            return fail(error, errorCapacity, "mod %s: the map name %s is not plain", mod->name,
                        mod->maps[number]);
        }
    }
    for (uint32_t number = 0; number < mod->opponentCount; number++) {
        if (!isPlainName(mod->opponents[number])) {
            return fail(error, errorCapacity, "mod %s: the opponent name %s is not plain",
                        mod->name, mod->opponents[number]);
        }
    }
    return true;
}

/* Hashes a file of the mod's folder, and tells whether it could be read. */
static bool hashFile(StateHash* hash, const char* folder, const char* name, bool required) {
    char path[MOD_PATH_CAPACITY * 2];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    size_t size = 0;
    uint8_t* bytes = readFile(path, &size);
    if (bytes == NULL) {
        stateHashUint32(hash, 0);
        return !required;
    }
    stateHashBytes(hash, name, strlen(name) + 1);
    stateHashUint64(hash, size);
    stateHashBytes(hash, bytes, size);
    free(bytes);
    return true;
}

/*
 * Hashes a map of the mod, its package or the files of its folder, and
 * adds the part of missions when it holds a mission.lua.
 */
static bool hashMap(StateHash* hash, Mod* mod, const char* name) {
    char file[MOD_FILE_CAPACITY * 2];
    snprintf(file, sizeof file, "maps/%s.phx", name);
    char path[MOD_PATH_CAPACITY * 2];
    snprintf(path, sizeof path, "%s/%s", mod->folder, file);
    if (fileExists(path)) {
        mz_zip_archive zip;
        memset(&zip, 0, sizeof zip);
        if (mz_zip_reader_init_file(&zip, path, 0)) {
            if (mz_zip_reader_locate_file(&zip, "mission.lua", NULL, 0) >= 0) {
                mod->parts |= PHANTOM_MOD_MISSIONS;
            }
            mz_zip_reader_end(&zip);
        }
        return hashFile(hash, mod->folder, file, true);
    }
    snprintf(file, sizeof file, "maps/%s/mission.lua", name);
    snprintf(path, sizeof path, "%s/%s", mod->folder, file);
    if (fileExists(path)) {
        mod->parts |= PHANTOM_MOD_MISSIONS;
    }
    char mapFile[MOD_FILE_CAPACITY * 2];
    snprintf(mapFile, sizeof mapFile, "maps/%s/map.lua", name);
    char terrainFile[MOD_FILE_CAPACITY * 2];
    snprintf(terrainFile, sizeof terrainFile, "maps/%s/terrain.bin", name);
    return hashFile(hash, mod->folder, mapFile, true) &&
           hashFile(hash, mod->folder, terrainFile, false) &&
           hashFile(hash, mod->folder, file, false);
}

/*
 * Hashes everything the mod brings that changes the game, finds the parts
 * it changes and checks that its assets are there; false names a missing
 * file.
 */
static bool examine(Mod* mod, char* error, size_t errorCapacity) {
    StateHash hash = stateHashBegin();
    bool found = hashFile(&hash, mod->folder, "mod.lua", true);
    for (uint32_t number = 0; found && number < mod->definitionCount; number++) {
        found = hashFile(&hash, mod->folder, mod->definitions[number], true);
    }
    for (uint32_t number = 0; found && number < mod->behaviourCount; number++) {
        char file[MOD_FILE_CAPACITY * 2];
        snprintf(file, sizeof file, "behaviours/%s", mod->behaviours[number]);
        found = hashFile(&hash, mod->folder, file, true);
    }
    for (uint32_t number = 0; found && number < mod->opponentCount; number++) {
        char file[MOD_FILE_CAPACITY * 2];
        snprintf(file, sizeof file, "opponents/%s.lua", mod->opponents[number]);
        found = hashFile(&hash, mod->folder, file, true);
    }
    for (uint32_t number = 0; found && number < mod->mapCount; number++) {
        found = hashMap(&hash, mod, mod->maps[number]);
    }
    for (uint32_t number = 0; found && number < mod->assetCount; number++) {
        char path[MOD_PATH_CAPACITY * 2];
        snprintf(path, sizeof path, "%s/%s", mod->folder, mod->assets[number]);
        struct stat status;
        found = stat(path, &status) == 0;
    }
    if (!found) {
        return fail(error, errorCapacity, "mod %s: a file that mod.lua lists is missing in %s",
                    mod->name, mod->folder);
    }
    mod->hash = hash.value;
    mod->parts |= (mod->definitionCount > 0 ? PHANTOM_MOD_DEFINITIONS : 0U) |
                  (mod->mapCount > 0 ? PHANTOM_MOD_MAPS : 0U) |
                  (mod->opponentCount > 0 ? PHANTOM_MOD_OPPONENTS : 0U) |
                  (mod->behaviourCount > 0 ? PHANTOM_MOD_BEHAVIOURS : 0U);
    return true;
}

/* Names the first part the mod changes that the game keeps closed, or returns NULL. */
static const char* closedPart(uint32_t parts, uint32_t allowed) {
    static const struct {
        uint32_t part;
        const char* name;
    } names[] = {
        {PHANTOM_MOD_DEFINITIONS, "definitions"}, {PHANTOM_MOD_MAPS, "maps"},
        {PHANTOM_MOD_MISSIONS, "missions"},       {PHANTOM_MOD_OPPONENTS, "computer opponents"},
        {PHANTOM_MOD_BEHAVIOURS, "behaviours"},
    };
    for (size_t number = 0; number < sizeof names / sizeof names[0]; number++) {
        if ((parts & names[number].part) && !(allowed & names[number].part)) {
            return names[number].name;
        }
    }
    return NULL;
}

/* Reads, checks and examines the mod in the folder. */
static bool readMod(const char* folder, Mod* mod, Requirements* requirements, char* error,
                    size_t errorCapacity) {
    *mod = (Mod){0};
    *requirements = (Requirements){0};
    if (strlen(folder) >= sizeof mod->folder) {
        return fail(error, errorCapacity, "the path of the mod %s is too long", folder);
    }
    snprintf(mod->folder, sizeof mod->folder, "%s", folder);
    return readManifest(folder, mod, requirements, error, errorCapacity) &&
           checkEntries(mod, error, errorCapacity) && examine(mod, error, errorCapacity);
}

/* Makes the folder and every folder above it that is missing. */
static bool makeFolders(const char* path) {
    char partial[MOD_PATH_CAPACITY * 2];
    size_t length = strlen(path);
    if (length >= sizeof partial) {
        return false;
    }
    for (size_t index = 1; index <= length; index++) {
        if (path[index] != '/' && path[index] != '\\' && path[index] != '\0') {
            continue;
        }
        memcpy(partial, path, index);
        partial[index] = '\0';
#ifdef _WIN32
        int made = _mkdir(partial);
#else
        int made = mkdir(partial, 0755);
#endif
        (void)made;
    }
    struct stat status;
    return stat(path, &status) == 0;
}

/* Writes one entry of the zip into the folder, after checking that it stays inside. */
static bool extractEntry(mz_zip_archive* zip, uint32_t index, const char* folder) {
    mz_zip_archive_file_stat entry;
    if (!mz_zip_reader_file_stat(zip, index, &entry) || !staysInside(entry.m_filename)) {
        return false;
    }
    char path[MOD_PATH_CAPACITY * 2];
    snprintf(path, sizeof path, "%s/%s", folder, entry.m_filename);
    if (mz_zip_reader_is_file_a_directory(zip, index)) {
        return makeFolders(path);
    }
    char parent[MOD_PATH_CAPACITY * 2];
    snprintf(parent, sizeof parent, "%s", path);
    char* slash = strrchr(parent, '/');
    if (slash != NULL) {
        *slash = '\0';
    }
    return makeFolders(parent) && mz_zip_reader_extract_to_file(zip, index, path, 0);
}

/*
 * Unpacks a .phm file into a folder of the unpack folder named by the
 * file's hash, unless an earlier run already did, and writes that folder.
 */
static bool unpack(const char* path, const char* unpackFolder, char* folder, size_t capacity,
                   char* error, size_t errorCapacity) {
    size_t size = 0;
    uint8_t* bytes = readFile(path, &size);
    if (bytes == NULL) {
        return fail(error, errorCapacity, "the mod %s cannot be read", path);
    }
    StateHash hash = stateHashBegin();
    stateHashBytes(&hash, bytes, size);
    snprintf(folder, capacity, "%s/%016llx", unpackFolder, (unsigned long long)hash.value);
    char manifest[MOD_PATH_CAPACITY * 2];
    snprintf(manifest, sizeof manifest, "%s/mod.lua", folder);
    bool unpacked = fileExists(manifest);
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!unpacked && mz_zip_reader_init_mem(&zip, bytes, size, 0)) {
        unpacked = makeFolders(folder);
        uint32_t count = mz_zip_reader_get_num_files(&zip);
        for (uint32_t index = 0; unpacked && index < count; index++) {
            unpacked = extractEntry(&zip, index, folder);
        }
        mz_zip_reader_end(&zip);
    }
    free(bytes);
    return unpacked ||
           fail(error, errorCapacity, "the mod %s cannot be unpacked into %s", path, unpackFolder);
}

static bool endsWith(const char* text, const char* ending) {
    size_t length = strlen(text);
    size_t endingLength = strlen(ending);
    return length >= endingLength && strcmp(text + length - endingLength, ending) == 0;
}

/* Checks that every mod the new one requires was loaded before it, and that its name is new. */
static bool checkOrder(const ModSet* mods, const Mod* mod, const Requirements* requirements,
                       char* error, size_t errorCapacity) {
    for (uint32_t earlier = 0; earlier < mods->count; earlier++) {
        if (strcmp(mods->mods[earlier].name, mod->name) == 0) {
            return fail(error, errorCapacity, "the mod %s is given twice", mod->name);
        }
    }
    for (uint32_t number = 0; number < requirements->count; number++) {
        bool found = false;
        for (uint32_t earlier = 0; earlier < mods->count; earlier++) {
            found |= strcmp(mods->mods[earlier].name, requirements->names[number]) == 0;
        }
        if (!found) {
            return fail(error, errorCapacity,
                        "the mod %s requires %s, which must be given before it", mod->name,
                        requirements->names[number]);
        }
    }
    return true;
}

bool modsLoad(ModSet* mods, const char* const* paths, uint32_t count, const char* unpackFolder,
              uint32_t allowedParts, char* error, size_t errorCapacity) {
    *mods = (ModSet){0};
    if (count > 0 && allowedParts == 0) {
        return fail(error, errorCapacity, "this game lets no mod change it");
    }
    if (count > MODS_MAX) {
        return fail(error, errorCapacity, "at most %d mods may be active", MODS_MAX);
    }
    for (uint32_t number = 0; number < count; number++) {
        char folder[MOD_PATH_CAPACITY];
        snprintf(folder, sizeof folder, "%s", paths[number]);
        if (endsWith(paths[number], ".phm") &&
            !unpack(paths[number], unpackFolder, folder, sizeof folder, error, errorCapacity)) {
            *mods = (ModSet){0};
            return false;
        }
        Mod* mod = &mods->mods[mods->count];
        Requirements requirements;
        if (!readMod(folder, mod, &requirements, error, errorCapacity) ||
            !checkOrder(mods, mod, &requirements, error, errorCapacity)) {
            *mods = (ModSet){0};
            return false;
        }
        const char* closed = closedPart(mod->parts, allowedParts);
        if (closed != NULL) {
            fail(error, errorCapacity, "the mod %s changes %s, which this game keeps closed",
                 mod->name, closed);
            *mods = (ModSet){0};
            return false;
        }
        mods->count++;
    }
    return true;
}

const char* modsMapSource(const ModSet* mods, const char* gameFolder, const char* mapName) {
    for (uint32_t number = mods != NULL ? mods->count : 0; number > 0; number--) {
        const Mod* mod = &mods->mods[number - 1];
        for (uint32_t map = 0; map < mod->mapCount; map++) {
            if (strcmp(mod->maps[map], mapName) == 0) {
                return mod->folder;
            }
        }
    }
    return gameFolder;
}

void modsOpponentPath(const ModSet* mods, const char* gameFolder, const char* name, char* path,
                      size_t capacity) {
    for (uint32_t number = mods != NULL ? mods->count : 0; number > 0; number--) {
        const Mod* mod = &mods->mods[number - 1];
        for (uint32_t opponent = 0; opponent < mod->opponentCount; opponent++) {
            if (strcmp(mod->opponents[opponent], name) == 0) {
                snprintf(path, capacity, "%s/opponents/%s.lua", mod->folder, name);
                return;
            }
        }
    }
    snprintf(path, capacity, "%s/opponents/%s.lua", gameFolder, name);
}

ContentFolders modsContent(const ModSet* mods, const char* gameFolder) {
    ContentFolders content = contentOfGame(gameFolder);
    for (uint32_t number = 0; mods != NULL && number < mods->count; number++) {
        content.folders[content.count++] = mods->mods[number].folder;
    }
    return content;
}

void modsHash(StateHash* hash, const ModSet* mods) {
    stateHashUint32(hash, mods->count);
    for (uint32_t number = 0; number < mods->count; number++) {
        const Mod* mod = &mods->mods[number];
        stateHashBytes(hash, mod->name, strlen(mod->name) + 1);
        stateHashBytes(hash, mod->version, strlen(mod->version) + 1);
        stateHashUint64(hash, mod->hash);
    }
}

/* Adds a file of the mod's folder to the zip under the same relative name, if it exists. */
static bool addFile(mz_zip_archive* zip, const char* folder, const char* name, bool required) {
    char path[MOD_PATH_CAPACITY * 2];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    size_t size = 0;
    uint8_t* bytes = readFile(path, &size);
    if (bytes == NULL) {
        return !required;
    }
    bool added = mz_zip_writer_add_mem(zip, name, bytes, size, MZ_BEST_COMPRESSION);
    free(bytes);
    return added;
}

/* Adds a file of the mod, or every file below a folder of it, to the zip. */
static bool addAsset(mz_zip_archive* zip, const char* folder, const char* relative) {
    char path[MOD_PATH_CAPACITY * 2];
    snprintf(path, sizeof path, "%s/%s", folder, relative);
    struct stat status;
    if (stat(path, &status) != 0) {
        return false;
    }
    if (!S_ISDIR(status.st_mode)) {
        return addFile(zip, folder, relative, true);
    }
    DIR* directory = opendir(path);
    if (directory == NULL) {
        return false;
    }
    bool added = true;
    for (struct dirent* entry = readdir(directory); entry != NULL && added;
         entry = readdir(directory)) {
        if (entry->d_name[0] == '.') {
            continue;
        }
        char inside[MOD_PATH_CAPACITY * 2];
        snprintf(inside, sizeof inside, "%s/%s", relative, entry->d_name);
        added = addAsset(zip, folder, inside);
    }
    closedir(directory);
    return added;
}

bool modsPack(const char* folder, const char* path, char* error, size_t errorCapacity) {
    Mod mod;
    Requirements requirements;
    if (!readMod(folder, &mod, &requirements, error, errorCapacity)) {
        return false;
    }
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_writer_init_file(&zip, path, 0)) {
        return fail(error, errorCapacity, "%s cannot be written", path);
    }
    bool packed = addFile(&zip, folder, "mod.lua", true);
    char file[MOD_FILE_CAPACITY * 2];
    for (uint32_t number = 0; packed && number < mod.definitionCount; number++) {
        packed = addFile(&zip, folder, mod.definitions[number], true);
    }
    for (uint32_t number = 0; packed && number < mod.behaviourCount; number++) {
        snprintf(file, sizeof file, "behaviours/%s", mod.behaviours[number]);
        packed = addFile(&zip, folder, file, true);
    }
    for (uint32_t number = 0; packed && number < mod.opponentCount; number++) {
        snprintf(file, sizeof file, "opponents/%s.lua", mod.opponents[number]);
        packed = addFile(&zip, folder, file, true);
    }
    for (uint32_t number = 0; packed && number < mod.mapCount; number++) {
        const char* const parts[] = {".phx", "/map.lua", "/terrain.bin", "/mission.lua"};
        for (size_t part = 0; packed && part < sizeof parts / sizeof parts[0]; part++) {
            snprintf(file, sizeof file, "maps/%s%s", mod.maps[number], parts[part]);
            packed = addFile(&zip, folder, file, false);
        }
    }
    for (uint32_t number = 0; packed && number < mod.assetCount; number++) {
        packed = addAsset(&zip, folder, mod.assets[number]);
    }
    packed = packed && mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);
    if (!packed) {
        remove(path);
        return fail(error, errorCapacity, "the mod in %s cannot be packed into %s", folder, path);
    }
    return true;
}

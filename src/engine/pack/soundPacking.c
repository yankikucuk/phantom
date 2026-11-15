#include "engine/pack/soundPacking.h"

#include "engine/core/stateHash.h"
#include "engine/sound/sound.h"

#include <opusenc.h>

#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#endif

enum {
    PATH_CAPACITY = 1024,
    /* Frames are handed to the encoder in blocks of twenty milliseconds. */
    ENCODE_BLOCK = SOUND_RATE / 50,
    MONO_BITRATE = 64000,
    STEREO_BITRATE = 128000,
};

static const char* const MANIFEST = "packed/sounds.txt";

/* A master found in the game folder, by its path inside the folder, with its checksum. */
typedef struct Master {
    char path[PATH_CAPACITY];
    uint64_t checksum;
} Master;

/* A growing list of masters. */
typedef struct MasterList {
    Master* masters;
    uint32_t count;
    uint32_t capacity;
} MasterList;

static bool fail(char* error, size_t errorCapacity, const char* format, const char* path) {
    snprintf(error, errorCapacity, format, path);
    return false;
}

static bool isMaster(const char* name) {
    size_t length = strlen(name);
    return (length > 5 && strcmp(name + length - 5, ".flac") == 0) ||
           (length > 4 && strcmp(name + length - 4, ".wav") == 0);
}

static bool isFolder(const char* path) {
    struct stat status;
    return stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

static bool addMaster(MasterList* list, const char* path) {
    if (list->count == list->capacity) {
        uint32_t capacity = list->capacity > 0 ? list->capacity * 2 : 64;
        Master* grown = realloc(list->masters, sizeof(Master) * capacity);
        if (grown == NULL) {
            return false;
        }
        list->masters = grown;
        list->capacity = capacity;
    }
    Master* master = &list->masters[list->count++];
    snprintf(master->path, sizeof master->path, "%s", path);
    master->checksum = 0;
    return true;
}

/* Collects the masters below the folder, given as a path inside the game folder, skipping packed/.
 */
static bool findMasters(const char* gameFolder, const char* inside, MasterList* list) {
    char folder[PATH_CAPACITY];
    snprintf(folder, sizeof folder, "%s%s%s", gameFolder, inside[0] != '\0' ? "/" : "", inside);
    DIR* directory = opendir(folder);
    if (directory == NULL) {
        return false;
    }
    bool found = true;
    for (struct dirent* entry = readdir(directory); entry != NULL && found;
         entry = readdir(directory)) {
        const char* name = entry->d_name;
        if (name[0] == '.' || strcmp(name, "packed") == 0) {
            continue;
        }
        char path[PATH_CAPACITY];
        snprintf(path, sizeof path, "%s%s%s", inside, inside[0] != '\0' ? "/" : "", name);
        char full[PATH_CAPACITY * 2];
        snprintf(full, sizeof full, "%s/%s", gameFolder, path);
        if (isFolder(full)) {
            found = findMasters(gameFolder, path, list);
        } else if (isMaster(name)) {
            found = addMaster(list, path);
        }
    }
    closedir(directory);
    return found;
}

static int comparePaths(const void* first, const void* second) {
    return strcmp(((const Master*)first)->path, ((const Master*)second)->path);
}

/*
 * Reads a whole file into memory that ends with a zero byte and that the
 * caller frees, or returns NULL when the file cannot be read.
 */
static char* readWholeFile(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    char* bytes = NULL;
    if (length >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        bytes = calloc((size_t)length + 1, 1);
    }
    if (bytes != NULL && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
        free(bytes);
        bytes = NULL;
    }
    fclose(file);
    *size = bytes != NULL ? (size_t)length : 0;
    return bytes;
}

/* Returns the checksum of a file's bytes, or false when it cannot be read. */
static bool checksumOfFile(const char* path, uint64_t* checksum) {
    size_t size = 0;
    char* bytes = readWholeFile(path, &size);
    if (bytes == NULL) {
        return false;
    }
    StateHash hash = stateHashBegin();
    stateHashBytes(&hash, bytes, size);
    *checksum = hash.value;
    free(bytes);
    return true;
}

/* Tells whether the last run's manifest lists the master with the same checksum. */
static bool wasPacked(const char* manifest, const Master* master) {
    char line[PATH_CAPACITY + 32];
    snprintf(line, sizeof line, "%016" PRIx64 " %s\n", master->checksum, master->path);
    return manifest != NULL && strstr(manifest, line) != NULL;
}

/* Reads the whole manifest of the last run into memory, or returns NULL when there is none. */
static char* readManifest(const char* gameFolder) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/%s", gameFolder, MANIFEST);
    size_t size = 0;
    return readWholeFile(path, &size);
}

static bool makeFolder(const char* path) {
#ifdef _WIN32
    int made = _mkdir(path);
#else
    int made = mkdir(path, 0755);
#endif
    return made == 0 || errno == EEXIST;
}

/* Creates every folder on the way to the file. */
static bool makeFoldersFor(const char* filePath) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s", filePath);
    for (char* separator = strchr(path + 1, '/'); separator != NULL;
         separator = strchr(separator + 1, '/')) {
        *separator = '\0';
        bool made = makeFolder(path);
        *separator = '/';
        if (!made) {
            return false;
        }
    }
    return true;
}

/* Writes the path of the Opus file of a master: in packed/, with the extension .opus. */
static void opusPathOf(const char* gameFolder, const char* masterPath, char* opusPath) {
    char stem[PATH_CAPACITY];
    snprintf(stem, sizeof stem, "%s", masterPath);
    char* extension = strrchr(stem, '.');
    if (extension != NULL) {
        *extension = '\0';
    }
    snprintf(opusPath, PATH_CAPACITY, "%s/packed/%s.opus", gameFolder, stem);
}

static bool encode(const Sound* sound, const char* opusPath) {
    int status = OPE_OK;
    OggOpusComments* comments = ope_comments_create();
    OggOpusEnc* encoder = comments == NULL
                              ? NULL
                              : ope_encoder_create_file(opusPath, comments, SOUND_RATE,
                                                        (int)sound->channels, 0, &status);
    bool written = encoder != NULL && status == OPE_OK;
    if (written) {
        int bitrate = sound->channels == 1 ? MONO_BITRATE : STEREO_BITRATE;
        written = ope_encoder_ctl(encoder, OPUS_SET_BITRATE(bitrate)) == OPE_OK;
    }
    for (uint32_t frame = 0; written && frame < sound->frameCount; frame += ENCODE_BLOCK) {
        uint32_t count =
            sound->frameCount - frame < ENCODE_BLOCK ? sound->frameCount - frame : ENCODE_BLOCK;
        written = ope_encoder_write_float(encoder, sound->samples + (size_t)frame * sound->channels,
                                          (int)count) == OPE_OK;
    }
    written = written && ope_encoder_drain(encoder) == OPE_OK;
    if (encoder != NULL) {
        ope_encoder_destroy(encoder);
    }
    if (comments != NULL) {
        ope_comments_destroy(comments);
    }
    return written;
}

/* Encodes one master into its Opus file. */
static bool packMaster(const char* gameFolder, const Master* master, char* error,
                       size_t errorCapacity) {
    char masterPath[PATH_CAPACITY * 2];
    snprintf(masterPath, sizeof masterPath, "%s/%s", gameFolder, master->path);
    Sound sound;
    if (!soundLoad(masterPath, &sound, error, errorCapacity)) {
        return false;
    }
    char opusPath[PATH_CAPACITY];
    opusPathOf(gameFolder, master->path, opusPath);
    bool written = makeFoldersFor(opusPath) && encode(&sound, opusPath);
    soundRelease(&sound);
    return written || fail(error, errorCapacity, "%s cannot be written", opusPath);
}

static bool writeManifest(const char* gameFolder, const MasterList* list) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/%s", gameFolder, MANIFEST);
    if (!makeFoldersFor(path)) {
        return false;
    }
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    for (uint32_t number = 0; number < list->count; number++) {
        fprintf(file, "%016" PRIx64 " %s\n", list->masters[number].checksum,
                list->masters[number].path);
    }
    return fclose(file) == 0;
}

/* Encodes the masters that changed, and returns false at the first that fails. */
static bool packChanged(const char* gameFolder, MasterList* list, SoundPackReport* report,
                        char* error, size_t errorCapacity) {
    char* manifest = readManifest(gameFolder);
    bool packed = true;
    for (uint32_t number = 0; packed && number < list->count; number++) {
        Master* master = &list->masters[number];
        char full[PATH_CAPACITY * 2];
        snprintf(full, sizeof full, "%s/%s", gameFolder, master->path);
        char opusPath[PATH_CAPACITY];
        opusPathOf(gameFolder, master->path, opusPath);
        FILE* existing = fopen(opusPath, "rb");
        if (existing != NULL) {
            fclose(existing);
        }
        packed = checksumOfFile(full, &master->checksum) ||
                 fail(error, errorCapacity, "%s cannot be read", full);
        if (packed && existing != NULL && wasPacked(manifest, master)) {
            report->skipped++;
        } else if (packed) {
            packed = packMaster(gameFolder, master, error, errorCapacity);
            report->encoded += packed;
        }
    }
    free(manifest);
    return packed;
}

bool soundPackGame(const char* gameFolder, SoundPackReport* report, char* error,
                   size_t errorCapacity) {
    *report = (SoundPackReport){0};
    MasterList list = {0};
    if (!findMasters(gameFolder, "", &list)) {
        free(list.masters);
        return fail(error, errorCapacity, "the folder %s cannot be searched", gameFolder);
    }
    qsort(list.masters, list.count, sizeof(Master), comparePaths);
    bool packed = packChanged(gameFolder, &list, report, error, errorCapacity);
    if (packed && !writeManifest(gameFolder, &list)) {
        packed = fail(error, errorCapacity, "%s/packed/sounds.txt cannot be written", gameFolder);
    }
    free(list.masters);
    return packed;
}

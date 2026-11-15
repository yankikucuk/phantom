#include "engine/save/saveFile.h"

#include "engine/core/byteStream.h"
#include "engine/core/stateHash.h"

#include "miniz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MAGIC_SIZE = 8,
    FILE_HEADER_SIZE = MAGIC_SIZE + 8,
    /* A section's start: the first version had no stored size. */
    FIRST_SECTION_HEADER_SIZE = 24,
    SECTION_HEADER_SIZE = 32,
    TEMPORARY_PATH_CAPACITY = 1100,
};

/* A saved game's sections hold at most this many bytes in all once unpacked. */
static const uint64_t LARGEST_UNPACKED = 1ULL << 31;

static const char MAGIC[MAGIC_SIZE] = {'P', 'H', 'A', 'N', 'T', 'O', 'M', 'S'};
static const char HEADER_TAG[4] = {'H', 'E', 'A', 'D'};

#ifndef PHANTOM_ENGINE_VERSION
#define PHANTOM_ENGINE_VERSION "unknown"
#endif

static bool fail(char* error, size_t errorCapacity, const char* message, const char* path) {
    snprintf(error, errorCapacity, "%s: %s", path, message);
    return false;
}

/*
 * The checksum of a section covers its tag and version as well as its
 * bytes, so a damaged version is caught rather than taken for a newer one.
 */
static uint64_t checksumOf(const char tag[4], uint32_t version, const uint8_t* bytes, size_t size) {
    StateHash hash = stateHashBegin();
    stateHashBytes(&hash, tag, 4);
    stateHashUint32(&hash, version);
    stateHashBytes(&hash, bytes, size);
    return hash.value;
}

static size_t thumbnailBytes(const SaveHeader* header) {
    return (size_t)header->thumbnailWidth * header->thumbnailHeight * 4;
}

static void writeHeader(ByteWriter* writer, const SaveHeader* header) {
    byteWriteText(writer, PHANTOM_ENGINE_VERSION);
    byteWriteText(writer, header->mapName);
    byteWriteNumber(writer, header->definitionsHash, 8);
    byteWriteNumber(writer, header->mapHash, 8);
    byteWriteNumber(writer, header->mission, 1);
    byteWriteNumber(writer, header->missionHash, 8);
    byteWriteNumber(writer, header->seed, 8);
    byteWriteNumber(writer, header->ticksPerSecond, 4);
    byteWriteNumber(writer, header->tick, 4);
    byteWriteNumber(writer, (uint64_t)header->savedAt, 8);
    bool hasThumbnail = header->thumbnail != NULL;
    byteWriteNumber(writer, hasThumbnail ? header->thumbnailWidth : 0, 2);
    byteWriteNumber(writer, hasThumbnail ? header->thumbnailHeight : 0, 2);
    if (hasThumbnail) {
        byteWrite(writer, header->thumbnail, thumbnailBytes(header));
    }
}

/* Reads the header section. Its thumbnail points into the reader's bytes. */
static bool readHeader(ByteReader* reader, SaveHeader* header) {
    *header = (SaveHeader){0};
    byteReadText(reader, header->engineVersion, sizeof header->engineVersion);
    byteReadText(reader, header->mapName, sizeof header->mapName);
    header->definitionsHash = byteReadNumber(reader, 8);
    header->mapHash = byteReadNumber(reader, 8);
    header->mission = byteReadNumber(reader, 1) != 0;
    header->missionHash = byteReadNumber(reader, 8);
    header->seed = byteReadNumber(reader, 8);
    header->ticksPerSecond = (uint32_t)byteReadNumber(reader, 4);
    header->tick = (uint32_t)byteReadNumber(reader, 4);
    header->savedAt = (int64_t)byteReadNumber(reader, 8);
    header->thumbnailWidth = (uint32_t)byteReadNumber(reader, 2);
    header->thumbnailHeight = (uint32_t)byteReadNumber(reader, 2);
    if (header->thumbnailWidth > SAVE_MAX_THUMBNAIL_EDGE ||
        header->thumbnailHeight > SAVE_MAX_THUMBNAIL_EDGE) {
        return false;
    }
    if (thumbnailBytes(header) > 0) {
        header->thumbnail = byteRead(reader, thumbnailBytes(header));
    }
    return !reader->broken && byteReaderRemaining(reader) == 0;
}

/*
 * Writes a section with its bytes compressed, or as they are when deflate
 * does not make them smaller. It returns false when memory runs out.
 */
static bool writeSection(ByteWriter* writer, const char tag[4], uint32_t version,
                         const uint8_t* bytes, size_t size) {
    mz_ulong packedSize = mz_compressBound((mz_ulong)size);
    uint8_t* packed = size > 0 ? malloc(packedSize) : NULL;
    bool compressed =
        packed != NULL &&
        mz_compress2(packed, &packedSize, bytes, (mz_ulong)size, MZ_DEFAULT_COMPRESSION) == MZ_OK &&
        packedSize < size;
    const uint8_t* stored = compressed ? packed : bytes;
    size_t storedSize = compressed ? (size_t)packedSize : size;
    byteWrite(writer, tag, 4);
    byteWriteNumber(writer, version, 4);
    byteWriteNumber(writer, size, 8);
    byteWriteNumber(writer, storedSize, 8);
    byteWriteNumber(writer, checksumOf(tag, version, bytes, size), 8);
    byteWrite(writer, stored, storedSize);
    free(packed);
    return size == 0 || packed != NULL;
}

/*
 * Replaces the file with the one under the temporary name. Renaming over
 * an existing file replaces it in one step on POSIX systems, while Windows
 * refuses to, so there the old file is removed first.
 */
static bool replaceFile(const char* temporaryPath, const char* path) {
#ifdef _WIN32
    remove(path);
#endif
    return rename(temporaryPath, path) == 0;
}

static bool writeFile(const char* path, const ByteWriter* writer) {
    FILE* file = fopen(path, "wb");
    if (file == NULL) {
        return false;
    }
    bool written = fwrite(writer->bytes, 1, writer->size, file) == writer->size;
    return fclose(file) == 0 && written;
}

bool saveFileWrite(const char* path, const SaveHeader* header, const SaveSection* sections,
                   uint32_t sectionCount, char* error, size_t errorCapacity) {
    if (sectionCount + 1 > SAVE_MAX_SECTIONS || header->thumbnailWidth > SAVE_MAX_THUMBNAIL_EDGE ||
        header->thumbnailHeight > SAVE_MAX_THUMBNAIL_EDGE) {
        return fail(error, errorCapacity,
                    "the saved game has too many sections or too large a thumbnail", path);
    }
    ByteWriter headerBytes = {0};
    writeHeader(&headerBytes, header);
    ByteWriter writer = {0};
    byteWrite(&writer, MAGIC, MAGIC_SIZE);
    byteWriteNumber(&writer, SAVE_FORMAT_VERSION, 4);
    byteWriteNumber(&writer, sectionCount + 1, 4);
    bool packed =
        writeSection(&writer, HEADER_TAG, SAVE_HEADER_VERSION, headerBytes.bytes, headerBytes.size);
    for (uint32_t number = 0; number < sectionCount; number++) {
        const SaveSection* section = &sections[number];
        packed &=
            writeSection(&writer, section->tag, section->version, section->bytes, section->size);
    }
    bool built = packed && !writer.failed && !headerBytes.failed;
    byteWriterRelease(&headerBytes);
    char temporaryPath[TEMPORARY_PATH_CAPACITY];
    int length = snprintf(temporaryPath, sizeof temporaryPath, "%s.part", path);
    bool written = built && length > 0 && (size_t)length < sizeof temporaryPath &&
                   writeFile(temporaryPath, &writer);
    byteWriterRelease(&writer);
    if (!built) {
        return fail(error, errorCapacity, "there is not enough memory to save the game", path);
    }
    if (!written || !replaceFile(temporaryPath, path)) {
        remove(temporaryPath);
        return fail(error, errorCapacity, "the saved game cannot be written", path);
    }
    return true;
}

/* Reads a whole file into memory that the caller frees, or returns NULL. */
static uint8_t* readWholeFile(const char* path, size_t* size) {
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

/*
 * Checks the start of the file and returns the number of its sections, or
 * zero, and writes the format's version.
 */
static uint32_t readFileHeader(ByteReader* reader, uint32_t* format, char* error,
                               size_t errorCapacity, const char* path) {
    const uint8_t* magic = byteRead(reader, MAGIC_SIZE);
    if (magic == NULL || memcmp(magic, MAGIC, MAGIC_SIZE) != 0) {
        fail(error, errorCapacity, "the file is not a saved game", path);
        return 0;
    }
    uint64_t version = byteReadNumber(reader, 4);
    uint64_t count = byteReadNumber(reader, 4);
    if (version > SAVE_FORMAT_VERSION) {
        fail(error, errorCapacity, "the saved game comes from a newer version of the engine", path);
        return 0;
    }
    if (reader->broken || version == 0 || count == 0 || count > SAVE_MAX_SECTIONS) {
        fail(error, errorCapacity, "the saved game is damaged", path);
        return 0;
    }
    *format = (uint32_t)version;
    return (uint32_t)count;
}

/* The fixed part that starts every section; the first format stores every section as it is. */
typedef struct SectionStart {
    char tag[4];
    uint32_t version;
    uint64_t size;
    uint64_t storedSize;
    uint64_t checksum;
} SectionStart;

static bool readSectionStart(ByteReader* reader, uint32_t format, SectionStart* start) {
    const uint8_t* tag = byteRead(reader, 4);
    start->version = (uint32_t)byteReadNumber(reader, 4);
    start->size = byteReadNumber(reader, 8);
    start->storedSize = format >= 2 ? byteReadNumber(reader, 8) : start->size;
    start->checksum = byteReadNumber(reader, 8);
    if (tag == NULL || reader->broken || start->storedSize > start->size ||
        start->size > LARGEST_UNPACKED) {
        return false;
    }
    memcpy(start->tag, tag, 4);
    return true;
}

/*
 * Unpacks a section's stored bytes into the place, which holds its size,
 * and checks its checksum; a section stored as it is is only checked.
 */
static bool unpackSection(const SectionStart* start, const uint8_t* stored, uint8_t* place) {
    if (start->storedSize == start->size) {
        memcpy(place, stored, (size_t)start->size);
    } else {
        mz_ulong unpacked = (mz_ulong)start->size;
        if (mz_uncompress(place, &unpacked, stored, (mz_ulong)start->storedSize) != MZ_OK ||
            unpacked != start->size) {
            return false;
        }
    }
    return checksumOf(start->tag, start->version, place, (size_t)start->size) == start->checksum;
}

/*
 * Reads the starts of every section to find how many bytes they unpack
 * to, and leaves the reader where it was. It returns false for a file
 * whose sections run past its end.
 */
static bool measureSections(ByteReader reader, uint32_t format, uint32_t count, uint64_t* total) {
    *total = 0;
    for (uint32_t number = 0; number < count; number++) {
        SectionStart start;
        if (!readSectionStart(&reader, format, &start) ||
            start.storedSize > byteReaderRemaining(&reader) ||
            byteRead(&reader, (size_t)start.storedSize) == NULL) {
            return false;
        }
        *total += start.size;
    }
    return *total <= LARGEST_UNPACKED;
}

/* Reads the next section, unpacked into the place, and checks its checksum. */
static bool readSection(ByteReader* reader, uint32_t format, uint8_t* place, SaveSection* section) {
    SectionStart start;
    if (!readSectionStart(reader, format, &start) ||
        start.storedSize > byteReaderRemaining(reader)) {
        return false;
    }
    memcpy(section->tag, start.tag, 4);
    section->version = start.version;
    section->size = (size_t)start.size;
    section->bytes = place;
    const uint8_t* stored = byteRead(reader, (size_t)start.storedSize);
    return stored != NULL && unpackSection(&start, stored, place);
}

/* The header must be the first section, so a list can read it alone. */
static bool readHeaderSection(const SaveSection* section, SaveHeader* header, char* error,
                              size_t errorCapacity, const char* path) {
    if (memcmp(section->tag, HEADER_TAG, 4) != 0) {
        return fail(error, errorCapacity, "the saved game is damaged", path);
    }
    if (section->version > SAVE_HEADER_VERSION) {
        return fail(error, errorCapacity, "the saved game comes from a newer version of the engine",
                    path);
    }
    ByteReader reader = byteReaderOf(section->bytes, section->size);
    if (section->version == 0 || !readHeader(&reader, header)) {
        return fail(error, errorCapacity, "the saved game is damaged", path);
    }
    return true;
}

/* Reads the sections of a file whose bytes are already in memory, which the file owns. */
static bool readLoadedFile(SaveFile* file, char* error, size_t errorCapacity, const char* path);

bool saveFileRead(const char* path, SaveFile* file, char* error, size_t errorCapacity) {
    *file = (SaveFile){0};
    file->bytes = readWholeFile(path, &file->size);
    if (file->bytes == NULL) {
        return fail(error, errorCapacity, "the saved game cannot be read", path);
    }
    return readLoadedFile(file, error, errorCapacity, path);
}

bool saveFileReadBytes(const uint8_t* bytes, size_t size, SaveFile* file, char* error,
                       size_t errorCapacity) {
    *file = (SaveFile){0};
    file->bytes = size > 0 ? malloc(size) : NULL;
    if (file->bytes == NULL) {
        return fail(error, errorCapacity, "the saved game cannot be read", "the replay's start");
    }
    memcpy(file->bytes, bytes, size);
    file->size = size;
    return readLoadedFile(file, error, errorCapacity, "the replay's start");
}

static bool readLoadedFile(SaveFile* file, char* error, size_t errorCapacity, const char* path) {
    ByteReader reader = byteReaderOf(file->bytes, file->size);
    uint32_t format = 0;
    uint32_t count = readFileHeader(&reader, &format, error, errorCapacity, path);
    if (count == 0) {
        saveFileRelease(file);
        return false;
    }
    uint64_t total = 0;
    bool valid = measureSections(reader, format, count, &total);
    file->unpacked = valid ? malloc(total > 0 ? (size_t)total : 1) : NULL;
    valid = file->unpacked != NULL;
    uint8_t* place = file->unpacked;
    for (uint32_t number = 0; valid && number < count; number++) {
        valid = readSection(&reader, format, place, &file->sections[number]);
        place += file->sections[number].size;
    }
    if (!valid || byteReaderRemaining(&reader) != 0) {
        saveFileRelease(file);
        return fail(error, errorCapacity, "the saved game is damaged", path);
    }
    if (!readHeaderSection(&file->sections[0], &file->header, error, errorCapacity, path)) {
        saveFileRelease(file);
        return false;
    }
    /* The header is kept apart, so the list of sections holds only the owners' sections. */
    file->sectionCount = count - 1;
    memmove(file->sections, file->sections + 1, sizeof(SaveSection) * file->sectionCount);
    return true;
}

/* Reads and unpacks the first section from a file whose start has been read already. */
static uint8_t* readFirstSection(FILE* stream, const SectionStart* start) {
    /* A header holds a few texts and numbers and a thumbnail of at most 512 by 512 pixels. */
    uint64_t largest = 4096 + 4ULL * SAVE_MAX_THUMBNAIL_EDGE * SAVE_MAX_THUMBNAIL_EDGE;
    if (start->size == 0 || start->size > largest) {
        return NULL;
    }
    uint8_t* stored = malloc((size_t)start->storedSize);
    uint8_t* bytes = malloc((size_t)start->size);
    bool read = stored != NULL && bytes != NULL &&
                fread(stored, 1, (size_t)start->storedSize, stream) == start->storedSize &&
                unpackSection(start, stored, bytes);
    free(stored);
    if (!read) {
        free(bytes);
        bytes = NULL;
    }
    return bytes;
}

bool saveFileReadHeader(const char* path, SaveHeader* header, char* error, size_t errorCapacity) {
    *header = (SaveHeader){0};
    FILE* stream = fopen(path, "rb");
    if (stream == NULL) {
        return fail(error, errorCapacity, "the saved game cannot be read", path);
    }
    uint8_t opening[FILE_HEADER_SIZE + SECTION_HEADER_SIZE];
    if (fread(opening, 1, FILE_HEADER_SIZE, stream) != FILE_HEADER_SIZE) {
        fclose(stream);
        return fail(error, errorCapacity, "the file is not a saved game", path);
    }
    ByteReader fileStart = byteReaderOf(opening, FILE_HEADER_SIZE);
    uint32_t format = 0;
    if (readFileHeader(&fileStart, &format, error, errorCapacity, path) == 0) {
        fclose(stream);
        return false;
    }
    size_t startSize = format >= 2 ? SECTION_HEADER_SIZE : FIRST_SECTION_HEADER_SIZE;
    SectionStart start;
    ByteReader reader = byteReaderOf(opening + FILE_HEADER_SIZE, startSize);
    bool started = fread(opening + FILE_HEADER_SIZE, 1, startSize, stream) == startSize &&
                   readSectionStart(&reader, format, &start);
    uint8_t* bytes = started ? readFirstSection(stream, &start) : NULL;
    fclose(stream);
    if (bytes == NULL) {
        return fail(error, errorCapacity, "the saved game is damaged", path);
    }
    SaveSection section = {.version = start.version, .bytes = bytes, .size = (size_t)start.size};
    memcpy(section.tag, start.tag, 4);
    bool valid = readHeaderSection(&section, header, error, errorCapacity, path);
    free(bytes);
    /* The thumbnail pointed into the freed bytes, and a list does not need it. */
    header->thumbnail = NULL;
    return valid;
}

const SaveSection* saveFileSection(const SaveFile* file, const char tag[4]) {
    for (uint32_t number = 0; number < file->sectionCount; number++) {
        if (memcmp(file->sections[number].tag, tag, 4) == 0) {
            return &file->sections[number];
        }
    }
    return NULL;
}

void saveFileRelease(SaveFile* file) {
    free(file->bytes);
    free(file->unpacked);
    *file = (SaveFile){0};
}

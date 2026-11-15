#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Saved games with the extension .phs, as fileFormats.md describes: a
 * binary file of sections, each with a tag, its own version and a
 * checksum. The header section comes first, so a list of saved games can
 * show it without reading the rest. The other sections hold the
 * simulation, the mission, the computer opponents and the interface, and
 * their owners write and read them; this module only stores them. All
 * numbers are little-endian.
 *
 *   file      "PHANTOMS", format version (u32), section count (u32)
 *   section   tag (4 bytes), version (u32), size (u64), stored size
 *             (u64), checksum (u64, FNV-1a over the tag, the version and
 *             the bytes), the stored bytes: the bytes compressed with
 *             zlib's deflate, or the bytes themselves when the stored size
 *             equals the size, as when deflate would not make them smaller
 *
 * The first version of the format stored every section's bytes as they
 * are, without the stored size; such files are read as before.
 *   header    engine version, map name, definitions hash (u64), map hash
 *             (u64), whether a mission runs (u8), mission hash (u64), seed
 *             (u64), ticks per second (u32), tick (u32), seconds since 1970
 *             when it was saved (i64), thumbnail width and height (u16
 *             each) and its pixels, rows of red, green, blue and alpha from
 *             the top
 *
 * Texts are their length as two bytes followed by their bytes. A file is
 * written under a temporary name and then renamed, so a failed save never
 * destroys the saved game it was meant to replace.
 */

enum {
    SAVE_FORMAT_VERSION = 2,
    SAVE_HEADER_VERSION = 1,
    SAVE_MAX_SECTIONS = 16,
    SAVE_TEXT_CAPACITY = 64,
    /* A thumbnail is at most this many pixels along each edge. */
    SAVE_MAX_THUMBNAIL_EDGE = 512,
    SAVE_ERROR_CAPACITY = 256,
};

/* What a saved game says about itself, which a list of saved games shows. */
typedef struct SaveHeader {
    /* The version of the engine that wrote the file, filled in when it is written. */
    char engineVersion[SAVE_TEXT_CAPACITY];
    char mapName[SAVE_TEXT_CAPACITY];
    uint64_t definitionsHash;
    uint64_t mapHash;
    bool mission;
    uint64_t missionHash;
    uint64_t seed;
    uint32_t ticksPerSecond;
    uint32_t tick;
    int64_t savedAt;
    uint32_t thumbnailWidth;
    uint32_t thumbnailHeight;
    /* The thumbnail's pixels, or NULL when it has none. A read file owns them. */
    const uint8_t* thumbnail;
} SaveHeader;

/* One section of a saved game, whose bytes belong to the caller or to the read file. */
typedef struct SaveSection {
    char tag[4];
    uint32_t version;
    const uint8_t* bytes;
    size_t size;
} SaveSection;

/*
 * A saved game read into memory. Its sections and thumbnail point into its
 * bytes, or, for compressed sections, into the bytes they were unpacked to.
 */
typedef struct SaveFile {
    uint8_t* bytes;
    size_t size;
    uint8_t* unpacked;
    SaveHeader header;
    uint32_t sectionCount;
    SaveSection sections[SAVE_MAX_SECTIONS];
} SaveFile;

/*
 * Writes a saved game with the header followed by the given sections. It
 * returns false and writes the reason into the error buffer when the file
 * cannot be written, and an older file of the same name is then kept.
 */
bool saveFileWrite(const char* path, const SaveHeader* header, const SaveSection* sections,
                   uint32_t sectionCount, char* error, size_t errorCapacity);

/*
 * Reads a whole saved game and checks the checksum of every section. It
 * returns false and writes the reason into the error buffer when the file
 * cannot be read, is not a saved game, comes from a newer format or is
 * damaged. The caller releases a read file with saveFileRelease.
 */
bool saveFileRead(const char* path, SaveFile* file, char* error, size_t errorCapacity);

/*
 * Reads a saved game from bytes in memory, as a replay that starts from a
 * saved game holds it; the file keeps a copy of the bytes, so the caller's
 * may go. It returns false and writes the reason as saveFileRead does.
 */
bool saveFileReadBytes(const uint8_t* bytes, size_t size, SaveFile* file, char* error,
                       size_t errorCapacity);

/*
 * Reads only the header of a saved game, which is what a list of saved
 * games needs, without its thumbnail. It returns false and writes the
 * reason when the header cannot be read.
 */
bool saveFileReadHeader(const char* path, SaveHeader* header, char* error, size_t errorCapacity);

/* Returns the section with the tag, or NULL when the file has none. */
const SaveSection* saveFileSection(const SaveFile* file, const char tag[4]);

/* Frees the memory of a read file. */
void saveFileRelease(SaveFile* file);

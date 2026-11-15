/*
 * Writes saved games and reads them back: the header with its thumbnail,
 * the sections in their order, and the header alone as a list of saved
 * games reads it. Damaged, truncated, foreign and newer files must be
 * refused with a reason, and a failed write must keep the older file.
 * Sections are compressed, so a repetitive one takes little room, and a
 * file of the first format, whose sections are stored as they are, still
 * reads.
 */

#include "engine/save/saveFile.h"
#include "check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* const PATH = PHANTOM_TEST_OUTPUT "/saveFileTest.phs";
static const char* const BROKEN_PATH = PHANTOM_TEST_OUTPUT "/saveFileBroken.phs";

static uint8_t thumbnail[4 * 3 * 2] = {1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12,
                                       13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24};
static const uint8_t SIMULATION[] = {10, 20, 30, 40, 50};
static const uint8_t MISSION[] = {7};

static SaveHeader sampleHeader(void) {
    SaveHeader header = {
        .mapName = "crossing",
        .definitionsHash = 0x1122334455667788ULL,
        .mapHash = 0x99,
        .mission = true,
        .missionHash = 0xabcdef,
        .seed = 2026,
        .ticksPerSecond = 30,
        .tick = 4500,
        .savedAt = 1794000000,
        .thumbnailWidth = 3,
        .thumbnailHeight = 2,
        .thumbnail = thumbnail,
    };
    return header;
}

static void writeSample(const char* path) {
    SaveHeader header = sampleHeader();
    SaveSection sections[] = {
        {{'S', 'I', 'M', 'U'}, 1, SIMULATION, sizeof SIMULATION},
        {{'M', 'I', 'S', 'S'}, 2, MISSION, sizeof MISSION},
        {{'E', 'M', 'P', 'T'}, 1, NULL, 0},
    };
    char error[SAVE_ERROR_CAPACITY];
    CHECK(saveFileWrite(path, &header, sections, 3, error, sizeof error));
}

static void checkHeader(const SaveHeader* header) {
    CHECK(strcmp(header->mapName, "crossing") == 0);
    CHECK(header->engineVersion[0] != '\0');
    CHECK(header->definitionsHash == 0x1122334455667788ULL && header->mapHash == 0x99);
    CHECK(header->mission && header->missionHash == 0xabcdef && header->seed == 2026);
    CHECK(header->ticksPerSecond == 30 && header->tick == 4500 && header->savedAt == 1794000000);
    CHECK(header->thumbnailWidth == 3 && header->thumbnailHeight == 2);
}

static void testRoundTrip(void) {
    writeSample(PATH);
    SaveFile file;
    char error[SAVE_ERROR_CAPACITY];
    CHECK(saveFileRead(PATH, &file, error, sizeof error));
    checkHeader(&file.header);
    CHECK(file.header.thumbnail != NULL);
    CHECK(memcmp(file.header.thumbnail, thumbnail, sizeof thumbnail) == 0);
    CHECK(file.sectionCount == 3);
    const SaveSection* simulation = saveFileSection(&file, "SIMU");
    CHECK(simulation != NULL && simulation->version == 1 && simulation->size == sizeof SIMULATION);
    CHECK(memcmp(simulation->bytes, SIMULATION, sizeof SIMULATION) == 0);
    const SaveSection* mission = saveFileSection(&file, "MISS");
    CHECK(mission != NULL && mission->version == 2 && mission->bytes[0] == 7);
    CHECK(saveFileSection(&file, "EMPT")->size == 0);
    CHECK(saveFileSection(&file, "NONE") == NULL);
    saveFileRelease(&file);

    SaveHeader header;
    CHECK(saveFileReadHeader(PATH, &header, error, sizeof error));
    checkHeader(&header);
    CHECK(header.thumbnail == NULL);
}

static uint8_t* readBytes(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    CHECK(file != NULL);
    fseek(file, 0, SEEK_END);
    *size = (size_t)ftell(file);
    fseek(file, 0, SEEK_SET);
    uint8_t* bytes = malloc(*size);
    CHECK(bytes != NULL && fread(bytes, 1, *size, file) == *size);
    fclose(file);
    return bytes;
}

static void writeBytes(const char* path, const uint8_t* bytes, size_t size) {
    FILE* file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(bytes, 1, size, file) == size);
    fclose(file);
}

/* Reads the broken copy and requires a refusal whose reason contains the text. */
static void expectRefusal(const char* reason) {
    SaveFile file;
    char error[SAVE_ERROR_CAPACITY] = "";
    bool read = saveFileRead(BROKEN_PATH, &file, error, sizeof error);
    if (read || strstr(error, reason) == NULL) {
        fprintf(stderr, "expected \"%s\", got \"%s\"\n", reason, error);
    }
    CHECK(!read && strstr(error, reason) != NULL);
    CHECK(file.bytes == NULL);
}

static void testRefusals(void) {
    size_t size = 0;
    uint8_t* original = readBytes(PATH, &size);
    /* The saved game is small and longer than its own start, which the changes below skip. */
    CHECK(original != NULL && size > 16 && size < (size_t)1024 * 1024);
    uint8_t* copy = malloc(size);
    CHECK(copy != NULL);
    /* A changed byte anywhere after the file's own start breaks a checksum or a size. */
    for (size_t offset = 16; offset < size; offset++) {
        memcpy(copy, original, size);
        copy[offset] ^= 0x40;
        writeBytes(BROKEN_PATH, copy, size);
        expectRefusal("damaged");
    }
    for (size_t length = 1; length < size; length++) {
        writeBytes(BROKEN_PATH, original, length);
        SaveFile file;
        char error[SAVE_ERROR_CAPACITY];
        CHECK(!saveFileRead(BROKEN_PATH, &file, error, sizeof error));
    }
    memcpy(copy, original, size);
    copy[8] = SAVE_FORMAT_VERSION + 1;
    writeBytes(BROKEN_PATH, copy, size);
    expectRefusal("newer version");
    memcpy(copy, original, size);
    copy[0] = 'X';
    writeBytes(BROKEN_PATH, copy, size);
    expectRefusal("not a saved game");
    remove(BROKEN_PATH);
    expectRefusal("cannot be read");
    free(copy);
    free(original);
}

/* A save into a folder that does not exist fails, and a failed save leaves the old file alone. */
static void testFailedWriteKeepsOldFile(void) {
    SaveHeader header = sampleHeader();
    char error[SAVE_ERROR_CAPACITY];
    CHECK(!saveFileWrite(PHANTOM_TEST_OUTPUT "/missing/folder.phs", &header, NULL, 0, error,
                         sizeof error));
    CHECK(strstr(error, "cannot be written") != NULL);
    header.thumbnailWidth = SAVE_MAX_THUMBNAIL_EDGE + 1;
    CHECK(!saveFileWrite(PATH, &header, NULL, 0, error, sizeof error));
    SaveFile file;
    CHECK(saveFileRead(PATH, &file, error, sizeof error));
    CHECK(file.sectionCount == 3);
    saveFileRelease(&file);
}

/* A section of the same byte over and over is stored in far fewer bytes than it holds. */
static void testCompression(void) {
    static uint8_t repetitive[256 * 1024];
    memset(repetitive, 7, sizeof repetitive);
    SaveHeader header = sampleHeader();
    SaveSection section = {{'R', 'E', 'P', 'T'}, 1, repetitive, sizeof repetitive};
    char error[SAVE_ERROR_CAPACITY];
    CHECK(saveFileWrite(PATH, &header, &section, 1, error, sizeof error));
    size_t size = 0;
    uint8_t* bytes = readBytes(PATH, &size);
    CHECK(size < sizeof repetitive / 50);
    free(bytes);
    SaveFile file;
    CHECK(saveFileRead(PATH, &file, error, sizeof error));
    const SaveSection* read = saveFileSection(&file, "REPT");
    CHECK(read != NULL && read->size == sizeof repetitive);
    CHECK(memcmp(read->bytes, repetitive, sizeof repetitive) == 0);
    saveFileRelease(&file);
}

/* A file of the first format, written before sections were compressed, reads as it did. */
static void testFirstFormat(void) {
    const char* path = PHANTOM_FIXTURE_FOLDER "/saves/version1.phs";
    SaveFile file;
    char error[SAVE_ERROR_CAPACITY];
    CHECK(saveFileRead(path, &file, error, sizeof error));
    checkHeader(&file.header);
    CHECK(memcmp(file.header.thumbnail, thumbnail, sizeof thumbnail) == 0);
    const SaveSection* simulation = saveFileSection(&file, "SIMU");
    CHECK(simulation != NULL && memcmp(simulation->bytes, SIMULATION, sizeof SIMULATION) == 0);
    saveFileRelease(&file);
    SaveHeader header;
    CHECK(saveFileReadHeader(path, &header, error, sizeof error));
    checkHeader(&header);
}

int main(void) {
    testRoundTrip();
    testFirstFormat();
    testRefusals();
    testFailedWriteKeepsOldFile();
    testCompression();
    return EXIT_SUCCESS;
}

#include "strategy/replay/replay.h"

#include <stdlib.h>
#include <string.h>

enum {
    MAGIC_SIZE = 8,
    /*
     * The fixed header holds the magic, six numbers, the mission's flag and
     * hash, and the length of the map name.
     */
    /* The header of the third version; the fourth adds a byte for the fog of war. */
    FIXED_HEADER_SIZE = MAGIC_SIZE + 4 + 4 + 8 + 8 + 8 + 4 + 1 + 8 + 2,
    RECORD_COMMANDS = 1,
    RECORD_HASH = 2,
    RECORD_END = 3,
    /* Every record starts with its kind and its tick. */
    RECORD_START_SIZE = 5,
};

static const char MAGIC[MAGIC_SIZE] = {'P', 'H', 'A', 'N', 'T', 'O', 'M', 'R'};

static void writeBytes(ReplayWriter* writer, const void* bytes, size_t count) {
    if (!writer->failed && fwrite(bytes, 1, count, writer->file) != count) {
        writer->failed = true;
    }
}

static void writeNumber(ReplayWriter* writer, uint64_t value, size_t byteCount) {
    uint8_t bytes[8];
    for (size_t index = 0; index < byteCount; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
    writeBytes(writer, bytes, byteCount);
}

bool replayWriterOpen(ReplayWriter* writer, const char* path, const ReplayHeader* header) {
    *writer = (ReplayWriter){.file = fopen(path, "wb")};
    if (writer->file == NULL) {
        return false;
    }
    size_t nameLength = strlen(header->mapName);
    if (nameLength >= REPLAY_MAP_NAME_CAPACITY) {
        nameLength = REPLAY_MAP_NAME_CAPACITY - 1;
    }
    writeBytes(writer, MAGIC, MAGIC_SIZE);
    writeNumber(writer, REPLAY_FORMAT_VERSION, 4);
    writeNumber(writer, header->ticksPerSecond, 4);
    writeNumber(writer, header->seed, 8);
    writeNumber(writer, header->definitionsHash, 8);
    writeNumber(writer, header->mapHash, 8);
    writeNumber(writer, header->hashInterval, 4);
    writeNumber(writer, header->mission, 1);
    writeNumber(writer, header->missionHash, 8);
    writeNumber(writer, header->fogOfWar, 1);
    writeNumber(writer, nameLength, 2);
    writeBytes(writer, header->mapName, nameLength);
    writeNumber(writer, header->startState != NULL ? header->startStateSize : 0, 4);
    if (header->startState != NULL) {
        writeBytes(writer, header->startState, header->startStateSize);
    }
    if (writer->failed) {
        /* Nothing is left open or half written for the caller to end. */
        fclose(writer->file);
        writer->file = NULL;
        remove(path);
        return false;
    }
    return true;
}

void replayWriteCommands(ReplayWriter* writer, uint32_t tick, const Command* commands,
                         uint32_t count) {
    writeNumber(writer, RECORD_COMMANDS, 1);
    writeNumber(writer, tick, 4);
    writeNumber(writer, count, 2);
    for (uint32_t index = 0; index < count; index++) {
        uint8_t encoded[COMMAND_MAX_ENCODED_SIZE];
        writeBytes(writer, encoded, commandEncode(&commands[index], encoded));
    }
}

void replayWriteHash(ReplayWriter* writer, uint32_t tick, uint64_t hash) {
    writeNumber(writer, RECORD_HASH, 1);
    writeNumber(writer, tick, 4);
    writeNumber(writer, hash, 8);
}

bool replayWriterClose(ReplayWriter* writer, uint32_t lastTick, uint64_t lastHash) {
    writeNumber(writer, RECORD_END, 1);
    writeNumber(writer, lastTick, 4);
    writeNumber(writer, lastHash, 8);
    bool closed = fclose(writer->file) == 0;
    writer->file = NULL;
    return closed && !writer->failed;
}

static uint64_t readNumber(const uint8_t* bytes, size_t byteCount) {
    uint64_t value = 0;
    for (size_t index = 0; index < byteCount; index++) {
        value |= (uint64_t)bytes[index] << (8 * index);
    }
    return value;
}

static uint8_t* loadFile(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    uint8_t* bytes = NULL;
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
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

static bool failOpen(ReplayReader* reader, char* error, size_t errorCapacity, const char* message) {
    snprintf(error, errorCapacity, "%s", message);
    replayReaderClose(reader);
    return false;
}

bool replayReaderOpen(ReplayReader* reader, const char* path, char* error, size_t errorCapacity) {
    *reader = (ReplayReader){0};
    reader->bytes = loadFile(path, &reader->size);
    if (reader->bytes == NULL) {
        return failOpen(reader, error, errorCapacity, "the replay cannot be read");
    }
    const uint8_t* bytes = reader->bytes;
    if (reader->size < FIXED_HEADER_SIZE || memcmp(bytes, MAGIC, MAGIC_SIZE) != 0) {
        return failOpen(reader, error, errorCapacity, "the file is not a replay");
    }
    uint64_t version = readNumber(bytes + 8, 4);
    if (version < 3 || version > REPLAY_FORMAT_VERSION) {
        return failOpen(reader, error, errorCapacity, "the replay has an unknown format version");
    }
    /* From the fourth version on, a byte before the map's name holds the fog of war. */
    size_t extra = version >= 4 ? 1 : 0;
    if (reader->size < FIXED_HEADER_SIZE + extra) {
        return failOpen(reader, error, errorCapacity, "the replay header is damaged");
    }
    ReplayHeader* header = &reader->header;
    header->ticksPerSecond = (uint32_t)readNumber(bytes + 12, 4);
    header->seed = readNumber(bytes + 16, 8);
    header->definitionsHash = readNumber(bytes + 24, 8);
    header->mapHash = readNumber(bytes + 32, 8);
    header->hashInterval = (uint32_t)readNumber(bytes + 40, 4);
    header->mission = bytes[44] != 0;
    header->missionHash = readNumber(bytes + 45, 8);
    header->fogOfWar = extra == 1 && bytes[53] != 0;
    header->heightsBlockSight = version >= 5;
    header->waitingUnitsWalk = version >= 7;
    size_t nameLength = (size_t)readNumber(bytes + 53 + extra, 2);
    size_t headerSize = FIXED_HEADER_SIZE + extra;
    if (nameLength >= REPLAY_MAP_NAME_CAPACITY || reader->size < headerSize + nameLength) {
        return failOpen(reader, error, errorCapacity, "the replay header is damaged");
    }
    memcpy(header->mapName, bytes + headerSize, nameLength);
    header->mapName[nameLength] = '\0';
    reader->offset = headerSize + nameLength;
    /* From the sixth version a replay may start from a saved game, whose bytes follow. */
    if (version >= 6) {
        if (reader->size - reader->offset < 4) {
            return failOpen(reader, error, errorCapacity, "the replay header is damaged");
        }
        uint64_t stateSize = readNumber(bytes + reader->offset, 4);
        reader->offset += 4;
        if (stateSize > reader->size - reader->offset) {
            return failOpen(reader, error, errorCapacity, "the replay header is damaged");
        }
        header->startState = stateSize > 0 ? bytes + reader->offset : NULL;
        header->startStateSize = (uint32_t)stateSize;
        reader->offset += (size_t)stateSize;
    }
    return true;
}

void replayReaderClose(ReplayReader* reader) {
    free(reader->bytes);
    *reader = (ReplayReader){0};
}

/* Tells whether the next record has the given kind and tick. */
static bool nextRecordIs(const ReplayReader* reader, uint8_t kind, uint32_t tick) {
    if (reader->ended || reader->broken || reader->size - reader->offset < RECORD_START_SIZE) {
        return false;
    }
    const uint8_t* record = reader->bytes + reader->offset;
    return record[0] == kind && readNumber(record + 1, 4) == tick;
}

uint32_t replayReadCommands(ReplayReader* reader, uint32_t tick, Command* commands,
                            uint32_t capacity) {
    if (!nextRecordIs(reader, RECORD_COMMANDS, tick)) {
        return 0;
    }
    size_t offset = reader->offset + RECORD_START_SIZE;
    if (reader->size - offset < 2) {
        reader->broken = true;
        return 0;
    }
    uint32_t count = (uint32_t)readNumber(reader->bytes + offset, 2);
    offset += 2;
    if (count > capacity) {
        reader->broken = true;
        return 0;
    }
    for (uint32_t index = 0; index < count; index++) {
        size_t used =
            commandDecode(reader->bytes + offset, reader->size - offset, &commands[index]);
        if (used == 0) {
            reader->broken = true;
            return 0;
        }
        offset += used;
    }
    reader->offset = offset;
    return count;
}

bool replayReadHash(ReplayReader* reader, uint32_t tick, uint64_t* hash) {
    bool isHash = nextRecordIs(reader, RECORD_HASH, tick);
    bool isEnd = nextRecordIs(reader, RECORD_END, tick);
    size_t recordSize = RECORD_START_SIZE + 8;
    if ((!isHash && !isEnd) || reader->size - reader->offset < recordSize) {
        return false;
    }
    *hash = readNumber(reader->bytes + reader->offset + RECORD_START_SIZE, 8);
    reader->offset += recordSize;
    reader->ended = isEnd;
    return true;
}

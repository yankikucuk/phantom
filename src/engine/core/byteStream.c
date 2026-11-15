#include "engine/core/byteStream.h"

#include <stdlib.h>
#include <string.h>

enum {
    FIRST_CAPACITY = 4096,
    MAX_TEXT_LENGTH = 65535,
};

void byteWrite(ByteWriter* writer, const void* bytes, size_t count) {
    if (writer->failed || count == 0) {
        return;
    }
    if (count > SIZE_MAX - writer->size) {
        writer->failed = true;
        return;
    }
    if (writer->size + count > writer->capacity) {
        size_t capacity = writer->capacity > 0 ? writer->capacity : FIRST_CAPACITY;
        while (capacity < writer->size + count) {
            capacity *= 2;
        }
        uint8_t* grown = realloc(writer->bytes, capacity);
        if (grown == NULL) {
            writer->failed = true;
            return;
        }
        writer->bytes = grown;
        writer->capacity = capacity;
    }
    memcpy(writer->bytes + writer->size, bytes, count);
    writer->size += count;
}

void byteWriteNumber(ByteWriter* writer, uint64_t value, size_t byteCount) {
    uint8_t bytes[8];
    for (size_t index = 0; index < byteCount; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
    byteWrite(writer, bytes, byteCount);
}

void byteWriteText(ByteWriter* writer, const char* text) {
    size_t length = strlen(text);
    if (length > MAX_TEXT_LENGTH) {
        writer->failed = true;
        return;
    }
    byteWriteNumber(writer, length, 2);
    byteWrite(writer, text, length);
}

void byteWriterRelease(ByteWriter* writer) {
    free(writer->bytes);
    *writer = (ByteWriter){0};
}

ByteReader byteReaderOf(const uint8_t* bytes, size_t size) {
    return (ByteReader){bytes, size, 0, false};
}

const uint8_t* byteRead(ByteReader* reader, size_t count) {
    if (reader->broken || count > reader->size - reader->offset) {
        reader->broken = true;
        return NULL;
    }
    const uint8_t* bytes = reader->bytes + reader->offset;
    reader->offset += count;
    return bytes;
}

uint64_t byteReadNumber(ByteReader* reader, size_t byteCount) {
    const uint8_t* bytes = byteRead(reader, byteCount);
    uint64_t value = 0;
    for (size_t index = 0; bytes != NULL && index < byteCount; index++) {
        value |= (uint64_t)bytes[index] << (8 * index);
    }
    return value;
}

void byteReadText(ByteReader* reader, char* buffer, size_t capacity) {
    size_t length = (size_t)byteReadNumber(reader, 2);
    const uint8_t* bytes = length < capacity ? byteRead(reader, length) : NULL;
    if (bytes == NULL) {
        reader->broken = true;
        buffer[0] = '\0';
        return;
    }
    memcpy(buffer, bytes, length);
    buffer[length] = '\0';
}

size_t byteReaderRemaining(const ByteReader* reader) {
    return reader->broken ? 0 : reader->size - reader->offset;
}

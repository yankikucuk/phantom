#include "engine/render/utf8.h"

#include <stdbool.h>

/* Tells whether a byte continues a sequence, which means that it looks like 10xxxxxx. */
static bool isContinuation(unsigned char byte) {
    return (byte & 0xC0) == 0x80;
}

/*
 * Returns how many bytes a sequence that starts with the byte has, the
 * smallest value it may encode and the bits of the first byte, or a length
 * of zero when the byte cannot start a sequence.
 */
static uint32_t sequenceLength(unsigned char first, uint32_t* smallest, uint32_t* value) {
    if (first < 0x80) {
        *value = first;
        *smallest = 0;
        return 1;
    }
    if ((first & 0xE0) == 0xC0) {
        *value = first & 0x1FU;
        *smallest = 0x80;
        return 2;
    }
    if ((first & 0xF0) == 0xE0) {
        *value = first & 0x0FU;
        *smallest = 0x800;
        return 3;
    }
    if ((first & 0xF8) == 0xF0) {
        *value = first & 0x07U;
        *smallest = 0x10000;
        return 4;
    }
    return 0;
}

uint32_t utf8Next(const char** cursor) {
    const unsigned char* bytes = (const unsigned char*)*cursor;
    if (bytes[0] == 0) {
        return 0;
    }
    uint32_t smallest = 0;
    uint32_t value = 0;
    uint32_t length = sequenceLength(bytes[0], &smallest, &value);
    for (uint32_t index = 1; index < length; index++) {
        /* A zero byte is not a continuation, so the loop never reads past the end. */
        if (!isContinuation(bytes[index])) {
            length = 0;
            break;
        }
        value = value << 6 | (bytes[index] & 0x3FU);
    }
    bool surrogate = value >= 0xD800 && value <= 0xDFFF;
    if (length == 0 || value < smallest || value > 0x10FFFF || surrogate) {
        *cursor += 1;
        return UTF8_REPLACEMENT;
    }
    *cursor += length;
    return value;
}

uint32_t utf8Length(const char* text) {
    uint32_t count = 0;
    while (utf8Next(&text) != 0) {
        count++;
    }
    return count;
}

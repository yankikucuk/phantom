#include "engine/core/stateHash.h"

/* The offset basis and prime that define 64-bit FNV-1a. */
static const uint64_t FNV_OFFSET_BASIS = 0xcbf29ce484222325ULL;
static const uint64_t FNV_PRIME = 0x100000001b3ULL;

StateHash stateHashBegin(void) {
    return (StateHash){FNV_OFFSET_BASIS};
}

void stateHashBytes(StateHash* hash, const void* bytes, size_t count) {
    const unsigned char* data = bytes;
    for (size_t position = 0; position < count; position++) {
        hash->value ^= data[position];
        hash->value *= FNV_PRIME;
    }
}

void stateHashUint32(StateHash* hash, uint32_t value) {
    unsigned char bytes[4];
    for (int position = 0; position < 4; position++) {
        bytes[position] = (unsigned char)(value >> (8 * position));
    }
    stateHashBytes(hash, bytes, sizeof bytes);
}

void stateHashUint64(StateHash* hash, uint64_t value) {
    stateHashUint32(hash, (uint32_t)value);
    stateHashUint32(hash, (uint32_t)(value >> 32));
}

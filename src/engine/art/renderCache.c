#include "engine/art/renderCache.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    READ_CHUNK = 65536,
    STAMP_CAPACITY = 64,
};

StateHash renderKeyBegin(void) {
    return stateHashBegin();
}

bool renderKeyAddFile(StateHash* key, const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    static unsigned char chunk[READ_CHUNK];
    uint64_t total = 0;
    for (;;) {
        size_t length = fread(chunk, 1, sizeof chunk, file);
        stateHashBytes(key, chunk, length);
        total += length;
        if (length < sizeof chunk) {
            break;
        }
    }
    bool complete = !ferror(file);
    fclose(file);
    /* The length ends each file, so moving bytes from one file to the next changes the key. */
    stateHashUint64(key, total);
    return complete;
}

void renderKeyAddNumber(StateHash* key, uint32_t number) {
    stateHashUint32(key, number);
}

void renderKeyAddText(StateHash* key, const char* text) {
    size_t length = strlen(text);
    stateHashBytes(key, text, length);
    stateHashUint64(key, length);
}

bool renderCacheIsCurrent(const char* stampPath, uint64_t key) {
    FILE* file = fopen(stampPath, "r");
    if (file == NULL) {
        return false;
    }
    char line[STAMP_CAPACITY] = {0};
    bool read = fgets(line, sizeof line, file) != NULL;
    fclose(file);
    char* end = NULL;
    unsigned long long stored = read ? strtoull(line, &end, 16) : 0;
    return read && end != line && (uint64_t)stored == key;
}

bool renderCacheStore(const char* stampPath, uint64_t key) {
    FILE* file = fopen(stampPath, "w");
    if (file == NULL) {
        return false;
    }
    bool written = fprintf(file, "%016" PRIx64 "\n", key) > 0;
    return fclose(file) == 0 && written;
}

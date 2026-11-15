#include "engine/render/blockTexture.h"

#include "miniz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HEADER_BYTES = 20,
};

static const uint8_t MAGIC[4] = {'P', 'B', 'C', '7'};

/* The largest texture this reads, which keeps a damaged size from asking for gigabytes. */
static const uint32_t LARGEST_EDGE = 16384;

size_t blockTextureSize(uint32_t width, uint32_t height) {
    return (size_t)(width / BLOCK_TEXTURE_EDGE) * (height / BLOCK_TEXTURE_EDGE) *
           BLOCK_TEXTURE_BLOCK_BYTES;
}

static void writeNumber(uint8_t* bytes, uint32_t value) {
    for (int byte = 0; byte < 4; byte++) {
        bytes[byte] = (uint8_t)(value >> (8 * byte));
    }
}

static uint32_t readNumber(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) |
           ((uint32_t)bytes[3] << 24);
}

static bool fitsBlocks(uint32_t width, uint32_t height) {
    return width > 0 && height > 0 && width % BLOCK_TEXTURE_EDGE == 0 &&
           height % BLOCK_TEXTURE_EDGE == 0 && width <= LARGEST_EDGE && height <= LARGEST_EDGE;
}

/* Reads the whole file, or returns NULL. */
static uint8_t* readFile(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    uint8_t* bytes = NULL;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length >= HEADER_BYTES && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)length);
        if (bytes != NULL && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(file);
    *size = (size_t)length;
    return bytes;
}

bool blockTextureRead(const char* path, BlockTexture* texture) {
    *texture = (BlockTexture){0};
    size_t size = 0;
    uint8_t* bytes = readFile(path, &size);
    if (bytes == NULL) {
        return false;
    }
    uint32_t width = readNumber(bytes + 8);
    uint32_t height = readNumber(bytes + 12);
    uint32_t compressed = readNumber(bytes + 16);
    bool valid = memcmp(bytes, MAGIC, sizeof MAGIC) == 0 &&
                 readNumber(bytes + 4) == BLOCK_TEXTURE_VERSION && fitsBlocks(width, height) &&
                 compressed == size - HEADER_BYTES;
    uint8_t* blocks = valid ? malloc(blockTextureSize(width, height)) : NULL;
    if (blocks != NULL) {
        mz_ulong unpacked = (mz_ulong)blockTextureSize(width, height);
        valid = mz_uncompress(blocks, &unpacked, bytes + HEADER_BYTES, compressed) == MZ_OK &&
                unpacked == blockTextureSize(width, height);
    }
    free(bytes);
    if (blocks == NULL || !valid) {
        free(blocks);
        return false;
    }
    *texture = (BlockTexture){width, height, blocks};
    return true;
}

bool blockTextureWrite(const char* path, const BlockTexture* texture) {
    if (!fitsBlocks(texture->width, texture->height)) {
        return false;
    }
    mz_ulong blockBytes = (mz_ulong)blockTextureSize(texture->width, texture->height);
    mz_ulong packedBytes = mz_compressBound(blockBytes);
    uint8_t* packed = malloc(HEADER_BYTES + packedBytes);
    if (packed == NULL) {
        return false;
    }
    bool written = mz_compress2(packed + HEADER_BYTES, &packedBytes, texture->blocks, blockBytes,
                                MZ_BEST_COMPRESSION) == MZ_OK;
    memcpy(packed, MAGIC, sizeof MAGIC);
    writeNumber(packed + 4, BLOCK_TEXTURE_VERSION);
    writeNumber(packed + 8, texture->width);
    writeNumber(packed + 12, texture->height);
    writeNumber(packed + 16, (uint32_t)packedBytes);
    FILE* file = written ? fopen(path, "wb") : NULL;
    if (file != NULL) {
        size_t total = HEADER_BYTES + packedBytes;
        written = fwrite(packed, 1, total, file) == total;
        written = fclose(file) == 0 && written;
    } else {
        written = false;
    }
    free(packed);
    return written;
}

void blockTextureRelease(BlockTexture* texture) {
    free(texture->blocks);
    *texture = (BlockTexture){0};
}

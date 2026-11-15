#include "engine/pack/texturePacking.h"

#include "engine/platform/graphics.h"

#include "bc7enc.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

enum {
    PIXEL_BYTES = 4,
    PATH_CAPACITY = 1024,
};

static const char* const VIEW_FOLDERS[] = {"front", "isometric"};

/* Copies the four by four pixels whose top left corner lies at the point. */
static void gatherBlock(const uint8_t* pixels, uint32_t width, uint32_t left, uint32_t top,
                        uint8_t block[BLOCK_TEXTURE_EDGE * BLOCK_TEXTURE_EDGE * PIXEL_BYTES]) {
    for (uint32_t row = 0; row < BLOCK_TEXTURE_EDGE; row++) {
        const uint8_t* source = pixels + ((size_t)(top + row) * width + left) * PIXEL_BYTES;
        memcpy(block + (size_t)row * BLOCK_TEXTURE_EDGE * PIXEL_BYTES, source,
               (size_t)BLOCK_TEXTURE_EDGE * PIXEL_BYTES);
    }
}

bool texturePackBc7(const uint8_t* pixels, uint32_t width, uint32_t height, BlockTexture* texture) {
    *texture = (BlockTexture){0};
    if (width == 0 || height == 0 || width % BLOCK_TEXTURE_EDGE != 0 ||
        height % BLOCK_TEXTURE_EDGE != 0) {
        return false;
    }
    uint8_t* blocks = malloc(blockTextureSize(width, height));
    if (blocks == NULL) {
        return false;
    }
    /* The encoder's tables are built once; doing it again changes nothing. */
    bc7enc_compress_block_init();
    bc7enc_compress_block_params params;
    bc7enc_compress_block_params_init(&params);
    uint8_t* output = blocks;
    for (uint32_t top = 0; top < height; top += BLOCK_TEXTURE_EDGE) {
        for (uint32_t left = 0; left < width; left += BLOCK_TEXTURE_EDGE) {
            uint8_t block[BLOCK_TEXTURE_EDGE * BLOCK_TEXTURE_EDGE * PIXEL_BYTES];
            gatherBlock(pixels, width, left, top, block);
            bc7enc_compress_block(output, block, &params);
            output += BLOCK_TEXTURE_BLOCK_BYTES;
        }
    }
    *texture = (BlockTexture){width, height, blocks};
    return true;
}

/* Tells whether the file of the first path is missing or older than that of the second. */
static bool isStale(const char* packedPath, const char* pagePath) {
    struct stat packed;
    struct stat page;
    if (stat(packedPath, &packed) != 0) {
        return true;
    }
    return stat(pagePath, &page) == 0 && page.st_mtime > packed.st_mtime;
}

/* Tells whether the file name is a page of a sprite sheet: a PNG file whose name holds "Page". */
static bool isPage(const char* name) {
    size_t length = strlen(name);
    return length > 4 && strcmp(name + length - 4, ".png") == 0 && strstr(name, "Page") != NULL;
}

/* Encodes the page and writes its .bc7z file; a page of an odd size is skipped. */
static bool packPage(const char* pagePath, const char* packedPath, TexturePackReport* report,
                     char* error, size_t errorCapacity) {
    GraphicsImage image;
    if (!graphicsLoadImage(pagePath, &image)) {
        snprintf(error, errorCapacity, "the page %s cannot be read", pagePath);
        return false;
    }
    BlockTexture texture;
    bool fits =
        texturePackBc7(image.pixels, (uint32_t)image.width, (uint32_t)image.height, &texture);
    graphicsFreeImage(&image);
    if (!fits) {
        report->skipped++;
        return true;
    }
    bool written = blockTextureWrite(packedPath, &texture);
    blockTextureRelease(&texture);
    if (!written) {
        snprintf(error, errorCapacity, "%s cannot be written", packedPath);
        return false;
    }
    report->encoded++;
    return true;
}

/* Packs the pages of one view's folder, which may be missing. */
static bool packFolder(const char* folder, TexturePackReport* report, char* error,
                       size_t errorCapacity) {
    DIR* directory = opendir(folder);
    if (directory == NULL) {
        return true;
    }
    bool valid = true;
    for (struct dirent* entry = readdir(directory); valid && entry != NULL;
         entry = readdir(directory)) {
        if (!isPage(entry->d_name)) {
            continue;
        }
        char pagePath[PATH_CAPACITY];
        char packedPath[PATH_CAPACITY];
        snprintf(pagePath, sizeof pagePath, "%s/%s", folder, entry->d_name);
        snprintf(packedPath, sizeof packedPath, "%s/%.*s.bc7z", folder,
                 (int)(strlen(entry->d_name) - 4), entry->d_name);
        if (!isStale(packedPath, pagePath)) {
            report->skipped++;
            continue;
        }
        valid = packPage(pagePath, packedPath, report, error, errorCapacity);
    }
    closedir(directory);
    return valid;
}

bool texturePackSprites(const char* gameFolder, TexturePackReport* report, char* error,
                        size_t errorCapacity) {
    *report = (TexturePackReport){0};
    for (size_t view = 0; view < sizeof VIEW_FOLDERS / sizeof VIEW_FOLDERS[0]; view++) {
        char folder[PATH_CAPACITY];
        snprintf(folder, sizeof folder, "%s/sprites/%s", gameFolder, VIEW_FOLDERS[view]);
        if (!packFolder(folder, report, error, errorCapacity)) {
            return false;
        }
    }
    return true;
}

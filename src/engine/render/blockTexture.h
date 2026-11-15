#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * A texture of BC7 blocks, which graphics cards sample directly at one
 * byte per pixel, a quarter of plain pixels. phantomPack writes such a
 * texture beside a page of a sprite sheet as a .bc7z file, and the game
 * loads it instead of the PNG page where the graphics card takes BC7. The
 * file holds, little-endian:
 *
 *   magic     the four bytes "PBC7"
 *   version   u32, 1
 *   width     u32, in pixels, a multiple of four
 *   height    u32, in pixels, a multiple of four
 *   size      u32, the bytes of the compressed blocks that follow
 *   blocks    the blocks, 16 bytes for every four by four pixels, row by
 *             row from the top, compressed with zlib's deflate
 *
 * The deflate makes the file about as small as the PNG page; the blocks
 * stay as they are in the graphics card's memory.
 */

enum {
    BLOCK_TEXTURE_VERSION = 1,
    /* A BC7 block covers four by four pixels in sixteen bytes. */
    BLOCK_TEXTURE_EDGE = 4,
    BLOCK_TEXTURE_BLOCK_BYTES = 16,
};

typedef struct BlockTexture {
    uint32_t width;
    uint32_t height;
    uint8_t* blocks;
} BlockTexture;

/* Returns the bytes of the blocks of a texture of the size, which must be multiples of four. */
size_t blockTextureSize(uint32_t width, uint32_t height);

/*
 * Reads a .bc7z file. It returns false when the file is missing, is no
 * such file, or is damaged. The caller releases the texture.
 */
bool blockTextureRead(const char* path, BlockTexture* texture);

/* Writes the texture as a .bc7z file. It returns false when that fails. */
bool blockTextureWrite(const char* path, const BlockTexture* texture);

/* Frees the blocks. */
void blockTextureRelease(BlockTexture* texture);

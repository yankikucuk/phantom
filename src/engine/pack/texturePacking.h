#pragma once

#include "engine/render/blockTexture.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Encodes pixels into BC7 blocks for blockTexture.h, with bc7enc's
 * perceptual weights, which keep the colours' brightness where the eye
 * looks. The pixels are four bytes each, red first, row by row from the
 * top, as the pages of sprite sheets hold them; premultiplied colours are
 * encoded as they are. It returns false when the size is not a multiple
 * of four or memory runs out. The caller releases the texture.
 */
bool texturePackBc7(const uint8_t* pixels, uint32_t width, uint32_t height, BlockTexture* texture);

/* What packing the sprite sheets of a game did. */
typedef struct TexturePackReport {
    uint32_t encoded;
    uint32_t skipped;
} TexturePackReport;

/*
 * Writes a .bc7z file beside every PNG page of the game folder's sprite
 * sheets, sprites/front and sprites/isometric, whose file is missing or
 * older than the page. A page whose size is no multiple of four is left
 * as PNG alone, which the game loads as before. It returns false and
 * writes the reason when a page cannot be read or a file written.
 */
bool texturePackSprites(const char* gameFolder, TexturePackReport* report, char* error,
                        size_t errorCapacity);

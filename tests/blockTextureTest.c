/*
 * Tests BC7 packing without a graphics card: pixels of a size in multiples
 * of four become sixteen bytes for every four by four of them, the blocks
 * survive a .bc7z file unchanged, odd sizes are refused, and a damaged or
 * foreign file is not read.
 */

#include "engine/render/blockTexture.h"
#include "check.h"
#include "engine/pack/texturePacking.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    WIDTH = 16,
    HEIGHT = 8,
};

static uint8_t pixels[WIDTH * HEIGHT * 4];

int main(void) {
    for (size_t pixel = 0; pixel < (size_t)WIDTH * HEIGHT; pixel++) {
        uint8_t* channels = pixels + pixel * 4;
        channels[0] = (uint8_t)(pixel * 7);
        channels[1] = (uint8_t)(255 - pixel);
        channels[2] = (uint8_t)(pixel % 16 * 16);
        channels[3] = 255;
    }
    BlockTexture texture;
    CHECK(texturePackBc7(pixels, WIDTH, HEIGHT, &texture));
    CHECK(texture.width == WIDTH && texture.height == HEIGHT);
    CHECK(blockTextureSize(WIDTH, HEIGHT) == (size_t)(WIDTH / 4) * (HEIGHT / 4) * 16);

    const char* path = PHANTOM_TEST_OUTPUT "/blocks.bc7z";
    CHECK(blockTextureWrite(path, &texture));
    BlockTexture read;
    CHECK(blockTextureRead(path, &read));
    CHECK(read.width == WIDTH && read.height == HEIGHT);
    CHECK(memcmp(read.blocks, texture.blocks, blockTextureSize(WIDTH, HEIGHT)) == 0);
    blockTextureRelease(&read);

    /* A file cut short, or one of another kind, is not read. */
    FILE* file = fopen(path, "r+b");
    CHECK(file != NULL);
    CHECK(fputs("NOPE", file) >= 0);
    fclose(file);
    CHECK(!blockTextureRead(path, &read));
    CHECK(!blockTextureRead(PHANTOM_TEST_OUTPUT "/missing.bc7z", &read));

    /* Sizes that are no multiple of four are refused. */
    BlockTexture odd;
    CHECK(!texturePackBc7(pixels, 6, 8, &odd));
    blockTextureRelease(&texture);
    return EXIT_SUCCESS;
}

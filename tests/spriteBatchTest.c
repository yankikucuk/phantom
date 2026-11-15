/*
 * Tests the sprite batch without a graphics card: a batch made for a few
 * quads grows when a frame needs more, keeping every quad and every run of
 * textures in order, as a whole map in view at once needs.
 */

#include "engine/render/spriteBatch.h"
#include "check.h"

#include <stdlib.h>

enum {
    FIRST_CAPACITY = 4,
    QUADS = 1000,
};

int main(void) {
    SpriteBatch batch;
    CHECK(spriteBatchCreate(&batch, FIRST_CAPACITY));
    /* Two textures stand for two atlases; only their addresses matter here. */
    static const char atlases[2] = {0};
    const GraphicsTexture* textures[2] = {(const GraphicsTexture*)&atlases[0],
                                          (const GraphicsTexture*)&atlases[1]};
    AtlasRegion whole = {0.0F, 0.0F, 1.0F, 1.0F};
    Color white = {255, 255, 255, 255};
    for (uint32_t quad = 0; quad < QUADS; quad++) {
        /* Every quad changes the atlas, so every quad starts a run of its own. */
        spriteBatchUseTextures(&batch, textures[quad % 2], textures[quad % 2]);
        spriteBatchAddRectangle(&batch, (float)quad, 0.0F, 1.0F, 1.0F, whole, white, white);
    }
    CHECK(batch.quadCount == QUADS && batch.drawCount == QUADS);
    CHECK(batch.capacity >= QUADS && batch.drawCapacity >= QUADS);
    for (uint32_t quad = 0; quad < QUADS; quad++) {
        CHECK(batch.draws[quad].firstQuad == quad && batch.draws[quad].quadCount == 1);
        CHECK(batch.draws[quad].colors == textures[quad % 2]);
        /* The first corner of each quad keeps the place it was given. */
        CHECK(batch.vertices[(size_t)quad * 4].x == (float)quad);
    }
    spriteBatchClear(&batch);
    CHECK(batch.quadCount == 0 && batch.drawCount == 0 && batch.capacity >= QUADS);
    spriteBatchDestroy(&batch);
    return EXIT_SUCCESS;
}

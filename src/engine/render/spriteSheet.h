#pragma once

#include "engine/data/view.h"
#include "engine/platform/graphics.h"
#include "engine/platform/platform.h"
#include "engine/render/spriteIndex.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The sprites of one camera view on the graphics card: the frame index
 * that phantomArt packed, and the colour and mask pages of every scale.
 * The renderer draws an entity from the sheet when its definition names a
 * sprite that the index holds, and falls back to the placeholder shapes
 * otherwise.
 */
typedef struct SpriteSheet {
    /* A sheet without an index draws nothing, and every entity uses its placeholder. */
    bool loaded;
    SpriteIndex index;
    GraphicsTexture* colors[SPRITE_INDEX_MAX_SCALES][SPRITE_INDEX_MAX_PAGES];
    GraphicsTexture* masks[SPRITE_INDEX_MAX_SCALES][SPRITE_INDEX_MAX_PAGES];
    /*
     * The surface directions and the light that glowing parts give off,
     * which lighting reads. A sheet packed without them has NULL here, and
     * its sprites face the viewer and do not glow.
     */
    GraphicsTexture* normals[SPRITE_INDEX_MAX_SCALES][SPRITE_INDEX_MAX_PAGES];
    GraphicsTexture* emissions[SPRITE_INDEX_MAX_SCALES][SPRITE_INDEX_MAX_PAGES];
} SpriteSheet;

/*
 * Loads the sheet of a view from <game>/sprites/<view>. A game without
 * that folder simply has no sprites, and so has an index made for another
 * pitch or cell size, which the function reports. It returns false only
 * when an index exists but is broken or its pages cannot be loaded. The
 * caller releases the sheet with spriteSheetRelease before the platform.
 */
bool spriteSheetLoad(SpriteSheet* sheet, Platform* platform, const char* gameFolder,
                     const ViewDefinition* view);

/* Releases the pages and the index. */
void spriteSheetRelease(SpriteSheet* sheet, Platform* platform);

/*
 * Returns the level whose scale is the smallest one that is still at least
 * the pixel scale, so frames are never stretched beyond their pixels, or
 * the largest level when the pixel scale exceeds every level.
 */
uint32_t spriteSheetPickLevel(const SpriteSheet* sheet, float pixelScale);

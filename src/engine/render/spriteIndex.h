#pragma once

#include "engine/core/angle.h"
#include "engine/data/names.h"
#include "engine/data/view.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The frame index of the sprites of one camera view, which the art tool
 * phantomArt writes beside the atlas pages it packs, as
 * <game>/sprites/<view>/index.lua. It lists every sprite with its facings,
 * parts and animations, and for every frame the rectangle in an atlas page
 * and the anchor, which is the point where the model's origin lies. It
 * also gives the selection bounds of every facing, projected from the
 * model's bounding box, and for a turning part whose pivot is not the
 * model's origin, where that pivot appears in every facing of the sprite.
 *
 * All pixel numbers are measured at the largest scale. The atlas of every
 * smaller scale has the same layout divided by the ratio of the scales,
 * and the packer aligns every rectangle so that the division is exact, so
 * the texture coordinates of a frame are the same at every scale.
 */

/*
 * Format 2 added the pivots of turning parts and the shadows of turning
 * parts, as docs/decisions/tenthMilestoneArt.md describes. An index of
 * format 1 still loads: its parts turn about the origin, and only its
 * first part has shadows.
 */
enum {
    SPRITE_INDEX_FORMAT = 2,
    SPRITE_INDEX_OLDEST_FORMAT = 1,
    SPRITE_INDEX_MAX_SCALES = 4,
    SPRITE_INDEX_MAX_PAGES = 8,
};

/* A frame's rectangle in an atlas page, and its anchor measured from the rectangle's corner. */
typedef struct SpriteImage {
    uint32_t page;
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    int32_t anchorX;
    int32_t anchorY;
} SpriteImage;

/* The selection box of one facing, measured from the anchor, with y growing downward. */
typedef struct SpriteBounds {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} SpriteBounds;

/*
 * Where a turning part's frames are anchored in one facing of the sprite,
 * measured in pixels at the largest scale from the sprite's anchor, with y
 * growing downward. It is the turning part's pivot as the camera of the
 * view sees it.
 */
typedef struct SpritePivot {
    int32_t x;
    int32_t y;
} SpritePivot;

/*
 * An animation's images run facing after facing, with all frames of a
 * facing together. The first part of a sprite, and every turning part,
 * also has a shadow for every image, laid out the same way.
 */
typedef struct SpriteAnimation {
    char name[DEFINITIONS_NAME_CAPACITY];
    uint32_t frameCount;
    uint32_t framesPerSecond;
    uint32_t firstImage;
    bool hasShadows;
    uint32_t firstShadow;
} SpriteAnimation;

/*
 * A part is drawn over the parts before it, and a turning part follows the
 * turret's angle. A turning part with pivots is anchored at the pivot of
 * the sprite's facing, one per facing from firstPivot; any other part is
 * anchored at the sprite's anchor.
 */
typedef struct SpritePart {
    char name[DEFINITIONS_NAME_CAPACITY];
    bool turns;
    uint32_t firstAnimation;
    uint32_t animationCount;
    bool hasPivots;
    uint32_t firstPivot;
} SpritePart;

typedef struct Sprite {
    char name[DEFINITIONS_NAME_CAPACITY];
    uint32_t facingCount;
    uint32_t firstBounds;
    uint32_t firstPart;
    uint32_t partCount;
} Sprite;

/*
 * The whole index. The lists of parts, animations, images and bounds are
 * shared by all sprites, which point into them by their first element and
 * count. The index owns the lists until spriteIndexRelease.
 */
typedef struct SpriteIndex {
    ViewProjection projection;
    uint32_t pitchDegrees;
    uint32_t pixelsPerCell;
    uint32_t scaleCount;
    /* The scales of the levels, from the largest down, each half of the one before. */
    uint32_t scales[SPRITE_INDEX_MAX_SCALES];
    uint32_t pageCount;
    uint32_t pageWidths[SPRITE_INDEX_MAX_PAGES];
    uint32_t pageHeights[SPRITE_INDEX_MAX_PAGES];
    uint32_t spriteCount;
    Sprite* sprites;
    uint32_t partCount;
    SpritePart* parts;
    uint32_t animationCount;
    SpriteAnimation* animations;
    uint32_t imageCount;
    SpriteImage* images;
    uint32_t boundsCount;
    SpriteBounds* bounds;
    uint32_t pivotCount;
    SpritePivot* pivots;
} SpriteIndex;

/*
 * Loads index.lua from the folder. It returns false and writes the reason
 * into the error buffer when the file is missing or malformed, or when an
 * image lies outside its page.
 */
bool spriteIndexLoad(const char* folder, SpriteIndex* index, char* error, size_t errorCapacity);

/*
 * Writes the index as index.lua into the folder, with a comment that names
 * the game. It returns false when the file cannot be written.
 */
bool spriteIndexWrite(const char* folder, const SpriteIndex* index, const char* gameTitle);

/* Frees the lists of the index. */
void spriteIndexRelease(SpriteIndex* index);

/* Returns the number of the sprite with the given name, or -1. */
int32_t spriteIndexFind(const SpriteIndex* index, const char* name);

/*
 * Returns the facing among facingCount evenly spaced facings that lies
 * closest to the angle. Facing 0 points east and the facings follow the
 * angle toward north, as the frames are rendered. An angle exactly between
 * two facings belongs to the later one.
 */
uint32_t spriteFacingIndex(Angle facing, uint32_t facingCount);

/*
 * Returns where the frames of a part are anchored when the sprite's first
 * part faces the angle, in pixels at the largest scale from the sprite's
 * anchor: the pivot of the facing closest to the angle for a turning part
 * that has pivots, and the anchor itself for every other part.
 */
SpritePivot spritePartPivot(const SpriteIndex* index, const Sprite* sprite, const SpritePart* part,
                            Angle facing);

/* Returns the file name of an atlas page, such as colorPage1Scale4.png, for a layer such as
 * "color". */
void spritePageFileName(const char* layer, uint32_t page, uint32_t scale, char* buffer,
                        size_t capacity);

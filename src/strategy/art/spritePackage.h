#pragma once

#include "strategy/art/recipe.h"
#include "strategy/simulation/definitions.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Packs the frames that tools/blender/renderSprites.py rendered into the
 * atlas pages and frame index of each camera view. The frames of a sprite
 * lie in <frames>/<sprite>/<view>, with a layout.txt that gives the render
 * size, the anchor and the selection bounds of every facing.
 *
 * Every frame is trimmed to the pixels it covers, with its edges moved out
 * to the alignment, so that the frame and its anchor stay whole numbers at
 * every smaller level. The packer places the frames with a gutter of one
 * alignment, and each level is made from the one above by averaging every
 * square of four pixels inside each frame alone, so no frame bleeds into
 * another. Colour and emissive layers are premultiplied and average plainly;
 * the mask and the normals are weighted by the colour's alpha, so that the
 * empty pixels around a frame do not fade its owner colour or its normals.
 *
 * A turning part has shadows of its own, and its layout lines give its
 * pivot in every facing, which the index keeps.
 *
 * The pages are written as uncompressed PNG files named like
 * colorPage1Scale4.png into <output>/<view>, together with index.lua.
 */

/* The largest frame, before trimming, must fit into a page of this width. */
enum {
    PACKAGE_PAGE_WIDTH = 2048,
    PACKAGE_PAGE_HEIGHT_LIMIT = 4096,
};

/*
 * The camera views that are rendered and packed. A game draws only its own
 * view, so the art tool works on that one unless it is asked for both. The
 * value zero stands for both views.
 */
typedef enum PackageViews {
    PACKAGE_BOTH_VIEWS = 0,
    PACKAGE_FRONT_VIEW,
    PACKAGE_ISOMETRIC_VIEW,
} PackageViews;

/* Tells whether the views include the one of the projection. */
bool packageIncludesView(PackageViews views, ViewProjection projection);

typedef struct PackageSettings {
    /* The folder that holds the rendered frames of every sprite. */
    const char* framesFolder;
    /* The folder that receives one folder of pages and an index per view. */
    const char* outputFolder;
    const char* gameTitle;
    ViewDefinition view;
    SpriteSettings sprites;
    /* The page width and height limit at the largest scale, normally the values above. */
    uint32_t pageWidth;
    uint32_t pageHeightLimit;
    /* The views to pack; the other view's pages and index are left as they are. */
    PackageViews views;
} PackageSettings;

/*
 * Packs the sprites of the recipes for the views that the settings name.
 * It returns false and writes the reason into the error buffer when a
 * frame is missing or malformed, the frames do not fit, or a file cannot
 * be written.
 */
bool packageSprites(const PackageSettings* settings, const Recipe* recipes, uint32_t recipeCount,
                    char* error, size_t errorCapacity);

/*
 * Returns the step in pixels at the largest scale in which frames are
 * trimmed and placed: four pixels at the smallest level, doubled for every
 * level above it. The renders put the anchor on a multiple of it.
 */
uint32_t packageAlignment(const SpriteSettings* sprites);

/* Creates a folder and every missing folder above it. It returns false when that fails. */
bool packageMakeFolders(const char* path);

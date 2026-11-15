#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Packs rectangles into atlas pages. The packer sorts the rectangles by
 * height, then by width, then by their order in the input, and lays them
 * out in rows from the top of a page, so the same input always gives the
 * same layout. Every rectangle keeps a gutter of empty pixels to every
 * other rectangle and to the page's edges, which stops the texture filter
 * from mixing neighbouring frames.
 *
 * The pages share one width. A page grows downward until the next row
 * would pass the height limit, and the following rectangles start a new
 * page. Each page's height is rounded up to the alignment.
 */

enum {
    PACKER_MAX_PAGES = 8,
};

typedef struct PackSettings {
    uint32_t pageWidth;
    uint32_t pageHeightLimit;
    uint32_t gutter;
    uint32_t alignment;
} PackSettings;

/* A rectangle's place in the atlas. A rectangle without area is not placed and gets page 0. */
typedef struct PackPlace {
    uint32_t page;
    uint32_t x;
    uint32_t y;
} PackPlace;

typedef struct PackLayout {
    uint32_t pageCount;
    uint32_t pageHeights[PACKER_MAX_PAGES];
} PackLayout;

/*
 * Places the rectangles given by their widths and heights and writes one
 * place per rectangle. It returns false when a rectangle is wider than a
 * page or taller than the height limit, when the rectangles need more than
 * PACKER_MAX_PAGES pages, or when memory runs out.
 */
bool packRectangles(const PackSettings* settings, const uint32_t* widths, const uint32_t* heights,
                    uint32_t count, PackPlace* places, PackLayout* layout);

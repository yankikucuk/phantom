#include "engine/art/packer.h"

#include <stdlib.h>

/* A rectangle as the sort sees it: its size and its position in the input. */
typedef struct SortEntry {
    uint32_t width;
    uint32_t height;
    uint32_t index;
} SortEntry;

/* Orders taller rectangles first, then wider ones, then the earlier ones of the input. */
static int compareEntries(const void* first, const void* second) {
    const SortEntry* a = first;
    const SortEntry* b = second;
    if (a->height != b->height) {
        return a->height > b->height ? -1 : 1;
    }
    if (a->width != b->width) {
        return a->width > b->width ? -1 : 1;
    }
    return a->index < b->index ? -1 : (a->index > b->index ? 1 : 0);
}

static uint32_t roundUp(uint32_t value, uint32_t step) {
    return (value + step - 1) / step * step;
}

/* The row being filled on the current page. */
typedef struct Row {
    uint32_t page;
    uint32_t top;
    uint32_t height;
    uint32_t nextX;
} Row;

/* Closes the current row and opens the next one below it, or on a new page when it would not fit.
 */
static bool startRow(const PackSettings* settings, Row* row, uint32_t height, PackLayout* layout) {
    uint32_t top = row->height > 0 ? row->top + row->height + settings->gutter : row->top;
    if (top + height + settings->gutter > settings->pageHeightLimit) {
        if (row->page + 1 >= PACKER_MAX_PAGES) {
            return false;
        }
        row->page++;
        layout->pageCount = row->page + 1;
        top = settings->gutter;
    }
    *row = (Row){.page = row->page, .top = top, .height = height, .nextX = settings->gutter};
    return true;
}

bool packRectangles(const PackSettings* settings, const uint32_t* widths, const uint32_t* heights,
                    uint32_t count, PackPlace* places, PackLayout* layout) {
    *layout = (PackLayout){.pageCount = 1};
    SortEntry* order = malloc(sizeof(SortEntry) * (count > 0 ? count : 1));
    if (order == NULL) {
        return false;
    }
    for (uint32_t index = 0; index < count; index++) {
        order[index] = (SortEntry){widths[index], heights[index], index};
        places[index] = (PackPlace){0};
    }
    qsort(order, count, sizeof(SortEntry), compareEntries);
    Row row = {.top = settings->gutter, .nextX = settings->gutter};
    bool packed = true;
    for (uint32_t position = 0; position < count && packed; position++) {
        uint32_t index = order[position].index;
        uint32_t width = order[position].width;
        uint32_t height = order[position].height;
        if (width == 0 || height == 0) {
            continue;
        }
        packed = width + 2 * settings->gutter <= settings->pageWidth &&
                 height + 2 * settings->gutter <= settings->pageHeightLimit;
        bool fitsRow =
            row.height > 0 && row.nextX + width + settings->gutter <= settings->pageWidth;
        if (packed && !fitsRow) {
            packed = startRow(settings, &row, height, layout);
        }
        if (packed) {
            places[index] = (PackPlace){row.page, row.nextX, row.top};
            row.nextX += width + settings->gutter;
            uint32_t bottom = roundUp(row.top + row.height + settings->gutter, settings->alignment);
            if (bottom > layout->pageHeights[row.page]) {
                layout->pageHeights[row.page] = bottom;
            }
        }
    }
    free(order);
    return packed;
}

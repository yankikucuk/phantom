#include "strategy/art/spritePackage.h"

#include "engine/art/packer.h"
#include "engine/platform/graphics.h"
#include "engine/render/spriteIndex.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

enum {
    PATH_CAPACITY = 512,
    LAYER_COUNT = 4,
    VIEW_COUNT = 2,
    BYTES_PER_PIXEL = 4,
    ALPHA = 3,
    /* Frames are trimmed and placed in steps of this many pixels at the smallest scale. */
    BASE_ALIGNMENT = 4,
    LINE_CAPACITY = 256,
    /* No number of a layout comes near this, so a larger one marks a broken file. */
    LAYOUT_LIMIT = 1 << 20,
};

/* The colour layer comes first, because the other layers are weighted by its alpha. */
static const char* const LAYER_NAMES[LAYER_COUNT] = {"color", "mask", "normal", "emissive"};
static const char* const LAYER_SUFFIXES[LAYER_COUNT] = {"Color", "Mask", "Normal", "Emissive"};
static const bool LAYER_WEIGHTED[LAYER_COUNT] = {false, true, true, false};
static const char* const VIEW_NAMES[VIEW_COUNT] = {"front", "isometric"};
static const ViewProjection VIEW_PROJECTIONS[VIEW_COUNT] = {VIEW_FRONT, VIEW_ISOMETRIC};

/* A frame to pack: the stem of its files, whether it is a shadow, and the part of the render it
 * keeps. */
typedef struct PackFrame {
    char stem[PATH_CAPACITY];
    /* The number of the sprite, whose layout gives the render size and the anchor. */
    uint32_t sprite;
    bool isShadow;
    uint32_t left;
    uint32_t top;
    uint32_t width;
    uint32_t height;
} PackFrame;

/* The size and anchor that every render of a sprite shares in one view, from layout.txt. */
typedef struct RenderLayout {
    uint32_t width;
    uint32_t height;
    int32_t anchorX;
    int32_t anchorY;
} RenderLayout;

/* The work on one view. Every image of the index has the frame of the same number. */
typedef struct ViewPackage {
    const PackageSettings* settings;
    uint32_t view;
    uint32_t alignment;
    SpriteIndex index;
    PackFrame* frames;
    RenderLayout* layouts;
    char* error;
    size_t errorCapacity;
} ViewPackage;

static bool fail(ViewPackage* package, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(package->error, package->errorCapacity, format, arguments);
    va_end(arguments);
    return false;
}

uint32_t packageAlignment(const SpriteSettings* sprites) {
    /* The smallest level keeps steps of the base alignment, so each larger level doubles them. */
    uint32_t alignment = BASE_ALIGNMENT;
    for (uint32_t level = 1; level < sprites->levelCount; level++) {
        alignment *= 2;
    }
    return alignment;
}

bool packageMakeFolders(const char* path) {
    char partial[PATH_CAPACITY];
    size_t length = strlen(path);
    if (length == 0 || length >= sizeof partial) {
        return false;
    }
    for (size_t end = 1; end <= length; end++) {
        if (end < length && path[end] != '/' && path[end] != '\\') {
            continue;
        }
        memcpy(partial, path, end);
        partial[end] = '\0';
#ifdef _WIN32
        int made = _mkdir(partial);
#else
        int made = mkdir(partial, 0755);
#endif
        if (made != 0 && errno != EEXIST) {
            return false;
        }
    }
    return true;
}

/* Counts the lists of the index, so that they can be taken in one piece each. */
static void countIndex(const Recipe* recipes, uint32_t recipeCount, SpriteIndex* index) {
    for (uint32_t number = 0; number < recipeCount; number++) {
        const Recipe* recipe = &recipes[number];
        index->spriteCount++;
        index->boundsCount += recipe->facingCount;
        for (uint32_t partNumber = 0; partNumber < recipe->partCount; partNumber++) {
            const RecipePart* part = &recipe->parts[partNumber];
            index->partCount++;
            for (uint32_t animation = 0; animation < part->animationCount; animation++) {
                uint32_t images = recipe->facingCount * part->animations[animation].frameCount;
                index->animationCount++;
                index->imageCount += recipePartHasShadows(recipe, partNumber) ? 2 * images : images;
            }
            index->pivotCount += recipePartHasPivot(part) ? recipe->facingCount : 0;
        }
    }
}

/* Takes a zeroed list, with room for at least one element so that an empty list is not NULL. */
static void* allocateList(uint32_t count, size_t itemSize) {
    return calloc(count > 0 ? count : 1, itemSize);
}

static bool allocateIndex(ViewPackage* package, uint32_t recipeCount) {
    SpriteIndex* index = &package->index;
    index->sprites = allocateList(index->spriteCount, sizeof(Sprite));
    index->parts = allocateList(index->partCount, sizeof(SpritePart));
    index->animations = allocateList(index->animationCount, sizeof(SpriteAnimation));
    index->images = allocateList(index->imageCount, sizeof(SpriteImage));
    index->bounds = allocateList(index->boundsCount, sizeof(SpriteBounds));
    index->pivots = allocateList(index->pivotCount, sizeof(SpritePivot));
    package->frames = allocateList(index->imageCount, sizeof(PackFrame));
    package->layouts = allocateList(recipeCount, sizeof(RenderLayout));
    return index->sprites != NULL && index->parts != NULL && index->animations != NULL &&
           index->images != NULL && index->bounds != NULL && index->pivots != NULL &&
           package->frames != NULL && package->layouts != NULL;
}

/*
 * Reads the next line of a layout, which must start with the word, and the
 * whole numbers that follow it.
 */
static bool readLayoutLine(FILE* file, const char* word, long* numbers, uint32_t count) {
    char line[LINE_CAPACITY];
    size_t length = strlen(word);
    if (fgets(line, sizeof line, file) == NULL || strncmp(line, word, length) != 0) {
        return false;
    }
    char* cursor = line + length;
    for (uint32_t number = 0; number < count; number++) {
        char* end = NULL;
        numbers[number] = strtol(cursor, &end, 10);
        if (end == cursor || numbers[number] < -LAYOUT_LIMIT || numbers[number] > LAYOUT_LIMIT) {
            return false;
        }
        cursor = end;
    }
    return true;
}

/*
 * Reads the pivots of the layout: for every part with a pivot, in the
 * order of the parts, one line per facing that names the part and the
 * facing.
 */
static bool readPivots(FILE* file, const Recipe* recipe, SpritePivot* pivots) {
    bool valid = true;
    for (uint32_t partNumber = 0; partNumber < recipe->partCount && valid; partNumber++) {
        if (!recipePartHasPivot(&recipe->parts[partNumber])) {
            continue;
        }
        for (uint32_t facing = 0; facing < recipe->facingCount && valid; facing++) {
            long numbers[4] = {0};
            valid = readLayoutLine(file, "pivot", numbers, 4) && numbers[0] == (long)partNumber &&
                    numbers[1] == (long)facing;
            *pivots++ = (SpritePivot){(int32_t)numbers[2], (int32_t)numbers[3]};
        }
    }
    return valid;
}

/*
 * Reads layout.txt of a sprite: the render size, the anchor, one box per
 * facing and the pivots of its turning parts.
 */
static bool readLayout(ViewPackage* package, const Recipe* recipe, RenderLayout* layout,
                       SpriteBounds* bounds, SpritePivot* pivots) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/%s/%s/layout.txt", package->settings->framesFolder,
             recipe->name, VIEW_NAMES[package->view]);
    FILE* file = fopen(path, "r");
    if (file == NULL) {
        return fail(package, "%s cannot be read; run phantomArt render first", path);
    }
    long size[2] = {0};
    long anchor[2] = {0};
    bool valid = readLayoutLine(file, "size", size, 2) &&
                 readLayoutLine(file, "anchor", anchor, 2) && size[0] > 0 && size[1] > 0;
    for (uint32_t facing = 0; facing < recipe->facingCount && valid; facing++) {
        long numbers[5] = {0};
        valid = readLayoutLine(file, "bounds", numbers, 5) && numbers[0] == (long)facing;
        bounds[facing] = (SpriteBounds){(int32_t)numbers[1], (int32_t)numbers[2],
                                        (int32_t)numbers[3], (int32_t)numbers[4]};
    }
    valid = valid && readPivots(file, recipe, pivots);
    fclose(file);
    *layout = (RenderLayout){(uint32_t)size[0], (uint32_t)size[1], (int32_t)anchor[0],
                             (int32_t)anchor[1]};
    /* The trim rounds a frame out to the alignment, which must stay within the render. */
    long alignment = (long)package->alignment;
    if (!valid || anchor[0] % alignment != 0 || anchor[1] % alignment != 0 ||
        size[0] % alignment != 0 || size[1] % alignment != 0) {
        return fail(package, "%s is malformed or its size or anchor is not aligned", path);
    }
    return true;
}

/* Lists the frames of one animation, facing after facing, as the index orders its images. */
static void listFrames(ViewPackage* package, uint32_t sprite, const Recipe* recipe,
                       const RecipePart* part, const RecipeAnimation* animation, uint32_t first,
                       bool isShadow) {
    for (uint32_t facing = 0; facing < recipe->facingCount; facing++) {
        for (uint32_t frame = 0; frame < animation->frameCount; frame++) {
            PackFrame* target = &package->frames[first + facing * animation->frameCount + frame];
            snprintf(target->stem, sizeof target->stem, "%s/%s/%s/%s/%s/facing%uFrame%u",
                     package->settings->framesFolder, recipe->name, VIEW_NAMES[package->view],
                     part->name, animation->name, facing, frame);
            target->sprite = sprite;
            target->isShadow = isShadow;
        }
    }
}

/* Fills the index's description of every sprite and the list of frames to pack. */
static bool describeSprites(ViewPackage* package, const Recipe* recipes, uint32_t recipeCount) {
    SpriteIndex* index = &package->index;
    uint32_t parts = 0;
    uint32_t animations = 0;
    uint32_t images = 0;
    uint32_t bounds = 0;
    uint32_t pivots = 0;
    for (uint32_t number = 0; number < recipeCount; number++) {
        const Recipe* recipe = &recipes[number];
        Sprite* sprite = &index->sprites[number];
        *sprite = (Sprite){.facingCount = recipe->facingCount,
                           .firstBounds = bounds,
                           .firstPart = parts,
                           .partCount = recipe->partCount};
        snprintf(sprite->name, sizeof sprite->name, "%s", recipe->name);
        if (!readLayout(package, recipe, &package->layouts[number], &index->bounds[bounds],
                        &index->pivots[pivots])) {
            return false;
        }
        bounds += recipe->facingCount;
        for (uint32_t partNumber = 0; partNumber < recipe->partCount; partNumber++) {
            const RecipePart* part = &recipe->parts[partNumber];
            SpritePart* target = &index->parts[parts++];
            bool hasShadows = recipePartHasShadows(recipe, partNumber);
            *target = (SpritePart){.turns = part->turns,
                                   .firstAnimation = animations,
                                   .animationCount = part->animationCount,
                                   .hasPivots = recipePartHasPivot(part),
                                   .firstPivot = pivots};
            snprintf(target->name, sizeof target->name, "%s", part->name);
            pivots += target->hasPivots ? recipe->facingCount : 0;
            for (uint32_t animationNumber = 0; animationNumber < part->animationCount;
                 animationNumber++) {
                const RecipeAnimation* source = &part->animations[animationNumber];
                SpriteAnimation* animation = &index->animations[animations++];
                uint32_t count = recipe->facingCount * source->frameCount;
                *animation = (SpriteAnimation){.frameCount = source->frameCount,
                                               .framesPerSecond = source->framesPerSecond,
                                               .firstImage = images,
                                               .hasShadows = hasShadows,
                                               .firstShadow = images + count};
                snprintf(animation->name, sizeof animation->name, "%s", source->name);
                listFrames(package, number, recipe, part, source, images, false);
                images += count;
                if (hasShadows) {
                    listFrames(package, number, recipe, part, source, images, true);
                    images += count;
                }
            }
        }
    }
    return true;
}

static bool loadLayer(ViewPackage* package, const PackFrame* frame, const char* suffix,
                      GraphicsImage* image) {
    char path[PATH_CAPACITY + 16];
    snprintf(path, sizeof path, "%s%s.png", frame->stem, suffix);
    if (!graphicsLoadImage(path, image)) {
        return fail(package, "the frame %s cannot be read", path);
    }
    return true;
}

static uint32_t alignDown(uint32_t value, uint32_t step) {
    return value / step * step;
}

static uint32_t alignUp(uint32_t value, uint32_t step) {
    return (value + step - 1) / step * step;
}

/*
 * Finds the pixels that a frame covers and keeps them with its edges moved
 * out to the alignment. A frame that covers nothing keeps no pixels.
 */
static void trimToCoverage(const GraphicsImage* image, uint32_t alignment, PackFrame* frame) {
    uint32_t left = (uint32_t)image->width;
    uint32_t top = (uint32_t)image->height;
    uint32_t right = 0;
    uint32_t bottom = 0;
    for (uint32_t y = 0; y < (uint32_t)image->height; y++) {
        const uint8_t* row = image->pixels + (size_t)y * (size_t)image->width * BYTES_PER_PIXEL;
        for (uint32_t x = 0; x < (uint32_t)image->width; x++) {
            if (row[x * BYTES_PER_PIXEL + ALPHA] == 0) {
                continue;
            }
            left = x < left ? x : left;
            top = y < top ? y : top;
            right = x + 1 > right ? x + 1 : right;
            bottom = y + 1 > bottom ? y + 1 : bottom;
        }
    }
    if (right == 0) {
        frame->left = frame->top = frame->width = frame->height = 0;
        return;
    }
    frame->left = alignDown(left, alignment);
    frame->top = alignDown(top, alignment);
    frame->width = alignUp(right, alignment) - frame->left;
    frame->height = alignUp(bottom, alignment) - frame->top;
}

/* Trims every frame and checks that its render has the size of its sprite's layout. */
static bool trimFrames(ViewPackage* package) {
    for (uint32_t image = 0; image < package->index.imageCount; image++) {
        PackFrame* frame = &package->frames[image];
        const RenderLayout* layout = &package->layouts[frame->sprite];
        GraphicsImage pixels;
        if (!loadLayer(package, frame, frame->isShadow ? "Shadow" : "Color", &pixels)) {
            return false;
        }
        bool fits =
            (uint32_t)pixels.width == layout->width && (uint32_t)pixels.height == layout->height;
        trimToCoverage(&pixels, package->alignment, frame);
        graphicsFreeImage(&pixels);
        if (!fits) {
            return fail(package, "the frame %s does not have the size of its layout", frame->stem);
        }
        package->index.images[image].anchorX = layout->anchorX - (int32_t)frame->left;
        package->index.images[image].anchorY = layout->anchorY - (int32_t)frame->top;
    }
    return true;
}

/* Places every frame on the pages and records its rectangle in the index. */
static bool placeFrames(ViewPackage* package) {
    SpriteIndex* index = &package->index;
    uint32_t* widths = malloc(sizeof(uint32_t) * index->imageCount);
    uint32_t* heights = malloc(sizeof(uint32_t) * index->imageCount);
    PackPlace* places = malloc(sizeof(PackPlace) * index->imageCount);
    bool placed = widths != NULL && heights != NULL && places != NULL;
    for (uint32_t image = 0; placed && image < index->imageCount; image++) {
        widths[image] = package->frames[image].width;
        heights[image] = package->frames[image].height;
    }
    PackSettings settings = {
        .pageWidth = package->settings->pageWidth,
        .pageHeightLimit = package->settings->pageHeightLimit,
        .gutter = package->alignment,
        .alignment = package->alignment,
    };
    PackLayout layout;
    placed = placed &&
             packRectangles(&settings, widths, heights, index->imageCount, places, &layout) &&
             layout.pageCount <= SPRITE_INDEX_MAX_PAGES;
    for (uint32_t image = 0; placed && image < index->imageCount; image++) {
        SpriteImage* target = &index->images[image];
        target->page = places[image].page;
        target->x = places[image].x;
        target->y = places[image].y;
        target->width = widths[image];
        target->height = heights[image];
    }
    if (placed) {
        index->pageCount = layout.pageCount;
        for (uint32_t page = 0; page < layout.pageCount; page++) {
            index->pageWidths[page] = package->settings->pageWidth;
            index->pageHeights[page] = layout.pageHeights[page];
        }
    }
    free(widths);
    free(heights);
    free(places);
    return placed || fail(package, "the frames of the %s view do not fit into %d pages",
                          VIEW_NAMES[package->view], SPRITE_INDEX_MAX_PAGES);
}

static bool createImage(GraphicsImage* image, uint32_t width, uint32_t height) {
    *image =
        (GraphicsImage){calloc((size_t)width * height, BYTES_PER_PIXEL), (int)width, (int)height};
    return image->pixels != NULL;
}

/* Copies the kept part of a frame's render into its place on the page. */
static void copyFrame(const GraphicsImage* source, const PackFrame* frame, const SpriteImage* place,
                      GraphicsImage* page) {
    size_t rowBytes = (size_t)frame->width * BYTES_PER_PIXEL;
    for (uint32_t row = 0; row < frame->height; row++) {
        const uint8_t* from =
            source->pixels +
            (((size_t)frame->top + row) * (size_t)source->width + frame->left) * BYTES_PER_PIXEL;
        uint8_t* to = page->pixels +
                      (((size_t)place->y + row) * (size_t)page->width + place->x) * BYTES_PER_PIXEL;
        memcpy(to, from, rowBytes);
    }
}

/* Fills the layers of a page at the largest scale. A shadow only has a colour layer. */
static bool fillPage(ViewPackage* package, uint32_t page, GraphicsImage layers[LAYER_COUNT]) {
    const SpriteIndex* index = &package->index;
    for (uint32_t image = 0; image < index->imageCount; image++) {
        const PackFrame* frame = &package->frames[image];
        const SpriteImage* place = &index->images[image];
        if (place->page != page || frame->width == 0) {
            continue;
        }
        uint32_t layerCount = frame->isShadow ? 1 : LAYER_COUNT;
        for (uint32_t layer = 0; layer < layerCount; layer++) {
            GraphicsImage source;
            const char* suffix = frame->isShadow ? "Shadow" : LAYER_SUFFIXES[layer];
            if (!loadLayer(package, frame, suffix, &source)) {
                return false;
            }
            /* The frame was trimmed on the colour layer, whose size is the layout's. */
            const RenderLayout* layout = &package->layouts[frame->sprite];
            if ((uint32_t)source.width != layout->width ||
                (uint32_t)source.height != layout->height) {
                graphicsFreeImage(&source);
                return fail(package, "the frame %s%s.png has another size than its layout",
                            frame->stem, suffix);
            }
            copyFrame(&source, frame, place, &layers[layer]);
            graphicsFreeImage(&source);
        }
    }
    return true;
}

/*
 * Averages one channel over a square of four pixels. With weights, each
 * pixel counts by the alpha of the colour layer at the same place.
 */
static uint8_t averageChannel(const uint8_t* corners[4], const uint8_t* weights[4],
                              uint32_t channel) {
    uint32_t sum = 0;
    uint32_t total = 0;
    for (int corner = 0; corner < 4; corner++) {
        uint32_t weight = weights != NULL ? weights[corner][ALPHA] : 1;
        sum += corners[corner][channel] * weight;
        total += weight;
    }
    return total == 0 ? 0 : (uint8_t)((sum + total / 2) / total);
}

/* Makes one frame's rectangle of the next smaller level from the level above. */
static void shrinkFrame(const GraphicsImage* source, const GraphicsImage* sourceColor,
                        bool weighted, const SpriteImage* place, uint32_t ratio,
                        GraphicsImage* target) {
    uint32_t left = place->x / ratio;
    uint32_t top = place->y / ratio;
    for (uint32_t y = top; y < top + place->height / ratio; y++) {
        for (uint32_t x = left; x < left + place->width / ratio; x++) {
            const uint8_t* corners[4];
            const uint8_t* weights[4];
            for (uint32_t corner = 0; corner < 4; corner++) {
                size_t row = 2 * (size_t)y + corner / 2;
                size_t column = 2 * (size_t)x + corner % 2;
                size_t offset = (row * (size_t)source->width + column) * BYTES_PER_PIXEL;
                corners[corner] = source->pixels + offset;
                weights[corner] = sourceColor->pixels + offset;
            }
            uint8_t* pixel =
                target->pixels + ((size_t)y * (size_t)target->width + x) * BYTES_PER_PIXEL;
            for (uint32_t channel = 0; channel < BYTES_PER_PIXEL; channel++) {
                bool useWeights = weighted && channel != ALPHA;
                pixel[channel] = averageChannel(corners, useWeights ? weights : NULL, channel);
            }
        }
    }
}

/* Writes the layers of one page at one scale. */
static bool writePage(ViewPackage* package, uint32_t page, uint32_t scale,
                      const GraphicsImage layers[LAYER_COUNT]) {
    for (uint32_t layer = 0; layer < LAYER_COUNT; layer++) {
        char name[64];
        char path[PATH_CAPACITY + 64];
        spritePageFileName(LAYER_NAMES[layer], page, scale, name, sizeof name);
        snprintf(path, sizeof path, "%s/%s/%s", package->settings->outputFolder,
                 VIEW_NAMES[package->view], name);
        if (!graphicsSaveImage(path, &layers[layer])) {
            return fail(package, "the page %s cannot be written", path);
        }
    }
    return true;
}

static void freeLayers(GraphicsImage layers[LAYER_COUNT]) {
    for (uint32_t layer = 0; layer < LAYER_COUNT; layer++) {
        graphicsFreeImage(&layers[layer]);
    }
}

/* Builds the next smaller level of a page from the level above, frame by frame. */
static bool shrinkPage(ViewPackage* package, uint32_t page, uint32_t ratio,
                       const GraphicsImage above[LAYER_COUNT], GraphicsImage below[LAYER_COUNT]) {
    const SpriteIndex* index = &package->index;
    for (uint32_t layer = 0; layer < LAYER_COUNT; layer++) {
        if (!createImage(&below[layer], index->pageWidths[page] / ratio,
                         index->pageHeights[page] / ratio)) {
            return fail(package, "there is not enough memory for the pages");
        }
    }
    for (uint32_t image = 0; image < index->imageCount; image++) {
        const SpriteImage* place = &index->images[image];
        if (place->page != page) {
            continue;
        }
        for (uint32_t layer = 0; layer < LAYER_COUNT; layer++) {
            shrinkFrame(&above[layer], &above[0], LAYER_WEIGHTED[layer], place, ratio,
                        &below[layer]);
        }
    }
    return true;
}

/* Fills one page at the largest scale, writes it, and shrinks and writes every smaller level. */
static bool composePage(ViewPackage* package, uint32_t page) {
    const SpriteIndex* index = &package->index;
    GraphicsImage above[LAYER_COUNT] = {0};
    bool ready = true;
    for (uint32_t layer = 0; layer < LAYER_COUNT && ready; layer++) {
        ready = createImage(&above[layer], index->pageWidths[page], index->pageHeights[page]);
    }
    ready = (ready || fail(package, "there is not enough memory for the pages")) &&
            fillPage(package, page, above) && writePage(package, page, index->scales[0], above);
    for (uint32_t level = 1; level < index->scaleCount && ready; level++) {
        GraphicsImage below[LAYER_COUNT] = {0};
        uint32_t ratio = index->scales[0] / index->scales[level];
        ready = shrinkPage(package, page, ratio, above, below) &&
                writePage(package, page, index->scales[level], below);
        freeLayers(above);
        memcpy(above, below, sizeof above);
    }
    freeLayers(above);
    return ready;
}

/* Removes the pages of earlier runs that this run no longer writes. */
static void removeStalePages(ViewPackage* package) {
    for (uint32_t page = package->index.pageCount; page < SPRITE_INDEX_MAX_PAGES; page++) {
        for (uint32_t level = 0; level < package->index.scaleCount; level++) {
            for (uint32_t layer = 0; layer < LAYER_COUNT; layer++) {
                char name[64];
                char path[PATH_CAPACITY + 64];
                spritePageFileName(LAYER_NAMES[layer], page, package->index.scales[level], name,
                                   sizeof name);
                snprintf(path, sizeof path, "%s/%s/%s", package->settings->outputFolder,
                         VIEW_NAMES[package->view], name);
                remove(path);
            }
        }
    }
}

static void describeView(ViewPackage* package) {
    const PackageSettings* settings = package->settings;
    SpriteIndex* index = &package->index;
    index->projection = VIEW_PROJECTIONS[package->view];
    index->pitchDegrees = settings->view.pitchDegrees;
    index->pixelsPerCell = settings->view.pixelsPerCell;
    index->scaleCount = settings->sprites.levelCount;
    for (uint32_t level = 0; level < index->scaleCount; level++) {
        index->scales[level] = settings->sprites.scale >> level;
    }
    package->alignment = packageAlignment(&settings->sprites);
}

static bool packageView(ViewPackage* package, const Recipe* recipes, uint32_t recipeCount) {
    describeView(package);
    countIndex(recipes, recipeCount, &package->index);
    char folder[PATH_CAPACITY];
    snprintf(folder, sizeof folder, "%s/%s", package->settings->outputFolder,
             VIEW_NAMES[package->view]);
    bool packed = (allocateIndex(package, recipeCount) ||
                   fail(package, "there is not enough memory for the index")) &&
                  describeSprites(package, recipes, recipeCount) && trimFrames(package) &&
                  placeFrames(package) &&
                  (packageMakeFolders(folder) || fail(package, "%s cannot be created", folder));
    for (uint32_t page = 0; packed && page < package->index.pageCount; page++) {
        packed = composePage(package, page);
    }
    if (packed) {
        removeStalePages(package);
        packed = spriteIndexWrite(folder, &package->index, package->settings->gameTitle) ||
                 fail(package, "the index in %s cannot be written", folder);
    }
    return packed;
}

bool packageIncludesView(PackageViews views, ViewProjection projection) {
    return views == PACKAGE_BOTH_VIEWS ||
           (views == PACKAGE_FRONT_VIEW) == (projection == VIEW_FRONT);
}

bool packageSprites(const PackageSettings* settings, const Recipe* recipes, uint32_t recipeCount,
                    char* error, size_t errorCapacity) {
    bool packed = true;
    for (uint32_t view = 0; view < VIEW_COUNT && packed; view++) {
        if (!packageIncludesView(settings->views, VIEW_PROJECTIONS[view])) {
            continue;
        }
        ViewPackage package = {
            .settings = settings,
            .view = view,
            .error = error,
            .errorCapacity = errorCapacity,
        };
        packed = packageView(&package, recipes, recipeCount);
        spriteIndexRelease(&package.index);
        free(package.frames);
        free(package.layouts);
    }
    return packed;
}

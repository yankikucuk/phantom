#include "engine/render/spriteIndex.h"

#include "engine/data/loader.h"
#include "engine/data/view.h"
#include "engine/script/script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PLACE_CAPACITY = 160,
    PATH_CAPACITY = 1024,
    IMAGE_NUMBERS = 7,
    BOUNDS_NUMBERS = 4,
    PIVOT_NUMBERS = 2,
    /* No coordinate of an atlas comes near this, so larger numbers mark a broken file. */
    COORDINATE_LIMIT = 1 << 20,
};

/*
 * Makes room for one more element in a list that grows by doubling. It
 * returns false when memory runs out, and the list stays as it was.
 */
static bool reserveOne(void** items, uint32_t count, uint32_t* capacity, size_t itemSize) {
    if (count < *capacity) {
        return true;
    }
    uint32_t larger = *capacity > 0 ? *capacity * 2 : 16;
    void* grown = realloc(*items, itemSize * larger);
    if (grown == NULL) {
        return false;
    }
    *items = grown;
    *capacity = larger;
    return true;
}

/* The capacities of the index's lists while it is being read. */
typedef struct Capacities {
    uint32_t sprites;
    uint32_t parts;
    uint32_t animations;
    uint32_t images;
    uint32_t bounds;
    uint32_t pivots;
} Capacities;

typedef struct Reader {
    Loader loader;
    SpriteIndex* index;
    Capacities capacities;
    /* The format of the file, which says which parts have shadows and pivots. */
    int64_t format;
} Reader;

/* Reads a list element that is itself a list of whole numbers within the coordinate limit. */
static bool readNumbers(Reader* reader, const char* place, uint32_t position, int64_t* numbers,
                        uint32_t count) {
    Script* script = reader->loader.script;
    bool valid = scriptOpenElement(script, position);
    if (valid) {
        valid = scriptLength(script) == count;
        for (uint32_t number = 0; number < count && valid; number++) {
            valid = scriptReadElementInteger(script, number + 1, &numbers[number]) ==
                        SCRIPT_READ_FOUND &&
                    numbers[number] > -COORDINATE_LIMIT && numbers[number] < COORDINATE_LIMIT;
        }
        scriptClose(script);
    }
    if (!valid) {
        return loaderFail(&reader->loader, "%s: entry %u must list %u whole numbers", place,
                          position, count);
    }
    return true;
}

/* Reads one image and checks that it lies inside its page. */
static bool readImage(Reader* reader, const char* place, uint32_t position) {
    SpriteIndex* index = reader->index;
    int64_t numbers[IMAGE_NUMBERS];
    if (!readNumbers(reader, place, position, numbers, IMAGE_NUMBERS) ||
        !reserveOne((void**)&index->images, index->imageCount, &reader->capacities.images,
                    sizeof(SpriteImage))) {
        return false;
    }
    bool inside = numbers[0] >= 1 && numbers[0] <= index->pageCount && numbers[1] >= 0 &&
                  numbers[2] >= 0 && numbers[3] >= 0 && numbers[4] >= 0;
    if (inside) {
        uint32_t page = (uint32_t)numbers[0] - 1;
        inside = numbers[1] + numbers[3] <= index->pageWidths[page] &&
                 numbers[2] + numbers[4] <= index->pageHeights[page];
    }
    if (!inside) {
        return loaderFail(&reader->loader, "%s: image %u lies outside its page", place, position);
    }
    index->images[index->imageCount++] = (SpriteImage){
        (uint32_t)numbers[0] - 1, (uint32_t)numbers[1], (uint32_t)numbers[2], (uint32_t)numbers[3],
        (uint32_t)numbers[4],     (int32_t)numbers[5],  (int32_t)numbers[6],
    };
    return true;
}

/* Reads a list of images that must hold exactly the expected number. */
static bool readImages(Reader* reader, const char* place, const char* key, uint32_t expected) {
    if (!loaderOpenTable(&reader->loader, place, key)) {
        return false;
    }
    bool valid = scriptLength(reader->loader.script) == expected;
    if (!valid) {
        loaderFail(&reader->loader, "%s: %s must list %u images", place, key, expected);
    }
    for (uint32_t position = 1; position <= expected && valid; position++) {
        valid = readImage(reader, place, position);
    }
    scriptClose(reader->loader.script);
    return valid;
}

/*
 * Reads one animation. In format 1 only the first part has shadows, which
 * it must have; from format 2 on, any animation may list them.
 */
static bool readAnimation(Reader* reader, const char* partPlace, uint32_t position,
                          uint32_t facingCount, bool isFirstPart) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (!reserveOne((void**)&index->animations, index->animationCount,
                    &reader->capacities.animations, sizeof(SpriteAnimation))) {
        return loaderFail(loader, "there is not enough memory for the sprite index");
    }
    bool withShadows = reader->format == SPRITE_INDEX_OLDEST_FORMAT
                           ? isFirstPart
                           : scriptHasField(loader->script, "shadows");
    SpriteAnimation* animation = &index->animations[index->animationCount++];
    *animation = (SpriteAnimation){.hasShadows = withShadows};
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "%s animation %u", partPlace, position);
    int64_t frames = 0;
    int64_t speed = 0;
    bool valid = loaderText(loader, place, "name", animation->name, sizeof animation->name) &&
                 loaderInteger(loader, place, "frames", 1, 256, &frames) &&
                 loaderInteger(loader, place, "framesPerSecond", 0, 1000, &speed);
    animation->frameCount = (uint32_t)frames;
    animation->framesPerSecond = (uint32_t)speed;
    uint32_t expected = facingCount * animation->frameCount;
    animation->firstImage = index->imageCount;
    valid = valid && readImages(reader, place, "images", expected);
    animation->firstShadow = index->imageCount;
    return valid && (!withShadows || readImages(reader, place, "shadows", expected));
}

/* Reads the pivots of a turning part, one per facing of its sprite, when the part lists them. */
static bool readPivots(Reader* reader, const char* place, uint32_t facingCount, SpritePart* part) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (reader->format == SPRITE_INDEX_OLDEST_FORMAT || !scriptHasField(loader->script, "pivots")) {
        return true;
    }
    if (!part->turns) {
        return loaderFail(loader, "%s: only a part that turns may have pivots", place);
    }
    if (!loaderOpenTable(loader, place, "pivots")) {
        return false;
    }
    part->hasPivots = true;
    part->firstPivot = index->pivotCount;
    bool valid = scriptLength(loader->script) == facingCount;
    if (!valid) {
        loaderFail(loader, "%s: pivots must list one point per facing", place);
    }
    for (uint32_t position = 1; position <= facingCount && valid; position++) {
        int64_t numbers[PIVOT_NUMBERS];
        valid = readNumbers(reader, place, position, numbers, PIVOT_NUMBERS) &&
                (reserveOne((void**)&index->pivots, index->pivotCount, &reader->capacities.pivots,
                            sizeof(SpritePivot)) ||
                 loaderFail(loader, "there is not enough memory for the sprite index"));
        if (valid) {
            index->pivots[index->pivotCount++] =
                (SpritePivot){(int32_t)numbers[0], (int32_t)numbers[1]};
        }
    }
    scriptClose(loader->script);
    return valid;
}

static bool readPart(Reader* reader, const char* spritePlace, uint32_t position,
                     uint32_t facingCount) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (!reserveOne((void**)&index->parts, index->partCount, &reader->capacities.parts,
                    sizeof(SpritePart))) {
        return loaderFail(loader, "there is not enough memory for the sprite index");
    }
    uint32_t partNumber = index->partCount++;
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "%s part %u", spritePlace, position);
    SpritePart part = {.firstAnimation = index->animationCount};
    bool valid = loaderText(loader, place, "name", part.name, sizeof part.name) &&
                 loaderOptionalBoolean(loader, place, "turns", false, &part.turns) &&
                 readPivots(reader, place, facingCount, &part) &&
                 loaderOpenTable(loader, place, "animations");
    if (!valid) {
        return false;
    }
    part.animationCount = scriptLength(loader->script);
    valid = part.animationCount > 0;
    for (uint32_t number = 1; number <= part.animationCount && valid; number++) {
        valid = scriptOpenElement(loader->script, number) ||
                loaderFail(loader, "%s: animation %u must be a table", place, number);
        if (valid) {
            valid = readAnimation(reader, place, number, facingCount, position == 1);
            scriptClose(loader->script);
        }
    }
    scriptClose(loader->script);
    index->parts[partNumber] = part;
    if (part.animationCount == 0) {
        return loaderFail(loader, "%s: animations must not be empty", place);
    }
    return valid;
}

static bool readBounds(Reader* reader, const char* place, uint32_t facingCount) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (!loaderOpenTable(loader, place, "bounds")) {
        return false;
    }
    bool valid = scriptLength(loader->script) == facingCount;
    if (!valid) {
        loaderFail(loader, "%s: bounds must list one box per facing", place);
    }
    for (uint32_t position = 1; position <= facingCount && valid; position++) {
        int64_t numbers[BOUNDS_NUMBERS];
        valid = readNumbers(reader, place, position, numbers, BOUNDS_NUMBERS) &&
                reserveOne((void**)&index->bounds, index->boundsCount, &reader->capacities.bounds,
                           sizeof(SpriteBounds));
        if (valid) {
            index->bounds[index->boundsCount++] = (SpriteBounds){
                (int32_t)numbers[0], (int32_t)numbers[1], (int32_t)numbers[2], (int32_t)numbers[3]};
        }
    }
    scriptClose(loader->script);
    return valid;
}

static bool readSprite(Reader* reader, uint32_t position) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (!reserveOne((void**)&index->sprites, index->spriteCount, &reader->capacities.sprites,
                    sizeof(Sprite))) {
        return loaderFail(loader, "there is not enough memory for the sprite index");
    }
    Sprite sprite = {.firstBounds = index->boundsCount, .firstPart = index->partCount};
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "sprite %u", position);
    int64_t facings = 0;
    bool valid = loaderText(loader, place, "name", sprite.name, sizeof sprite.name) &&
                 loaderInteger(loader, place, "facings", 1, 256, &facings);
    if (!valid) {
        return false;
    }
    snprintf(place, sizeof place, "sprite %s", sprite.name);
    sprite.facingCount = (uint32_t)facings;
    valid =
        readBounds(reader, place, sprite.facingCount) && loaderOpenTable(loader, place, "parts");
    if (!valid) {
        return false;
    }
    sprite.partCount = scriptLength(loader->script);
    valid = sprite.partCount > 0;
    for (uint32_t number = 1; number <= sprite.partCount && valid; number++) {
        valid = scriptOpenElement(loader->script, number) ||
                loaderFail(loader, "%s: part %u must be a table", place, number);
        if (valid) {
            valid = readPart(reader, place, number, sprite.facingCount);
            scriptClose(loader->script);
        }
    }
    scriptClose(loader->script);
    index->sprites[index->spriteCount++] = sprite;
    if (sprite.partCount == 0) {
        return loaderFail(loader, "%s: parts must not be empty", place);
    }
    return valid;
}

/* The scales run from the largest down, each half of the one before. */
static bool readScales(Reader* reader) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (!loaderOpenTable(loader, "sprite index", "scales")) {
        return false;
    }
    index->scaleCount = scriptLength(loader->script);
    bool valid = index->scaleCount >= 1 && index->scaleCount <= SPRITE_INDEX_MAX_SCALES;
    for (uint32_t level = 0; level < index->scaleCount && valid; level++) {
        int64_t scale = 0;
        valid = scriptReadElementInteger(loader->script, level + 1, &scale) == SCRIPT_READ_FOUND &&
                scale >= 1 && scale <= 16 && (level == 0 || scale * 2 == index->scales[level - 1]);
        index->scales[level] = (uint32_t)scale;
    }
    scriptClose(loader->script);
    return valid ||
           loaderFail(loader, "sprite index: scales must halve from one level to the next");
}

static bool readPages(Reader* reader) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    if (!loaderOpenTable(loader, "sprite index", "pages")) {
        return false;
    }
    index->pageCount = scriptLength(loader->script);
    bool valid = index->pageCount >= 1 && index->pageCount <= SPRITE_INDEX_MAX_PAGES;
    if (!valid) {
        loaderFail(loader, "sprite index: pages must list from 1 to %d pages",
                   SPRITE_INDEX_MAX_PAGES);
    }
    for (uint32_t page = 0; page < index->pageCount && valid; page++) {
        int64_t width = 0;
        int64_t height = 0;
        valid = scriptOpenElement(loader->script, page + 1);
        if (valid) {
            valid = loaderInteger(loader, "sprite index page", "width", 1, 16384, &width) &&
                    loaderInteger(loader, "sprite index page", "height", 1, 16384, &height);
            scriptClose(loader->script);
        }
        index->pageWidths[page] = (uint32_t)width;
        index->pageHeights[page] = (uint32_t)height;
    }
    scriptClose(loader->script);
    return valid;
}

static bool readHeader(Reader* reader) {
    SpriteIndex* index = reader->index;
    Loader* loader = &reader->loader;
    char view[DEFINITIONS_NAME_CAPACITY];
    int64_t format = 0;
    int64_t pitch = 0;
    int64_t pixelsPerCell = 0;
    bool valid = loaderInteger(loader, "sprite index", "format", SPRITE_INDEX_OLDEST_FORMAT,
                               SPRITE_INDEX_FORMAT, &format) &&
                 loaderText(loader, "sprite index", "view", view, sizeof view) &&
                 loaderInteger(loader, "sprite index", "pitch", 1, 89, &pitch) &&
                 loaderInteger(loader, "sprite index", "pixelsPerCell", 4, 256, &pixelsPerCell);
    if (valid && !viewParseProjection(view, &index->projection)) {
        valid = loaderFail(loader, "sprite index: view must be front or isometric");
    }
    reader->format = format;
    index->pitchDegrees = (uint32_t)pitch;
    index->pixelsPerCell = (uint32_t)pixelsPerCell;
    return valid && readScales(reader) && readPages(reader);
}

static bool readSprites(Reader* reader) {
    Loader* loader = &reader->loader;
    if (!loaderOpenTable(loader, "sprite index", "sprites")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = true;
    for (uint32_t position = 1; position <= count && valid; position++) {
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "sprite index: sprite %u must be a table", position);
            break;
        }
        valid = readSprite(reader, position);
        scriptClose(loader->script);
    }
    scriptClose(loader->script);
    return valid;
}

bool spriteIndexLoad(const char* folder, SpriteIndex* index, char* error, size_t errorCapacity) {
    *index = (SpriteIndex){0};
    Reader reader = {.index = index};
    bool loaded = loaderBegin(&reader.loader, error, errorCapacity) &&
                  loaderRun(&reader.loader, folder, "index.lua") &&
                  loaderOpenGlobal(&reader.loader, "spriteIndex");
    if (loaded) {
        loaded = readHeader(&reader) && readSprites(&reader);
        scriptClose(reader.loader.script);
    }
    loaderEnd(&reader.loader);
    if (!loaded) {
        spriteIndexRelease(index);
    }
    return loaded;
}

void spriteIndexRelease(SpriteIndex* index) {
    free(index->sprites);
    free(index->parts);
    free(index->animations);
    free(index->images);
    free(index->bounds);
    free(index->pivots);
    *index = (SpriteIndex){0};
}

int32_t spriteIndexFind(const SpriteIndex* index, const char* name) {
    for (uint32_t number = 0; number < index->spriteCount; number++) {
        if (strcmp(index->sprites[number].name, name) == 0) {
            return (int32_t)number;
        }
    }
    return -1;
}

uint32_t spriteFacingIndex(Angle facing, uint32_t facingCount) {
    /* A full turn is 65536 steps, so adding half a facing's width rounds to the nearest one. */
    uint64_t scaled = (uint64_t)facing * facingCount + ANGLE_HALF_TURN;
    return (uint32_t)(scaled >> 16) % facingCount;
}

SpritePivot spritePartPivot(const SpriteIndex* index, const Sprite* sprite, const SpritePart* part,
                            Angle facing) {
    if (!part->hasPivots) {
        return (SpritePivot){0, 0};
    }
    return index->pivots[part->firstPivot + spriteFacingIndex(facing, sprite->facingCount)];
}

void spritePageFileName(const char* layer, uint32_t page, uint32_t scale, char* buffer,
                        size_t capacity) {
    snprintf(buffer, capacity, "%sPage%uScale%u.png", layer, page + 1, scale);
}

/* Writes one image as a list of its seven numbers, with the page counted from 1. */
static void writeImage(FILE* file, const SpriteImage* image) {
    fprintf(file, "                                { %u, %u, %u, %u, %u, %d, %d },\n",
            image->page + 1, image->x, image->y, image->width, image->height, image->anchorX,
            image->anchorY);
}

static void writeImages(FILE* file, const SpriteIndex* index, const char* key, uint32_t first,
                        uint32_t count) {
    fprintf(file, "                            %s = {\n", key);
    for (uint32_t number = 0; number < count; number++) {
        writeImage(file, &index->images[first + number]);
    }
    fprintf(file, "                            },\n");
}

static void writeAnimation(FILE* file, const SpriteIndex* index, const Sprite* sprite,
                           const SpriteAnimation* animation) {
    uint32_t count = sprite->facingCount * animation->frameCount;
    fprintf(file, "                        {\n");
    fprintf(file, "                            name = \"%s\",\n", animation->name);
    fprintf(file, "                            frames = %u,\n", animation->frameCount);
    fprintf(file, "                            framesPerSecond = %u,\n",
            animation->framesPerSecond);
    writeImages(file, index, "images", animation->firstImage, count);
    if (animation->hasShadows) {
        writeImages(file, index, "shadows", animation->firstShadow, count);
    }
    fprintf(file, "                        },\n");
}

static void writePivots(FILE* file, const SpriteIndex* index, const Sprite* sprite,
                        const SpritePart* part) {
    fprintf(file, "                    pivots = {\n");
    for (uint32_t facing = 0; facing < sprite->facingCount; facing++) {
        const SpritePivot* pivot = &index->pivots[part->firstPivot + facing];
        fprintf(file, "                        { %d, %d },\n", pivot->x, pivot->y);
    }
    fprintf(file, "                    },\n");
}

static void writeSprite(FILE* file, const SpriteIndex* index, const Sprite* sprite) {
    fprintf(file, "        {\n            name = \"%s\",\n            facings = %u,\n",
            sprite->name, sprite->facingCount);
    fprintf(file, "            bounds = {\n");
    for (uint32_t facing = 0; facing < sprite->facingCount; facing++) {
        const SpriteBounds* box = &index->bounds[sprite->firstBounds + facing];
        fprintf(file, "                { %d, %d, %d, %d },\n", box->left, box->top, box->right,
                box->bottom);
    }
    fprintf(file, "            },\n            parts = {\n");
    for (uint32_t number = 0; number < sprite->partCount; number++) {
        const SpritePart* part = &index->parts[sprite->firstPart + number];
        fprintf(file, "                {\n                    name = \"%s\",\n", part->name);
        fprintf(file, "                    turns = %s,\n", part->turns ? "true" : "false");
        if (part->hasPivots) {
            writePivots(file, index, sprite, part);
        }
        fprintf(file, "                    animations = {\n");
        for (uint32_t animation = 0; animation < part->animationCount; animation++) {
            writeAnimation(file, index, sprite,
                           &index->animations[part->firstAnimation + animation]);
        }
        fprintf(file, "                    },\n                },\n");
    }
    fprintf(file, "            },\n        },\n");
}

static void writeHeader(FILE* file, const SpriteIndex* index, const char* gameTitle) {
    const char* view = index->projection == VIEW_FRONT ? "front" : "isometric";
    fprintf(file,
            "-- The frame index of the sprites of %s in the %s view, packed by the art\n"
            "-- tool phantomArt from the frames it rendered. Run phantomArt pack to\n"
            "-- write it again instead of editing it by hand.\n"
            "--\n"
            "-- Every number is measured in pixels at the largest scale. An image is\n"
            "-- { page, x, y, width, height, anchorX, anchorY }: its rectangle in an\n"
            "-- atlas page and the point inside it where the model's origin lies. At a\n"
            "-- smaller scale the same frame lies at the same place divided by the\n"
            "-- ratio of the scales. Bounds are { left, top, right, bottom } of the\n"
            "-- selection box of each facing, measured from the anchor. The pivots\n"
            "-- of a turning part are { x, y } for each facing of the sprite: where\n"
            "-- the part's frames are anchored, measured from the sprite's anchor.\n",
            gameTitle, view);
    fprintf(file, "spriteIndex = {\n    format = %d,\n    view = \"%s\",\n", SPRITE_INDEX_FORMAT,
            view);
    fprintf(file, "    pitch = %u,\n    pixelsPerCell = %u,\n    scales = {", index->pitchDegrees,
            index->pixelsPerCell);
    for (uint32_t level = 0; level < index->scaleCount; level++) {
        fprintf(file, " %u%s", index->scales[level], level + 1 < index->scaleCount ? "," : " ");
    }
    fprintf(file, "},\n    pages = {\n");
    for (uint32_t page = 0; page < index->pageCount; page++) {
        fprintf(file, "        { width = %u, height = %u },\n", index->pageWidths[page],
                index->pageHeights[page]);
    }
    fprintf(file, "    },\n");
}

bool spriteIndexWrite(const char* folder, const SpriteIndex* index, const char* gameTitle) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/index.lua", folder);
    FILE* file = fopen(path, "w");
    if (file == NULL) {
        return false;
    }
    writeHeader(file, index, gameTitle);
    fprintf(file, "    sprites = {\n");
    for (uint32_t number = 0; number < index->spriteCount; number++) {
        writeSprite(file, index, &index->sprites[number]);
    }
    fprintf(file, "    },\n}\n");
    bool written = !ferror(file);
    return fclose(file) == 0 && written;
}

#include "engine/render/fonts.h"

#include "engine/render/utf8.h"

#include <kb_text_shape.h>
#include <stb_rect_pack.h>
#include <stb_truetype.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Texts reach the screen along one of two paths, chosen per text.
 *
 * The direct path draws texts whose every character the role's own font
 * has in the atlas of characters below: Basic Latin, Latin-1, Latin
 * Extended-A and a few signs. Each character is one glyph, placed with
 * the font's kerning, from left to right.
 *
 * The shaped path draws every other text, such as Arabic, Hebrew or a
 * letter that only a fallback font has. kb_text_shape splits the text into
 * runs of one direction, script and font, choosing for every character the
 * first of the role's fonts that has it, and applies the OpenType rules of
 * the fonts, which join Arabic letters and place their marks. The runs are
 * then put into the order in which they are seen (rule L2 of the Unicode
 * bidirectional algorithm, UAX #9). Its glyphs are named by glyph number,
 * not by character, so the atlas also holds a cache of single glyphs that
 * the shaped texts asked for. See docs/decisions/ninthMilestone.md.
 */
enum {
    /* The printable characters of Basic Latin run from the space to the tilde. */
    BASIC_FIRST = 32,
    BASIC_COUNT = 95,
    /* Latin-1 and Latin Extended-A run from the no-break space to U+017F. */
    LATIN_FIRST = 160,
    LATIN_COUNT = 224,
    SIGN_COUNT = 8,
    GLYPH_COUNT = BASIC_COUNT + LATIN_COUNT + SIGN_COUNT,
    /* The atlas holds at most this many sizes of all roles together. */
    MAX_FACES = 32,
    /* The atlas is this wide, and it grows in height until every glyph fits. */
    ATLAS_WIDTH = 2048,
    FIRST_ATLAS_HEIGHT = 128,
    LARGEST_ATLAS_HEIGHT = 4096,
    PATH_CAPACITY = 512,
    /* A role without any size of its own falls back to this size. */
    FALLBACK_SIZE = 14,
    /* A role uses its own font and at most FONT_FALLBACK_CAPACITY further ones. */
    FILES_PER_ROLE = 1 + FONT_FALLBACK_CAPACITY,
    MAX_FILES = FONT_ROLE_COUNT * FILES_PER_ROLE,
    /*
     * The cache of shaped glyphs is an open-addressing table with this many
     * slots, a power of two, and takes glyphs until it is three quarters full.
     */
    GLYPH_TABLE_SIZE = 4096,
    GLYPH_TABLE_LIMIT = GLYPH_TABLE_SIZE / 4 * 3,
    /* A shaped text keeps at most this many glyphs and runs; the rest is not drawn. */
    SHAPED_GLYPH_CAPACITY = 512,
    SHAPED_RUN_CAPACITY = 64,
    /* The atlas is packed with one pixel between glyphs. */
    ATLAS_PADDING = 1,
};

/* The signs beyond Latin Extended-A: dashes, quotes, the bullet and the ellipsis. */
static const uint32_t SIGNS[SIGN_COUNT] = {0x2013, 0x2014, 0x2018, 0x2019,
                                           0x201C, 0x201D, 0x2022, 0x2026};

/* A character that the atlas or the font lacks is drawn as this one. */
static const uint32_t FALLBACK_CHARACTER = '?';

/* A font file as it was read, with the glyph of every character of the atlas. */
typedef struct FontFile {
    char name[DEFINITIONS_PATH_CAPACITY];
    unsigned char* bytes;
    stbtt_fontinfo info;
    /* The same file as the shaper reads it. */
    kbts_font shaperFont;
    /* The glyph number of every slot of the atlas, or zero where the font has no glyph. */
    int glyphs[GLYPH_COUNT];
    int ascent;
    int descent;
    int lineGap;
} FontFile;

/* The fonts of one role: its own first, then its fallbacks, and the shaper that tries them. */
typedef struct RoleFonts {
    int32_t files[FILES_PER_ROLE];
    uint32_t fileCount;
    kbts_shape_context* shaper;
} RoleFonts;

/* One size of one role, with the place of every glyph in the atlas. */
typedef struct FontFace {
    uint8_t role;
    uint32_t size;
    stbtt_packedchar glyphs[GLYPH_COUNT];
} FontFace;

/*
 * One glyph of a shaped text in the cache, named by its file, its glyph
 * number and its size. A size of zero marks a free slot. The box is the
 * glyph's place in the atlas once it is baked.
 */
typedef struct CachedGlyph {
    uint32_t size;
    uint16_t file;
    uint16_t glyph;
    bool baked;
    stbtt_packedchar box;
} CachedGlyph;

struct Fonts {
    FontFile files[MAX_FILES];
    uint32_t fileCount;
    RoleFonts roles[FONT_ROLE_COUNT];
    uint32_t sizes[FONT_ROLE_COUNT];
    uint32_t smallest[FONT_ROLE_COUNT];
    /* The characters of the atlas in the order of their slots. */
    int codepoints[GLYPH_COUNT];
    uint32_t faceCount;
    /* The first faces are in the atlas; the ones after them were requested since. */
    uint32_t bakedCount;
    FontFace faces[MAX_FACES];
    CachedGlyph cache[GLYPH_TABLE_SIZE];
    uint32_t cachedCount;
    /* How many cached glyphs were requested since the last bake. */
    uint32_t unbakedGlyphs;
    /* The pixel density that the atlas was rasterised for, or zero before the first bake. */
    float density;
    GraphicsImage atlas;
};

/* Returns the slot of a character in the atlas, or -1 when the atlas lacks it. */
static int32_t glyphSlot(uint32_t codepoint) {
    if (codepoint >= BASIC_FIRST && codepoint < BASIC_FIRST + BASIC_COUNT) {
        return (int32_t)(codepoint - BASIC_FIRST);
    }
    if (codepoint >= LATIN_FIRST && codepoint < LATIN_FIRST + LATIN_COUNT) {
        return (int32_t)(BASIC_COUNT + codepoint - LATIN_FIRST);
    }
    for (int32_t sign = 0; sign < SIGN_COUNT; sign++) {
        if (SIGNS[sign] == codepoint) {
            return BASIC_COUNT + LATIN_COUNT + sign;
        }
    }
    return -1;
}

static void listCodepoints(Fonts* fonts) {
    for (int32_t slot = 0; slot < BASIC_COUNT; slot++) {
        fonts->codepoints[slot] = BASIC_FIRST + slot;
    }
    for (int32_t slot = 0; slot < LATIN_COUNT; slot++) {
        fonts->codepoints[BASIC_COUNT + slot] = LATIN_FIRST + slot;
    }
    for (int32_t sign = 0; sign < SIGN_COUNT; sign++) {
        fonts->codepoints[BASIC_COUNT + LATIN_COUNT + sign] = (int)SIGNS[sign];
    }
}

/* Reads a whole file into memory that the caller frees, or returns NULL. */
static unsigned char* readWholeFile(const char* path, long* length) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    *length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        *length = ftell(file);
    }
    unsigned char* bytes = NULL;
    if (*length > 0 && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)*length);
        if (bytes != NULL && fread(bytes, 1, (size_t)*length, file) != (size_t)*length) {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(file);
    return bytes;
}

/*
 * Reads one font file for both the rasteriser and the shaper, and finds the
 * glyph of every character of the atlas.
 */
static bool loadFile(Fonts* fonts, FontFile* file, const ContentFolders* content, const char* name,
                     char* error, size_t errorCapacity) {
    char path[PATH_CAPACITY];
    contentPath(content, name, path, sizeof path);
    snprintf(file->name, sizeof file->name, "%s", name);
    long length = 0;
    file->bytes = readWholeFile(path, &length);
    if (file->bytes == NULL || length > INT32_MAX) {
        snprintf(error, errorCapacity, "the font %s cannot be read", path);
        return false;
    }
    int offset = stbtt_GetFontOffsetForIndex(file->bytes, 0);
    if (offset < 0 || !stbtt_InitFont(&file->info, file->bytes, offset)) {
        snprintf(error, errorCapacity, "%s is not a TrueType font", path);
        return false;
    }
    file->shaperFont = kbts_FontFromMemory(file->bytes, (int)length, 0, NULL, NULL);
    if (!kbts_FontIsValid(&file->shaperFont)) {
        snprintf(error, errorCapacity, "the shaper cannot read the font %s", path);
        return false;
    }
    for (int32_t slot = 0; slot < GLYPH_COUNT; slot++) {
        file->glyphs[slot] = stbtt_FindGlyphIndex(&file->info, fonts->codepoints[slot]);
    }
    stbtt_GetFontVMetrics(&file->info, &file->ascent, &file->descent, &file->lineGap);
    return true;
}

/* Returns the number of the loaded file with the name, loading it first when it is new, or -1. */
static int32_t fileNamed(Fonts* fonts, const ContentFolders* content, const char* name, char* error,
                         size_t errorCapacity) {
    for (uint32_t number = 0; number < fonts->fileCount; number++) {
        if (strcmp(fonts->files[number].name, name) == 0) {
            return (int32_t)number;
        }
    }
    FontFile* file = &fonts->files[fonts->fileCount++];
    return loadFile(fonts, file, content, name, error, errorCapacity)
               ? (int32_t)fonts->fileCount - 1
               : -1;
}

/* Reads the role's own font and its fallbacks, and gives the role a shaper that tries them. */
static bool loadRole(Fonts* fonts, RoleFonts* role, const FontDefinition* definition,
                     const ContentFolders* content, char* error, size_t errorCapacity) {
    const char* names[FILES_PER_ROLE] = {definition->file};
    uint32_t count = 1;
    for (uint32_t fallback = 0; fallback < definition->fallbackCount && count < FILES_PER_ROLE;
         fallback++) {
        names[count++] = definition->fallbacks[fallback];
    }
    /* The fonts pushed first are tried first. */
    role->shaper =
        kbts_CreateShapeContext2(NULL, NULL, KBTS_SHAPE_CONTEXT_FLAG_FONT_PRIORITY_BOTTOM_TO_TOP);
    if (role->shaper == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the text shaper");
        return false;
    }
    for (uint32_t number = 0; number < count; number++) {
        int32_t file = fileNamed(fonts, content, names[number], error, errorCapacity);
        if (file < 0) {
            return false;
        }
        if (kbts_ShapePushFont(role->shaper, &fonts->files[file].shaperFont) == NULL) {
            snprintf(error, errorCapacity, "the shaper cannot take the font %s", names[number]);
            return false;
        }
        role->files[role->fileCount++] = file;
    }
    return true;
}

/* Returns the role whose fonts every role without a font of its own borrows, or -1. */
static int32_t lenderRole(const FontDefinition definitions[FONT_ROLE_COUNT]) {
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        if (definitions[role].file[0] != '\0') {
            return role;
        }
    }
    return -1;
}

/* Gives every role its sizes, from its own definition or from the role whose fonts it borrows. */
static void assignSizes(Fonts* fonts, const FontDefinition definitions[FONT_ROLE_COUNT]) {
    int32_t lender = lenderRole(definitions);
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        const FontDefinition* own = &definitions[role];
        bool hasOwn = own->file[0] != '\0';
        const FontDefinition* used = hasOwn || lender < 0 ? own : &definitions[lender];
        fonts->sizes[role] = used->size > 0 ? used->size : FALLBACK_SIZE;
        fonts->smallest[role] = used->smallest > 0 ? used->smallest : fonts->sizes[role];
    }
}

Fonts* fontsLoad(const FontDefinition definitions[FONT_ROLE_COUNT], const ContentFolders* content,
                 char* error, size_t errorCapacity) {
    Fonts* fonts = calloc(1, sizeof *fonts);
    if (fonts == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the fonts");
        return NULL;
    }
    listCodepoints(fonts);
    assignSizes(fonts, definitions);
    int32_t lender = lenderRole(definitions);
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        int32_t source = definitions[role].file[0] != '\0' ? role : lender;
        if (source >= 0 && !loadRole(fonts, &fonts->roles[role], &definitions[source], content,
                                     error, errorCapacity)) {
            fontsDestroy(fonts);
            return NULL;
        }
    }
    return fonts;
}

void fontsDestroy(Fonts* fonts) {
    if (fonts == NULL) {
        return;
    }
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        if (fonts->roles[role].shaper != NULL) {
            kbts_DestroyShapeContext(fonts->roles[role].shaper);
        }
    }
    for (uint32_t number = 0; number < fonts->fileCount; number++) {
        if (kbts_FontIsValid(&fonts->files[number].shaperFont)) {
            kbts_FreeFont(&fonts->files[number].shaperFont);
        }
        free(fonts->files[number].bytes);
    }
    free(fonts->atlas.pixels);
    free(fonts);
}

bool fontsAvailable(const Fonts* fonts) {
    return fonts->roles[FONT_ROLE_TEXT].fileCount > 0;
}

uint32_t fontsSize(const Fonts* fonts, FontRole role) {
    return fonts->sizes[role];
}

uint32_t fontsSmallest(const Fonts* fonts, FontRole role) {
    return fonts->smallest[role];
}

/* Returns the role's own font file, or NULL when the game has no font. */
static const FontFile* fileOf(const Fonts* fonts, FontRole role) {
    const RoleFonts* fontsOfRole = &fonts->roles[role];
    return fontsOfRole->fileCount == 0 ? NULL : &fonts->files[fontsOfRole->files[0]];
}

/* Returns the factor from font units to window coordinates at the size. */
static float scaleOf(const FontFile* file, uint32_t size) {
    return stbtt_ScaleForMappingEmToPixels(&file->info, (float)size);
}

float fontsAscent(const Fonts* fonts, FontRole role, uint32_t size) {
    const FontFile* file = fileOf(fonts, role);
    return file == NULL ? (float)size : (float)file->ascent * scaleOf(file, size);
}

float fontsLineHeight(const Fonts* fonts, FontRole role, uint32_t size) {
    const FontFile* file = fileOf(fonts, role);
    if (file == NULL) {
        return (float)size;
    }
    return (float)(file->ascent - file->descent + file->lineGap) * scaleOf(file, size);
}

/* Returns the slot that draws the character: its own, or the question mark's. */
static int32_t drawnSlot(const FontFile* file, uint32_t codepoint) {
    int32_t slot = glyphSlot(codepoint);
    if (slot < 0 || file->glyphs[slot] == 0) {
        slot = glyphSlot(FALLBACK_CHARACTER);
    }
    return slot;
}

bool fontsHasGlyph(const Fonts* fonts, FontRole role, uint32_t codepoint) {
    const RoleFonts* fontsOfRole = &fonts->roles[role];
    for (uint32_t number = 0; number < fontsOfRole->fileCount; number++) {
        const FontFile* file = &fonts->files[fontsOfRole->files[number]];
        if (stbtt_FindGlyphIndex(&file->info, (int)codepoint) != 0) {
            return true;
        }
    }
    return false;
}

/*
 * Tells whether a text takes the shaped path: when it holds a printable
 * character that the atlas of characters lacks, or that the role's own
 * font lacks while the role has fallbacks that may have it.
 */
static bool needsShaping(const Fonts* fonts, FontRole role, const char* text, uint32_t length) {
    const FontFile* file = fileOf(fonts, role);
    if (file == NULL) {
        return false;
    }
    bool hasFallbacks = fonts->roles[role].fileCount > 1;
    const char* end = text + length;
    const char* cursor = text;
    while (cursor < end) {
        uint32_t codepoint = utf8Next(&cursor);
        if (codepoint == 0) {
            break;
        }
        int32_t slot = glyphSlot(codepoint);
        bool control = codepoint < BASIC_FIRST;
        if (!control && (slot < 0 || (hasFallbacks && file->glyphs[slot] == 0))) {
            return true;
        }
    }
    return false;
}

/* A glyph of a shaped text: its font file and glyph number, and where it starts from the pen. */
typedef struct PlacedGlyph {
    uint16_t file;
    uint16_t glyph;
    float x;
    float y;
} PlacedGlyph;

/*
 * A run of a shaped text: its glyphs, its width and its embedding level,
 * which is even for text that is read from left to right and odd for text
 * that is read from right to left.
 */
typedef struct ShapedRun {
    uint32_t first;
    uint32_t count;
    float width;
    uint8_t level;
} ShapedRun;

/* A shaped line of text, with its runs in the order in which they are seen. */
typedef struct ShapedText {
    PlacedGlyph glyphs[SHAPED_GLYPH_CAPACITY];
    uint32_t glyphCount;
    ShapedRun runs[SHAPED_RUN_CAPACITY];
    uint32_t runCount;
    float width;
} ShapedText;

/* Returns the number of the role's file that the shaper used for a run, or its own font's. */
static int32_t runFile(const Fonts* fonts, FontRole role, const kbts_font* font) {
    const RoleFonts* fontsOfRole = &fonts->roles[role];
    for (uint32_t number = 0; number < fontsOfRole->fileCount; number++) {
        if (&fonts->files[fontsOfRole->files[number]].shaperFont == font) {
            return fontsOfRole->files[number];
        }
    }
    return fontsOfRole->files[0];
}

/* Tells whether a character is a European or an Arabic-Indic digit. */
static bool isDigit(uint32_t codepoint) {
    return (codepoint >= '0' && codepoint <= '9') || (codepoint >= 0x660 && codepoint <= 0x669) ||
           (codepoint >= 0x6F0 && codepoint <= 0x6F9);
}

/*
 * Returns the embedding level of a run, as rules W1 to I2 of UAX #9 would
 * resolve it for text without explicit embeddings. Text read from right to
 * left takes level 1. Text read from left to right takes the paragraph's
 * level 0, or level 2 inside a paragraph read from right to left. Numbers
 * that follow right-to-left letters take level 2 as well, so that they
 * stay inside the right-to-left text around them. kb_text_shape gives such
 * a run of digits the script of the letters before it.
 */
static uint8_t runLevel(const kbts_run* run, bool hasDigit) {
    bool paragraphRightToLeft = run->ParagraphDirection == KBTS_DIRECTION_RTL;
    if (run->Direction == KBTS_DIRECTION_RTL) {
        return 1;
    }
    bool numberInRightToLeft = hasDigit && kbts_ScriptDirection(run->Script) == KBTS_DIRECTION_RTL;
    return paragraphRightToLeft || numberInRightToLeft ? 2 : 0;
}

/* Copies the glyphs of one run into the shaped text, scaled to window coordinates. */
static void takeRun(const Fonts* fonts, FontRole role, uint32_t size, kbts_run* run,
                    ShapedText* shaped) {
    if (shaped->runCount == SHAPED_RUN_CAPACITY) {
        return;
    }
    int32_t fileNumber = runFile(fonts, role, run->Font);
    const FontFile* file = &fonts->files[fileNumber];
    const FontFile* own = fileOf(fonts, role);
    float scale = scaleOf(file, size);
    ShapedRun* taken = &shaped->runs[shaped->runCount++];
    *taken = (ShapedRun){.first = shaped->glyphCount};
    bool hasDigit = false;
    kbts_glyph* glyph = NULL;
    while (kbts_GlyphIteratorNext(&run->Glyphs, &glyph)) {
        if (glyph->Codepoint < BASIC_FIRST || shaped->glyphCount == SHAPED_GLYPH_CAPACITY) {
            continue;
        }
        hasDigit |= isDigit(glyph->Codepoint);
        PlacedGlyph* placed = &shaped->glyphs[shaped->glyphCount++];
        if (glyph->Id == 0) {
            /* No font of the role has the character, so it is drawn as a question mark. */
            int mark = own->glyphs[glyphSlot(FALLBACK_CHARACTER)];
            int advance = 0;
            int bearing = 0;
            stbtt_GetGlyphHMetrics(&own->info, mark, &advance, &bearing);
            *placed = (PlacedGlyph){(uint16_t)fonts->roles[role].files[0], (uint16_t)mark,
                                    taken->width, 0.0F};
            taken->width += (float)advance * scaleOf(own, size);
            continue;
        }
        *placed = (PlacedGlyph){(uint16_t)fileNumber, glyph->Id,
                                taken->width + (float)glyph->OffsetX * scale,
                                -(float)glyph->OffsetY * scale};
        taken->width += (float)glyph->AdvanceX * scale;
    }
    taken->count = shaped->glyphCount - taken->first;
    taken->level = runLevel(run, hasDigit);
}

/* Reverses the order of the runs from the first up to, but not including, the end. */
static void reverseRuns(uint32_t* order, uint32_t first, uint32_t end) {
    while (first + 1 < end) {
        uint32_t swapped = order[first];
        order[first++] = order[--end];
        order[end] = swapped;
    }
}

/*
 * Puts the runs into the order in which they are seen, by rule L2 of
 * UAX #9: from the highest level down to the lowest odd level, every
 * sequence of runs at that level or above is reversed. The glyphs inside a
 * right-to-left run already come from the shaper in the order of the eye.
 */
static void orderRuns(ShapedText* shaped) {
    uint32_t order[SHAPED_RUN_CAPACITY];
    uint8_t highest = 0;
    for (uint32_t number = 0; number < shaped->runCount; number++) {
        order[number] = number;
        highest = shaped->runs[number].level > highest ? shaped->runs[number].level : highest;
    }
    for (uint8_t level = highest; level >= 1; level--) {
        uint32_t number = 0;
        while (number < shaped->runCount) {
            if (shaped->runs[order[number]].level < level) {
                number++;
                continue;
            }
            uint32_t first = number;
            while (number < shaped->runCount && shaped->runs[order[number]].level >= level) {
                number++;
            }
            reverseRuns(order, first, number);
        }
    }
    ShapedRun ordered[SHAPED_RUN_CAPACITY];
    for (uint32_t number = 0; number < shaped->runCount; number++) {
        ordered[number] = shaped->runs[order[number]];
    }
    memcpy(shaped->runs, ordered, sizeof ordered[0] * shaped->runCount);
}

/* Shapes one line of text in the fonts of the role and puts its runs into the order of the eye. */
static void shapeText(const Fonts* fonts, FontRole role, uint32_t size, const char* text,
                      uint32_t length, ShapedText* shaped) {
    shaped->glyphCount = 0;
    shaped->runCount = 0;
    shaped->width = 0.0F;
    kbts_shape_context* shaper = fonts->roles[role].shaper;
    kbts_ShapeBegin(shaper, KBTS_DIRECTION_DONT_KNOW, KBTS_LANGUAGE_DONT_KNOW);
    kbts_ShapeUtf8(shaper, text, (int)length, KBTS_USER_ID_GENERATION_MODE_SOURCE_INDEX);
    kbts_ShapeEnd(shaper);
    kbts_run run;
    while (kbts_ShapeRun(shaper, &run)) {
        takeRun(fonts, role, size, &run, shaped);
    }
    for (uint32_t number = 0; number < shaped->runCount; number++) {
        shaped->width += shaped->runs[number].width;
    }
    orderRuns(shaped);
}

/* Returns the table slot of a glyph: where it lies, or the free slot where it would go. */
static uint32_t cacheSlot(const Fonts* fonts, uint32_t file, uint32_t glyph, uint32_t size) {
    uint32_t hash = (file * 2654435761U) ^ (glyph * 40503U) ^ (size * 2246822519U);
    uint32_t slot = hash & (GLYPH_TABLE_SIZE - 1);
    while (fonts->cache[slot].size != 0) {
        const CachedGlyph* cached = &fonts->cache[slot];
        if (cached->file == file && cached->glyph == glyph && cached->size == size) {
            return slot;
        }
        slot = (slot + 1) & (GLYPH_TABLE_SIZE - 1);
    }
    return slot;
}

/* Returns the cached glyph, or NULL when no shaped text has asked for it yet. */
static const CachedGlyph* cachedGlyph(const Fonts* fonts, uint32_t file, uint32_t glyph,
                                      uint32_t size) {
    const CachedGlyph* cached = &fonts->cache[cacheSlot(fonts, file, glyph, size)];
    return cached->size == 0 ? NULL : cached;
}

/* Adds a glyph to the cache unless it is there or the cache is full. */
static void cacheGlyph(Fonts* fonts, uint32_t file, uint32_t glyph, uint32_t size) {
    CachedGlyph* cached = &fonts->cache[cacheSlot(fonts, file, glyph, size)];
    if (cached->size != 0 || fonts->cachedCount >= GLYPH_TABLE_LIMIT) {
        return;
    }
    *cached = (CachedGlyph){.size = size, .file = (uint16_t)file, .glyph = (uint16_t)glyph};
    fonts->cachedCount++;
    fonts->unbakedGlyphs++;
}

/*
 * A pen walks along a line of text. It advances by the width of every
 * glyph and the kerning between neighbours, in window coordinates, so
 * measuring and drawing a text place every glyph in the same spot.
 */
typedef struct Pen {
    const FontFile* file;
    float scale;
    float x;
    int previousGlyph;
} Pen;

/* Moves the pen over the kerning before the slot's glyph and returns where the glyph starts. */
static float penStart(Pen* pen, int32_t slot) {
    int glyph = pen->file->glyphs[slot];
    if (pen->previousGlyph != 0) {
        pen->x += (float)stbtt_GetGlyphKernAdvance(&pen->file->info, pen->previousGlyph, glyph) *
                  pen->scale;
    }
    return pen->x;
}

/* Moves the pen past the slot's glyph. */
static void penAdvance(Pen* pen, int32_t slot) {
    int glyph = pen->file->glyphs[slot];
    int advance = 0;
    int bearing = 0;
    stbtt_GetGlyphHMetrics(&pen->file->info, glyph, &advance, &bearing);
    pen->x += (float)advance * pen->scale;
    pen->previousGlyph = glyph;
}

float fontsSpanWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text,
                     uint32_t length) {
    const FontFile* file = fileOf(fonts, role);
    if (file == NULL) {
        return 0.0F;
    }
    if (needsShaping(fonts, role, text, length)) {
        ShapedText* shaped = calloc(1, sizeof *shaped);
        if (shaped == NULL) {
            return 0.0F;
        }
        shapeText(fonts, role, size, text, length, shaped);
        float width = shaped->width;
        free(shaped);
        return width;
    }
    Pen pen = {file, scaleOf(file, size), 0.0F, 0};
    const char* end = text + length;
    const char* cursor = text;
    while (cursor < end) {
        uint32_t codepoint = utf8Next(&cursor);
        if (codepoint == 0) {
            break;
        }
        int32_t slot = drawnSlot(file, codepoint);
        penStart(&pen, slot);
        penAdvance(&pen, slot);
    }
    return pen.x;
}

float fontsTextWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text) {
    return fontsSpanWidth(fonts, role, size, text, (uint32_t)strlen(text));
}

uint32_t fontsFitSize(const Fonts* fonts, FontRole role, const char* text, float width) {
    for (uint32_t size = fonts->sizes[role]; size >= fonts->smallest[role] && size > 0; size--) {
        if (fontsTextWidth(fonts, role, size, text) <= width) {
            return size;
        }
    }
    return 0;
}

/* Records a line when there is room for it. */
static void addLine(const Fonts* fonts, FontRole role, uint32_t size, const char* text,
                    uint32_t start, uint32_t end, FontLine* lines, uint32_t capacity,
                    uint32_t* count) {
    if (*count < capacity) {
        lines[*count] = (FontLine){start, end - start,
                                   fontsSpanWidth(fonts, role, size, text + start, end - start)};
    }
    (*count)++;
}

static bool endsWord(char character) {
    return character == ' ' || character == '\n' || character == '\0';
}

uint32_t fontsWrap(const Fonts* fonts, FontRole role, uint32_t size, const char* text, float width,
                   FontLine* lines, uint32_t capacity) {
    uint32_t count = 0;
    if (text[0] == '\0') {
        return 0;
    }
    uint32_t lineStart = 0;
    /* This is where the last word of the line that fits ends. */
    uint32_t lineEnd = 0;
    uint32_t wordStart = 0;
    while (true) {
        uint32_t wordEnd = wordStart;
        while (!endsWord(text[wordEnd])) {
            wordEnd++;
        }
        bool lineHasWord = lineEnd > lineStart;
        if (lineHasWord &&
            fontsSpanWidth(fonts, role, size, text + lineStart, wordEnd - lineStart) > width) {
            addLine(fonts, role, size, text, lineStart, lineEnd, lines, capacity, &count);
            lineStart = wordStart;
        }
        lineEnd = wordEnd;
        if (text[wordEnd] != ' ') {
            addLine(fonts, role, size, text, lineStart, lineEnd, lines, capacity, &count);
            if (text[wordEnd] == '\0') {
                return count;
            }
            lineStart = wordEnd + 1;
            lineEnd = lineStart;
        }
        wordStart = wordEnd + 1;
    }
}

void fontsRequest(Fonts* fonts, FontRole role, uint32_t size) {
    for (uint32_t face = 0; face < fonts->faceCount; face++) {
        if (fonts->faces[face].role == role && fonts->faces[face].size == size) {
            return;
        }
    }
    if (fonts->faceCount < MAX_FACES && fileOf(fonts, role) != NULL && size > 0) {
        FontFace* face = &fonts->faces[fonts->faceCount++];
        face->role = (uint8_t)role;
        face->size = size;
    }
}

void fontsRequestText(Fonts* fonts, FontRole role, uint32_t size, const char* text) {
    fontsRequest(fonts, role, size);
    uint32_t length = (uint32_t)strlen(text);
    if (size == 0 || !needsShaping(fonts, role, text, length)) {
        return;
    }
    ShapedText* shaped = calloc(1, sizeof *shaped);
    if (shaped == NULL) {
        return;
    }
    shapeText(fonts, role, size, text, length, shaped);
    for (uint32_t number = 0; number < shaped->glyphCount; number++) {
        cacheGlyph(fonts, shaped->glyphs[number].file, shaped->glyphs[number].glyph, size);
    }
    free(shaped);
}

bool fontsNeedBake(const Fonts* fonts, float density) {
    return fonts->bakedCount < fonts->faceCount || fonts->unbakedGlyphs > 0 ||
           fonts->density != density;
}

/* Returns the pixel scale of a cached glyph's font at the density. */
static float cachedScale(const Fonts* fonts, const CachedGlyph* cached, float density) {
    return stbtt_ScaleForMappingEmToPixels(&fonts->files[cached->file].info,
                                           (float)cached->size * density);
}

/*
 * Packs the cached glyphs of shaped texts into the space that the faces
 * left, and rasterises them there. It returns false when they do not fit.
 */
static bool packCachedGlyphs(Fonts* fonts, stbtt_pack_context* context, unsigned char* alpha,
                             float density) {
    if (fonts->cachedCount == 0) {
        return true;
    }
    stbrp_rect* rects = calloc(fonts->cachedCount, sizeof *rects);
    uint32_t* slots = calloc(fonts->cachedCount, sizeof *slots);
    bool packed = rects != NULL && slots != NULL;
    uint32_t count = 0;
    for (uint32_t slot = 0; slot < GLYPH_TABLE_SIZE && packed; slot++) {
        CachedGlyph* cached = &fonts->cache[slot];
        if (cached->size == 0) {
            continue;
        }
        float scale = cachedScale(fonts, cached, density);
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        stbtt_GetGlyphBitmapBox(&fonts->files[cached->file].info, cached->glyph, scale, scale,
                                &left, &top, &right, &bottom);
        cached->box = (stbtt_packedchar){.xoff = (float)left, .yoff = (float)top};
        slots[count] = slot;
        rects[count] = (stbrp_rect){
            .id = (int)count, .w = right - left + ATLAS_PADDING, .h = bottom - top + ATLAS_PADDING};
        count++;
    }
    if (packed) {
        stbtt_PackFontRangesPackRects(context, rects, (int)count);
    }
    for (uint32_t number = 0; number < count && packed; number++) {
        packed = rects[number].was_packed != 0;
        CachedGlyph* cached = &fonts->cache[slots[number]];
        int width = rects[number].w - ATLAS_PADDING;
        int height = rects[number].h - ATLAS_PADDING;
        cached->box.x0 = (unsigned short)rects[number].x;
        cached->box.y0 = (unsigned short)rects[number].y;
        cached->box.x1 = (unsigned short)(rects[number].x + width);
        cached->box.y1 = (unsigned short)(rects[number].y + height);
        if (packed && width > 0 && height > 0) {
            float scale = cachedScale(fonts, cached, density);
            size_t start = (size_t)rects[number].y * ATLAS_WIDTH + (size_t)rects[number].x;
            stbtt_MakeGlyphBitmap(&fonts->files[cached->file].info, alpha + start, width, height,
                                  ATLAS_WIDTH, scale, scale, cached->glyph);
        }
    }
    free(rects);
    free(slots);
    return packed;
}

/*
 * Packs every face into an alpha image of the given height. It returns
 * false when they do not fit.
 */
static bool packFaces(Fonts* fonts, unsigned char* alpha, int height, float density) {
    stbtt_pack_context context;
    if (!stbtt_PackBegin(&context, alpha, ATLAS_WIDTH, height, 0, 1, NULL)) {
        return false;
    }
    stbtt_PackSetOversampling(&context, 1, 1);
    bool packed = true;
    for (uint32_t number = 0; number < fonts->faceCount && packed; number++) {
        FontFace* face = &fonts->faces[number];
        const FontFile* file = fileOf(fonts, (FontRole)face->role);
        stbtt_pack_range range = {
            .font_size = STBTT_POINT_SIZE((float)face->size * density),
            .array_of_unicode_codepoints = fonts->codepoints,
            .num_chars = GLYPH_COUNT,
            .chardata_for_range = face->glyphs,
        };
        packed = stbtt_PackFontRanges(&context, file->bytes, 0, &range, 1) != 0;
    }
    packed = packed && packCachedGlyphs(fonts, &context, alpha, density);
    stbtt_PackEnd(&context);
    return packed;
}

/* Turns the coverage into white glyphs with premultiplied colours. */
static void fillAtlas(GraphicsImage* atlas, const unsigned char* alpha) {
    size_t count = (size_t)atlas->width * (size_t)atlas->height;
    for (size_t pixel = 0; pixel < count; pixel++) {
        memset(atlas->pixels + pixel * 4, alpha[pixel], 4);
    }
}

/* Marks every cached glyph as drawn into the new atlas. */
static void markCacheBaked(Fonts* fonts) {
    for (uint32_t slot = 0; slot < GLYPH_TABLE_SIZE; slot++) {
        fonts->cache[slot].baked = fonts->cache[slot].size != 0;
    }
    fonts->unbakedGlyphs = 0;
}

bool fontsBake(Fonts* fonts, float density) {
    for (int height = FIRST_ATLAS_HEIGHT; height <= LARGEST_ATLAS_HEIGHT; height *= 2) {
        size_t count = (size_t)ATLAS_WIDTH * (size_t)height;
        unsigned char* alpha = calloc(count, 1);
        uint8_t* pixels = alpha == NULL ? NULL : malloc(count * 4);
        if (pixels == NULL) {
            free(alpha);
            return false;
        }
        if (!packFaces(fonts, alpha, height, density)) {
            free(alpha);
            free(pixels);
            continue;
        }
        free(fonts->atlas.pixels);
        fonts->atlas = (GraphicsImage){pixels, ATLAS_WIDTH, height};
        fillAtlas(&fonts->atlas, alpha);
        free(alpha);
        fonts->density = density;
        fonts->bakedCount = fonts->faceCount;
        markCacheBaked(fonts);
        return true;
    }
    return false;
}

const GraphicsImage* fontsAtlas(const Fonts* fonts) {
    return &fonts->atlas;
}

/* Returns the baked face of the role at the size, or NULL. */
static const FontFace* bakedFace(const Fonts* fonts, FontRole role, uint32_t size) {
    for (uint32_t number = 0; number < fonts->bakedCount; number++) {
        if (fonts->faces[number].role == role && fonts->faces[number].size == size) {
            return &fonts->faces[number];
        }
    }
    return NULL;
}

/* Rounds a window coordinate to the nearest pixel of the display. */
static float snapToPixel(float value, float density) {
    return roundf(value * density) / density;
}

/* Writes the quad of a glyph whose left edge starts at the pen, when the glyph is visible. */
static bool glyphQuad(const Fonts* fonts, const stbtt_packedchar* glyph, float penX, float baseline,
                      FontQuad* quad) {
    if (glyph->x1 <= glyph->x0 || glyph->y1 <= glyph->y0) {
        return false;
    }
    float density = fonts->density;
    float width = (float)fonts->atlas.width;
    float height = (float)fonts->atlas.height;
    float left = snapToPixel(penX + glyph->xoff / density, density);
    float top = snapToPixel(baseline + glyph->yoff / density, density);
    *quad = (FontQuad){
        .left = left,
        .top = top,
        .right = left + (float)(glyph->x1 - glyph->x0) / density,
        .bottom = top + (float)(glyph->y1 - glyph->y0) / density,
        .atlasLeft = (float)glyph->x0 / width,
        .atlasTop = (float)glyph->y0 / height,
        .atlasRight = (float)glyph->x1 / width,
        .atlasBottom = (float)glyph->y1 / height,
    };
    return true;
}

/*
 * Lays out a shaped text: its runs one after another in the order of the
 * eye, each glyph at its place from the pen. A glyph that is not baked yet
 * is left out until the next atlas.
 */
static uint32_t layoutShaped(const Fonts* fonts, FontRole role, uint32_t size, const char* text,
                             float left, float baseline, FontQuad* quads, uint32_t capacity) {
    ShapedText* shaped = calloc(1, sizeof *shaped);
    if (shaped == NULL) {
        return 0;
    }
    shapeText(fonts, role, size, text, (uint32_t)strlen(text), shaped);
    float density = fonts->density;
    float pen = snapToPixel(left, density);
    float snappedBaseline = snapToPixel(baseline, density);
    uint32_t count = 0;
    for (uint32_t number = 0; number < shaped->runCount; number++) {
        const ShapedRun* run = &shaped->runs[number];
        for (uint32_t index = run->first; index < run->first + run->count && count < capacity;
             index++) {
            const PlacedGlyph* placed = &shaped->glyphs[index];
            const CachedGlyph* cached = cachedGlyph(fonts, placed->file, placed->glyph, size);
            if (cached != NULL && cached->baked) {
                count += glyphQuad(fonts, &cached->box, pen + placed->x,
                                   snappedBaseline + placed->y, &quads[count]);
            }
        }
        pen += run->width;
    }
    free(shaped);
    return count;
}

uint32_t fontsLayout(const Fonts* fonts, FontRole role, uint32_t size, const char* text, float left,
                     float baseline, FontQuad* quads, uint32_t capacity) {
    const FontFace* face = bakedFace(fonts, role, size);
    const FontFile* file = fileOf(fonts, role);
    if (face == NULL || file == NULL) {
        return 0;
    }
    if (needsShaping(fonts, role, text, (uint32_t)strlen(text))) {
        return layoutShaped(fonts, role, size, text, left, baseline, quads, capacity);
    }
    float density = fonts->density;
    Pen pen = {file, scaleOf(file, size), snapToPixel(left, density), 0};
    float snappedBaseline = snapToPixel(baseline, density);
    uint32_t count = 0;
    const char* cursor = text;
    uint32_t codepoint = 0;
    while ((codepoint = utf8Next(&cursor)) != 0 && count < capacity) {
        int32_t slot = drawnSlot(file, codepoint);
        float start = penStart(&pen, slot);
        count += glyphQuad(fonts, &face->glyphs[slot], start, snappedBaseline, &quads[count]);
        penAdvance(&pen, slot);
    }
    return count;
}

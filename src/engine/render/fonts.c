#include "engine/render/fonts.h"

#include "engine/render/utf8.h"

#include <stb_truetype.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
};

/* The signs beyond Latin Extended-A: dashes, quotes, the bullet and the ellipsis. */
static const uint32_t SIGNS[SIGN_COUNT] = {0x2013, 0x2014, 0x2018, 0x2019,
                                           0x201C, 0x201D, 0x2022, 0x2026};

/* A character that the atlas or the font lacks is drawn as this one. */
static const uint32_t FALLBACK_CHARACTER = '?';

/* A font file as it was read, with the glyph of every character of the atlas. */
typedef struct FontFile {
    unsigned char* bytes;
    stbtt_fontinfo info;
    /* The glyph number of every slot of the atlas, or zero where the font has no glyph. */
    int glyphs[GLYPH_COUNT];
    int ascent;
    int descent;
    int lineGap;
} FontFile;

/* One size of one role, with the place of every glyph in the atlas. */
typedef struct FontFace {
    uint8_t role;
    uint32_t size;
    stbtt_packedchar glyphs[GLYPH_COUNT];
} FontFace;

struct Fonts {
    FontFile files[FONT_ROLE_COUNT];
    /* The file whose font each role uses, or -1 when the game has no font at all. */
    int32_t fileOfRole[FONT_ROLE_COUNT];
    uint32_t sizes[FONT_ROLE_COUNT];
    uint32_t smallest[FONT_ROLE_COUNT];
    /* The characters of the atlas in the order of their slots. */
    int codepoints[GLYPH_COUNT];
    uint32_t faceCount;
    /* The first faces are in the atlas; the ones after them were requested since. */
    uint32_t bakedCount;
    FontFace faces[MAX_FACES];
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
static unsigned char* readWholeFile(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    unsigned char* bytes = NULL;
    if (length > 0 && fseek(file, 0, SEEK_SET) == 0) {
        bytes = malloc((size_t)length);
        if (bytes != NULL && fread(bytes, 1, (size_t)length, file) != (size_t)length) {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(file);
    return bytes;
}

/* Reads one font file and finds the glyph of every character of the atlas. */
static bool loadFile(Fonts* fonts, FontFile* file, const ContentFolders* content, const char* name,
                     char* error, size_t errorCapacity) {
    char path[PATH_CAPACITY];
    contentPath(content, name, path, sizeof path);
    file->bytes = readWholeFile(path);
    if (file->bytes == NULL) {
        snprintf(error, errorCapacity, "the font %s cannot be read", path);
        return false;
    }
    int offset = stbtt_GetFontOffsetForIndex(file->bytes, 0);
    if (offset < 0 || !stbtt_InitFont(&file->info, file->bytes, offset)) {
        snprintf(error, errorCapacity, "%s is not a TrueType font", path);
        return false;
    }
    for (int32_t slot = 0; slot < GLYPH_COUNT; slot++) {
        file->glyphs[slot] = stbtt_FindGlyphIndex(&file->info, fonts->codepoints[slot]);
    }
    stbtt_GetFontVMetrics(&file->info, &file->ascent, &file->descent, &file->lineGap);
    return true;
}

/* Lets every role use its own font, or the font of another role when it has none. */
static void assignRoles(Fonts* fonts, const FontDefinition definitions[FONT_ROLE_COUNT]) {
    int32_t anyFile = -1;
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        if (definitions[role].file[0] != '\0') {
            anyFile = anyFile < 0 ? role : anyFile;
        }
    }
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        const FontDefinition* own = &definitions[role];
        bool hasOwn = own->file[0] != '\0';
        const FontDefinition* used = hasOwn || anyFile < 0 ? own : &definitions[anyFile];
        fonts->fileOfRole[role] = hasOwn ? role : anyFile;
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
    assignRoles(fonts, definitions);
    for (int32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        const char* name = definitions[role].file;
        if (name[0] != '\0' &&
            !loadFile(fonts, &fonts->files[role], content, name, error, errorCapacity)) {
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
        free(fonts->files[role].bytes);
    }
    free(fonts->atlas.pixels);
    free(fonts);
}

bool fontsAvailable(const Fonts* fonts) {
    return fonts->fileOfRole[FONT_ROLE_TEXT] >= 0;
}

uint32_t fontsSize(const Fonts* fonts, FontRole role) {
    return fonts->sizes[role];
}

uint32_t fontsSmallest(const Fonts* fonts, FontRole role) {
    return fonts->smallest[role];
}

/* Returns the file of the role, or NULL when the game has no font. */
static const FontFile* fileOf(const Fonts* fonts, FontRole role) {
    int32_t file = fonts->fileOfRole[role];
    return file < 0 ? NULL : &fonts->files[file];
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
    const FontFile* file = fileOf(fonts, role);
    int32_t slot = glyphSlot(codepoint);
    return file != NULL && slot >= 0 && file->glyphs[slot] != 0;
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

bool fontsNeedBake(const Fonts* fonts, float density) {
    return fonts->bakedCount < fonts->faceCount || fonts->density != density;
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

uint32_t fontsLayout(const Fonts* fonts, FontRole role, uint32_t size, const char* text, float left,
                     float baseline, FontQuad* quads, uint32_t capacity) {
    const FontFace* face = bakedFace(fonts, role, size);
    const FontFile* file = fileOf(fonts, role);
    if (face == NULL || file == NULL) {
        return 0;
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

/*
 * Tests the text of the interface without a graphics card: decoding UTF-8
 * with Turkish letters and malformed bytes, measuring texts in the fonts of
 * the test game, fitting them into widths, breaking them into lines without
 * cutting words, and rasterising the glyph atlas at two pixel densities.
 * Arabic and Hebrew come from the fallback fonts through the shaper: their
 * letters join, right-to-left words are read from the right, and numbers
 * and left-to-right words keep their places among them.
 */

#include "check.h"
#include "engine/render/fonts.h"
#include "engine/render/utf8.h"
#include "strategy/data/definitionsLoader.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    QUAD_CAPACITY = 64,
    LINE_CAPACITY = 8,
};

/* Decodes a whole text and checks it against the expected characters. */
static void checkDecodes(const char* text, const uint32_t* expected, uint32_t count) {
    const char* cursor = text;
    for (uint32_t index = 0; index < count; index++) {
        uint32_t codepoint = utf8Next(&cursor);
        if (codepoint != expected[index]) {
            fprintf(stderr, "character %u of \"%s\" is U+%04X\n", index, text, codepoint);
        }
        CHECK(codepoint == expected[index]);
    }
    CHECK(utf8Next(&cursor) == 0);
    CHECK(utf8Next(&cursor) == 0);
    CHECK(utf8Length(text) == count);
}

static void testUtf8Decoding(void) {
    const uint32_t turkish[] = {'A', 0x11F, 0x131, 'r', ' ', 0x15F, 'e', 'y'};
    checkDecodes("Ağır şey", turkish, 8);
    const uint32_t capitals[] = {0x130, 0x15E, 0xC7, 0xD6, 0xDC, 0x11E};
    checkDecodes("İŞÇÖÜĞ", capitals, 6);
    const uint32_t wide[] = {0x2026, 0x1F600};
    checkDecodes("…\xF0\x9F\x98\x80", wide, 2);

    /*
     * A stray continuation byte, a cut sequence, an overlong form, a
     * surrogate and a value beyond U+10FFFF become one sign per byte.
     */
    const uint32_t stray[] = {UTF8_REPLACEMENT, '!'};
    checkDecodes("\x80!", stray, 2);
    const uint32_t cut[] = {UTF8_REPLACEMENT, '!'};
    checkDecodes("\xC4!", cut, 2);
    const uint32_t overlong[] = {UTF8_REPLACEMENT, UTF8_REPLACEMENT};
    checkDecodes("\xC0\xAF", overlong, 2);
    const uint32_t surrogate[] = {UTF8_REPLACEMENT, UTF8_REPLACEMENT, UTF8_REPLACEMENT};
    checkDecodes("\xED\xA0\x80", surrogate, 3);
    const uint32_t beyond[] = {UTF8_REPLACEMENT, UTF8_REPLACEMENT, UTF8_REPLACEMENT,
                               UTF8_REPLACEMENT};
    checkDecodes("\xF4\x90\x80\x80", beyond, 4);
    CHECK(utf8Length("") == 0);
}

static Fonts* loadFonts(void) {
    GameDefinitions* definitions = malloc(sizeof *definitions);
    CHECK(definitions != NULL);
    char error[256];
    bool loaded = definitionsLoad(PHANTOM_GAME_FOLDER, definitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    Fonts* fonts =
        fontsLoad(definitions->fonts, testContent(PHANTOM_GAME_FOLDER), error, sizeof error);
    if (fonts == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(fonts != NULL);
    free(definitions);
    return fonts;
}

static bool near(float value, float expected, float tolerance) {
    return fabsf(value - expected) <= tolerance;
}

static void testTurkishGlyphs(const Fonts* fonts) {
    const uint32_t letters[] = {0x11E, 0x11F, 0x130, 0x131, 0x15E, 0x15F,
                                0xC7,  0xE7,  0xD6,  0xF6,  0xDC,  0xFC};
    for (uint32_t role = 0; role < FONT_ROLE_COUNT; role++) {
        for (size_t index = 0; index < sizeof letters / sizeof letters[0]; index++) {
            CHECK(fontsHasGlyph(fonts, (FontRole)role, letters[index]));
        }
        /* A Chinese character lies outside the atlas, so it is drawn as a question mark. */
        CHECK(!fontsHasGlyph(fonts, (FontRole)role, 0x4E2D));
    }
    float question = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "?");
    CHECK(near(fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "中"), question, 0.001F));
    /* The dotless i is narrower than an m, and the dotted capital I has a width. */
    float dotless = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "ı");
    CHECK(dotless > 0.0F && dotless < fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "m"));
    CHECK(fontsTextWidth(fonts, FONT_ROLE_HEADING, 17, "İ") > 0.0F);
}

static void testMeasuring(const Fonts* fonts) {
    CHECK(fontsSize(fonts, FONT_ROLE_TEXT) == 14 && fontsSmallest(fonts, FONT_ROLE_TEXT) == 11);
    CHECK(fontsSize(fonts, FONT_ROLE_HEADING) == 17);
    CHECK(fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "") == 0.0F);
    float word = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "Refinery");
    CHECK(word > 30.0F && word < 100.0F);
    /* The width grows with the size in proportion. */
    CHECK(near(fontsTextWidth(fonts, FONT_ROLE_TEXT, 28, "Refinery"), 2.0F * word, 0.05F));
    CHECK(fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "WWW") >
          fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "iii"));
    /* A span of the first bytes measures like the shorter text. */
    CHECK(near(fontsSpanWidth(fonts, FONT_ROLE_TEXT, 14, "Refinery yard", 8), word, 0.001F));
    CHECK(fontsAscent(fonts, FONT_ROLE_TEXT, 14) > 8.0F);
    CHECK(fontsLineHeight(fonts, FONT_ROLE_TEXT, 14) > fontsAscent(fonts, FONT_ROLE_TEXT, 14));
}

static void testFitting(const Fonts* fonts) {
    const char* label = "Harvester";
    float full = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, label);
    CHECK(fontsFitSize(fonts, FONT_ROLE_TEXT, label, full + 1.0F) == 14);
    uint32_t shrunk = fontsFitSize(fonts, FONT_ROLE_TEXT, label, full * 0.85F);
    CHECK(shrunk >= 11 && shrunk < 14);
    CHECK(fontsTextWidth(fonts, FONT_ROLE_TEXT, shrunk, label) <= full * 0.85F);
    CHECK(fontsFitSize(fonts, FONT_ROLE_TEXT, label, full * 0.5F) == 0);
}

/* Checks that the lines hold every word of the text in order, none of them cut. */
static void checkLinesKeepWords(const char* text, const FontLine* lines, uint32_t count) {
    char joined[256] = "";
    for (uint32_t line = 0; line < count; line++) {
        if (line > 0) {
            strcat(joined, " ");
        }
        strncat(joined, text + lines[line].start, lines[line].length);
    }
    CHECK(strcmp(joined, text) == 0);
}

static void testWrapping(const Fonts* fonts) {
    const char* text = "Destroy the enemy outpost before the raid";
    float width = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "Destroy the enemy");
    FontLine lines[LINE_CAPACITY];
    uint32_t count = fontsWrap(fonts, FONT_ROLE_TEXT, 14, text, width, lines, LINE_CAPACITY);
    CHECK(count >= 3 && count <= LINE_CAPACITY);
    for (uint32_t line = 0; line < count; line++) {
        CHECK(lines[line].width <= width + 0.001F);
    }
    CHECK(lines[0].length == strlen("Destroy the enemy"));
    checkLinesKeepWords(text, lines, count);

    /* A word wider than the line keeps a line of its own instead of being cut. */
    const char* longWord = "Go Antidisestablishmentarianism now";
    float narrow = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "Go now");
    count = fontsWrap(fonts, FONT_ROLE_TEXT, 14, longWord, narrow, lines, LINE_CAPACITY);
    CHECK(count == 3 && lines[1].width > narrow);
    checkLinesKeepWords(longWord, lines, count);

    /* A line break of the text always starts a new line, and an empty text has no lines. */
    count = fontsWrap(fonts, FONT_ROLE_TEXT, 14, "Ağır\nTank", 1000.0F, lines, LINE_CAPACITY);
    CHECK(count == 2 && lines[0].length == strlen("Ağır") && lines[1].start == lines[0].length + 1);
    CHECK(fontsWrap(fonts, FONT_ROLE_TEXT, 14, "", 100.0F, lines, LINE_CAPACITY) == 0);
    /* Lines beyond the capacity are counted but not written. */
    CHECK(fontsWrap(fonts, FONT_ROLE_TEXT, 14, "a b c d", 1.0F, lines, 2) == 4);
}

/* Tells whether any pixel of the atlas under the quad is covered. */
static bool quadIsCovered(const GraphicsImage* atlas, const FontQuad* quad) {
    int left = (int)(quad->atlasLeft * (float)atlas->width);
    int right = (int)(quad->atlasRight * (float)atlas->width);
    int top = (int)(quad->atlasTop * (float)atlas->height);
    int bottom = (int)(quad->atlasBottom * (float)atlas->height);
    for (int y = top; y < bottom; y++) {
        for (int x = left; x < right; x++) {
            if (atlas->pixels[((size_t)y * (size_t)atlas->width + (size_t)x) * 4 + 3] > 0) {
                return true;
            }
        }
    }
    return false;
}

/* Lays out a Turkish word and checks its quads against the atlas and the pixel grid. */
static void checkLayout(const Fonts* fonts, float density) {
    FontQuad quads[QUAD_CAPACITY];
    const char* word = "Ağır Şey";
    uint32_t count =
        fontsLayout(fonts, FONT_ROLE_TEXT, 14, word, 10.3F, 40.0F, quads, QUAD_CAPACITY);
    /* The space has no visible glyph, so seven of the eight characters make quads. */
    CHECK(count == 7);
    const GraphicsImage* atlas = fontsAtlas(fonts);
    for (uint32_t index = 0; index < count; index++) {
        const FontQuad* quad = &quads[index];
        CHECK(quad->atlasLeft >= 0.0F && quad->atlasRight <= 1.0F);
        CHECK(quad->atlasTop >= 0.0F && quad->atlasBottom <= 1.0F);
        CHECK(quad->right > quad->left && quad->bottom > quad->top);
        CHECK(quad->bottom > 30.0F && quad->top < 40.0F);
        CHECK(index == 0 || quad->left > quads[index - 1].left);
        /* Every glyph starts on a whole pixel of the display, so it stays sharp. */
        CHECK(near(quad->left * density, roundf(quad->left * density), 0.001F));
        CHECK(near(quad->top * density, roundf(quad->top * density), 0.001F));
        CHECK(quadIsCovered(atlas, quad));
        /* The glyph has as many pixels in the atlas as it covers on the display. */
        float atlasWidth = (quad->atlasRight - quad->atlasLeft) * (float)atlas->width;
        CHECK(near(atlasWidth, (quad->right - quad->left) * density, 0.01F));
    }
    /* A size that the atlas lacks lays out nothing. */
    CHECK(fontsLayout(fonts, FONT_ROLE_TEXT, 30, word, 0.0F, 0.0F, quads, QUAD_CAPACITY) == 0);
}

static void testAtlas(Fonts* fonts) {
    CHECK(fontsNeedBake(fonts, 1.0F));
    fontsRequest(fonts, FONT_ROLE_TEXT, 14);
    fontsRequest(fonts, FONT_ROLE_HEADING, 17);
    fontsRequest(fonts, FONT_ROLE_TEXT, 14);
    CHECK(fontsBake(fonts, 1.0F));
    CHECK(!fontsNeedBake(fonts, 1.0F));
    const GraphicsImage* atlas = fontsAtlas(fonts);
    CHECK(atlas->width == 2048 && atlas->height >= 128 && atlas->pixels != NULL);
    checkLayout(fonts, 1.0F);
    int lowHeight = atlas->height;

    /* At twice the density the glyphs have twice the pixels, so the atlas does not shrink. */
    CHECK(fontsNeedBake(fonts, 2.0F));
    CHECK(fontsBake(fonts, 2.0F));
    CHECK(fontsAtlas(fonts)->height >= lowHeight);
    checkLayout(fonts, 2.0F);

    /* A new size outdates the atlas until the next bake. */
    fontsRequest(fonts, FONT_ROLE_HEADING, 34);
    CHECK(fontsNeedBake(fonts, 2.0F));
    CHECK(fontsBake(fonts, 2.0F));
    CHECK(!fontsNeedBake(fonts, 2.0F));
}

/* The words of the shaping tests, written as UTF-8 bytes so that the source stays readable. */
#define HEBREW_SHALOM "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D"
#define HEBREW_SHIN "\xD7\xA9"
#define ARABIC_SALAM "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85"
#define ARABIC_ALAM "\xD8\xB9\xD8\xA7\xD9\x84\xD9\x85"
#define ARABIC_SEEN "\xD8\xB3"
#define ARABIC_LAM "\xD9\x84"
#define ARABIC_ALEF "\xD8\xA7"
#define ARABIC_MEEM "\xD9\x85"

/* A shaped text laid out on the baked atlas, with the quads in the order of their left edges. */
typedef struct LaidOut {
    FontQuad quads[QUAD_CAPACITY];
    uint32_t count;
} LaidOut;

static LaidOut layOut(const Fonts* fonts, const char* text) {
    LaidOut laidOut = {0};
    laidOut.count =
        fontsLayout(fonts, FONT_ROLE_TEXT, 14, text, 0.0F, 40.0F, laidOut.quads, QUAD_CAPACITY);
    return laidOut;
}

/* Tells whether two quads show the same glyph of the atlas. */
static bool sameGlyph(const FontQuad* first, const FontQuad* second) {
    return first->atlasLeft == second->atlasLeft && first->atlasTop == second->atlasTop;
}

/* Returns where the leftmost quad of the text that shows one of the reference's glyphs starts. */
static float leftmostOf(const LaidOut* text, const LaidOut* reference) {
    float leftmost = 1.0e9F;
    for (uint32_t index = 0; index < text->count; index++) {
        for (uint32_t known = 0; known < reference->count; known++) {
            if (sameGlyph(&text->quads[index], &reference->quads[known])) {
                leftmost = fminf(leftmost, text->quads[index].left);
            }
        }
    }
    return leftmost;
}

/* Every text that the shaping tests lay out, so that their glyphs are baked first. */
static const char* const SHAPED_TEXTS[] = {
    HEBREW_SHALOM,
    HEBREW_SHIN,
    HEBREW_SHALOM " 12",
    "12" HEBREW_SHIN,
    "ab " HEBREW_SHALOM " cd",
    ARABIC_SALAM,
    ARABIC_ALAM,
    "x " ARABIC_SALAM " 12 " ARABIC_ALAM,
    "12" ARABIC_SEEN,
};

/*
 * Arabic letters join: a word is narrower than its letters written apart,
 * because every letter takes the form that links it to its neighbours.
 */
static void testArabicJoins(const Fonts* fonts) {
    CHECK(fontsHasGlyph(fonts, FONT_ROLE_TEXT, 0x633) &&
          fontsHasGlyph(fonts, FONT_ROLE_TEXT, 0x5E9));
    float word = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, ARABIC_SALAM);
    float apart = fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, ARABIC_SEEN) +
                  fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, ARABIC_LAM) +
                  fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, ARABIC_ALEF) +
                  fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, ARABIC_MEEM);
    CHECK(word > 10.0F && word < apart);
    /* A span of a shaped text measures like the shorter text. */
    CHECK(near(fontsSpanWidth(fonts, FONT_ROLE_TEXT, 14, ARABIC_SALAM " 12", 8), word, 0.001F));
}

/*
 * A Hebrew word is read from the right, so its first letter lies right of
 * the others. Numbers inside right-to-left text keep their own order but
 * stand where the reading puts them, and a left-to-right paragraph keeps its
 * Latin words around a right-to-left one.
 */
static void testRightToLeftOrder(const Fonts* fonts) {
    LaidOut shalom = layOut(fonts, HEBREW_SHALOM);
    LaidOut shin = layOut(fonts, HEBREW_SHIN);
    CHECK(shalom.count == 4 && shin.count == 1);
    float shinLeft = leftmostOf(&shalom, &shin);
    for (uint32_t index = 0; index < shalom.count; index++) {
        CHECK(shalom.quads[index].left <= shinLeft);
    }

    /* In a Hebrew paragraph the number that follows the word stands left of it. */
    LaidOut digits = layOut(fonts, "12" HEBREW_SHIN);
    LaidOut withNumber = layOut(fonts, HEBREW_SHALOM " 12");
    CHECK(digits.count == 3 && withNumber.count == 6);
    float numberLeft = 1.0e9F;
    float numberRight = -1.0e9F;
    for (uint32_t index = 0; index < withNumber.count; index++) {
        const FontQuad* quad = &withNumber.quads[index];
        if (leftmostOf(&(LaidOut){.quads = {*quad}, .count = 1}, &shalom) > 1.0e8F) {
            numberLeft = fminf(numberLeft, quad->left);
            numberRight = fmaxf(numberRight, quad->right);
        }
    }
    CHECK(numberRight < leftmostOf(&withNumber, &shalom));
    CHECK(numberLeft < numberRight);

    /* In a Latin paragraph the Hebrew word sits between the Latin words, read from the right. */
    LaidOut mixed = layOut(fonts, "ab " HEBREW_SHALOM " cd");
    CHECK(mixed.count == 8);
    float hebrewLeft = leftmostOf(&mixed, &shalom);
    CHECK(mixed.quads[1].right <= hebrewLeft + 0.5F);
    CHECK(leftmostOf(&mixed, &shin) > hebrewLeft &&
          leftmostOf(&mixed, &shin) < mixed.quads[6].left);
}

/*
 * In a Latin paragraph, an Arabic sentence with a number in it is read as
 * one right-to-left stretch: its first word stands rightmost, the number in
 * the middle, and its last word leftmost, right of the Latin word.
 */
static void testArabicSentenceInLatin(const Fonts* fonts) {
    LaidOut salam = layOut(fonts, ARABIC_SALAM);
    LaidOut alam = layOut(fonts, ARABIC_ALAM);
    LaidOut sentence = layOut(fonts, "x " ARABIC_SALAM " 12 " ARABIC_ALAM);
    CHECK(salam.count == 4 && alam.count == 4 && sentence.count == 11);
    float salamLeft = leftmostOf(&sentence, &salam);
    float alamLeft = leftmostOf(&sentence, &alam);
    CHECK(sentence.quads[0].right <= alamLeft + 0.5F);
    CHECK(alamLeft < salamLeft);
    /* The two digits stand between the words, in their own order. */
    uint32_t between = 0;
    for (uint32_t index = 0; index < sentence.count; index++) {
        const FontQuad* quad = &sentence.quads[index];
        between += quad->left > alamLeft && quad->right <= salamLeft + 0.5F &&
                   leftmostOf(&(LaidOut){.quads = {*quad}, .count = 1}, &alam) > 1.0e8F;
    }
    CHECK(between == 2);
}

/*
 * The glyphs of a shaped text enter the atlas only once the text asks for
 * them: before that the layout leaves them out, and the request outdates
 * the atlas until the next bake.
 */
static void testShapedText(Fonts* fonts) {
    fontsRequest(fonts, FONT_ROLE_TEXT, 14);
    CHECK(fontsBake(fonts, 1.0F));
    CHECK(layOut(fonts, HEBREW_SHALOM).count == 0);
    for (size_t index = 0; index < sizeof SHAPED_TEXTS / sizeof SHAPED_TEXTS[0]; index++) {
        fontsRequestText(fonts, FONT_ROLE_TEXT, 14, SHAPED_TEXTS[index]);
    }
    CHECK(fontsNeedBake(fonts, 1.0F));
    CHECK(fontsBake(fonts, 1.0F));
    CHECK(!fontsNeedBake(fonts, 1.0F));
    /* A text that is already cached does not outdate the atlas again. */
    fontsRequestText(fonts, FONT_ROLE_TEXT, 14, HEBREW_SHALOM);
    CHECK(!fontsNeedBake(fonts, 1.0F));
    LaidOut shalom = layOut(fonts, HEBREW_SHALOM);
    for (uint32_t index = 0; index < shalom.count; index++) {
        CHECK(quadIsCovered(fontsAtlas(fonts), &shalom.quads[index]));
    }
    testArabicJoins(fonts);
    testRightToLeftOrder(fonts);
    testArabicSentenceInLatin(fonts);
}

static void testGameWithoutFonts(void) {
    GameDefinitions* definitions = calloc(1, sizeof *definitions);
    CHECK(definitions != NULL);
    char error[512];
    Fonts* fonts =
        fontsLoad(definitions->fonts, testContent(PHANTOM_GAME_FOLDER), error, sizeof error);
    CHECK(fonts != NULL && !fontsAvailable(fonts));
    CHECK(fontsTextWidth(fonts, FONT_ROLE_TEXT, 14, "Ready") == 0.0F);
    fontsDestroy(fonts);
    strcpy(definitions->fonts[FONT_ROLE_TEXT].file, "assets/fonts/missing.ttf");
    definitions->fonts[FONT_ROLE_TEXT].size = 14;
    CHECK(fontsLoad(definitions->fonts, testContent(PHANTOM_GAME_FOLDER), error, sizeof error) ==
          NULL);
    CHECK(strstr(error, "cannot be read") != NULL);
    free(definitions);
}

int main(void) {
    testUtf8Decoding();
    Fonts* fonts = loadFonts();
    CHECK(fontsAvailable(fonts));
    testTurkishGlyphs(fonts);
    testMeasuring(fonts);
    testFitting(fonts);
    testWrapping(fonts);
    testAtlas(fonts);
    fontsDestroy(fonts);
    fonts = loadFonts();
    testShapedText(fonts);
    fontsDestroy(fonts);
    testGameWithoutFonts();
    return EXIT_SUCCESS;
}

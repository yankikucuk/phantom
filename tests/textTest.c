/*
 * Tests the text of the interface without a graphics card: decoding UTF-8
 * with Turkish letters and malformed bytes, measuring texts in the fonts of
 * the test game, fitting them into widths, breaking them into lines without
 * cutting words, and rasterising the glyph atlas at two pixel densities.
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

    /* At twice the density the glyphs have twice the pixels, so the atlas grows. */
    CHECK(fontsNeedBake(fonts, 2.0F));
    CHECK(fontsBake(fonts, 2.0F));
    CHECK(fontsAtlas(fonts)->height > lowHeight);
    checkLayout(fonts, 2.0F);

    /* A new size outdates the atlas until the next bake. */
    fontsRequest(fonts, FONT_ROLE_HEADING, 34);
    CHECK(fontsNeedBake(fonts, 2.0F));
    CHECK(fontsBake(fonts, 2.0F));
    CHECK(!fontsNeedBake(fonts, 2.0F));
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
    testGameWithoutFonts();
    return EXIT_SUCCESS;
}

#pragma once

#include "engine/data/content.h"

#include "engine/data/fontDefinition.h"
#include "engine/platform/graphics.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The fonts of the interface. A game names a TrueType file and its sizes
 * for every role in game.lua, and this module reads the files, measures
 * texts, fits them into boxes, breaks them into lines and rasterises their
 * glyphs into one atlas image through stb_truetype.
 *
 * Sizes are whole window pixels per em, and every measure is in window
 * coordinates, so the layout of the interface is the same on every
 * display. The atlas is rasterised at the pixel density of the display,
 * such as two pixels per window unit on a high-density screen, so each
 * glyph covers exactly the pixels it is drawn on and stays sharp.
 *
 * Texts are UTF-8. The atlas holds the printable characters of Basic
 * Latin, Latin-1 and Latin Extended-A, which cover English, Turkish and
 * most languages written in Latin letters, and a few signs such as dashes,
 * quotes and the ellipsis. A text made only of those characters is drawn
 * glyph by glyph from left to right.
 *
 * Any other text is shaped by kb_text_shape: every character is taken from
 * the first of the role's fonts that has it, its own font first and then
 * its fallbacks, the OpenType rules of the fonts join and place the
 * glyphs, as Arabic needs, and right-to-left runs, such as Arabic or
 * Hebrew, are put into the order in which they are read. Each line finds
 * its direction from its first letter. A character that no font of the
 * role has is drawn as a question mark. The glyphs of shaped texts enter
 * the atlas once a text asks for them through fontsRequestText.
 *
 * The fonts are not safe to use from several threads at once, because
 * measuring a shaped text uses the role's shaper.
 */
typedef struct Fonts Fonts;

/*
 * One glyph laid out on the screen: its rectangle in window coordinates
 * and the matching rectangle of the atlas, whose coordinates run from 0
 * to 1.
 */
typedef struct FontQuad {
    float left;
    float top;
    float right;
    float bottom;
    float atlasLeft;
    float atlasTop;
    float atlasRight;
    float atlasBottom;
} FontQuad;

/* A line of a broken text: the bytes it covers and its width in window coordinates. */
typedef struct FontLine {
    uint32_t start;
    uint32_t length;
    float width;
} FontLine;

/*
 * Reads the font files of the roles and their fallbacks, one definition per
 * role in the order of FontRole, relative to a game folder, found in the
 * content folders. A file that several roles name is read once. A role
 * without a file of its own uses the fonts of the other role, and a game
 * without any font gets fonts that measure every text as empty and draw
 * nothing. It returns NULL and writes the reason into the error buffer
 * when a file cannot be read or is not a font. The caller owns the result
 * and releases it with fontsDestroy.
 */
Fonts* fontsLoad(const FontDefinition definitions[FONT_ROLE_COUNT], const ContentFolders* content,
                 char* error, size_t errorCapacity);

/* Releases the fonts, their files and their atlas. */
void fontsDestroy(Fonts* fonts);

/* Tells whether any font was loaded, so that text can be drawn at all. */
bool fontsAvailable(const Fonts* fonts);

/* Returns the size of the role as the game gives it, in window pixels per em. */
uint32_t fontsSize(const Fonts* fonts, FontRole role);

/* Returns the smallest size to which a text of the role may shrink. */
uint32_t fontsSmallest(const Fonts* fonts, FontRole role);

/* Returns how far the tallest letters of the role reach above the baseline. */
float fontsAscent(const Fonts* fonts, FontRole role, uint32_t size);

/* Returns the distance from one baseline to the next for the role and the size. */
float fontsLineHeight(const Fonts* fonts, FontRole role, uint32_t size);

/* Tells whether a font of the role, its own or a fallback, has a glyph for the character. */
bool fontsHasGlyph(const Fonts* fonts, FontRole role, uint32_t codepoint);

/* Measures the width of a text in the role and the size. */
float fontsTextWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text);

/* Measures the width of the first bytes of a text, which must end between two characters. */
float fontsSpanWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text,
                     uint32_t length);

/*
 * Returns the largest size, from the role's size down to its smallest,
 * at which the text is no wider than the width, or zero when it is too
 * wide even at the smallest size.
 */
uint32_t fontsFitSize(const Fonts* fonts, FontRole role, const char* text, float width);

/*
 * Breaks a text into lines no wider than the width, between words, and at
 * every line break of the text. A single word that is wider than the width
 * keeps a line of its own, which is then wider than the width, so a word is
 * never cut. It writes at most the capacity of lines and returns how many
 * lines the whole text needs.
 */
uint32_t fontsWrap(const Fonts* fonts, FontRole role, uint32_t size, const char* text, float width,
                   FontLine* lines, uint32_t capacity);

/*
 * Makes sure that the next atlas holds the glyphs of the role at the size.
 * A size that is new marks the atlas as outdated. At most a few dozen sizes
 * are kept, and further ones are ignored.
 */
void fontsRequest(Fonts* fonts, FontRole role, uint32_t size);

/*
 * Makes sure that the next atlas holds the glyphs of the role at the size
 * and, when the text is shaped, every glyph that the text needs. The
 * glyphs of shaped texts are kept in a cache of a few thousand glyphs, and
 * further ones are ignored.
 */
void fontsRequestText(Fonts* fonts, FontRole role, uint32_t size, const char* text);

/*
 * Tells whether the atlas lacks a requested size or glyph, or was
 * rasterised for another density.
 */
bool fontsNeedBake(const Fonts* fonts, float density);

/*
 * Rasterises every requested size into a new atlas for the pixel density.
 * It returns false when memory runs out, and the old atlas stays then.
 */
bool fontsBake(Fonts* fonts, float density);

/*
 * Returns the atlas: one byte per pixel, how much of the pixel a glyph
 * covers, which the text shader draws as the alpha of white glyphs. Its
 * values change with every bake.
 */
const GraphicsCoverage* fontsAtlas(const Fonts* fonts);

/*
 * Lays out a text with its pen starting at the left edge of the baseline
 * and writes the quads of its visible glyphs, at most the capacity of
 * them. Each glyph lands on whole pixels of the display. A size that the
 * atlas lacks lays out nothing, and a glyph of a shaped text that it lacks
 * is left out. It returns the number of quads written.
 */
uint32_t fontsLayout(const Fonts* fonts, FontRole role, uint32_t size, const char* text, float left,
                     float baseline, FontQuad* quads, uint32_t capacity);

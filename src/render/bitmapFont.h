#pragma once

#include <stdint.h>

/*
 * A small bitmap font for the interface, with capital letters, digits and
 * a few signs, each glyph five pixels wide and seven high. The glyphs are
 * part of the engine's own source, so the font needs no file, no library
 * and no licence of its own. Small letters are drawn as capitals, and a
 * character that the font lacks is drawn as a question mark.
 *
 * Text is drawn as plain rectangles, one for each run of lit pixels in a
 * row, so it stays sharp at every whole pixel size and on every display.
 */

enum {
    FONT_GLYPH_WIDTH = 5,
    FONT_GLYPH_HEIGHT = 7,
    /* Each character advances the pen by its width and one pixel of space. */
    FONT_ADVANCE = FONT_GLYPH_WIDTH + 1,
};

/*
 * Returns the seven rows of a character's glyph, from the top row down.
 * The bit 1 << 4 of a row is its leftmost pixel and the bit 1 its
 * rightmost.
 */
const uint8_t* bitmapFontGlyph(char character);

/* Returns how wide a text is when every font pixel is the given number of screen pixels. */
float bitmapFontTextWidth(const char* text, float pixel);

#pragma once

#include <stdint.h>

/*
 * Decoding of UTF-8, the encoding of every text that the interface writes,
 * so names and messages may hold letters of any language, such as the
 * Turkish ğ, ı, İ and ş.
 */

enum {
    /* A malformed sequence decodes as this character, which fonts draw as a box or a sign. */
    UTF8_REPLACEMENT = 0xFFFD,
};

/*
 * Decodes the character at the cursor and moves the cursor past it. It
 * returns zero at the terminating zero byte and leaves the cursor there. A
 * malformed sequence, such as a stray continuation byte, an overlong form,
 * a surrogate or a value beyond U+10FFFF, decodes as UTF8_REPLACEMENT and
 * consumes one byte, so decoding always makes progress.
 */
uint32_t utf8Next(const char** cursor);

/* Counts the characters of a text, each malformed byte counting as one. */
uint32_t utf8Length(const char* text);

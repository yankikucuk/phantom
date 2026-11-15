/*
 * Compiles the implementations of stb_truetype and stb_rect_pack, which
 * the headers hold behind their implementation macros. This file belongs to
 * Phantom, not to the upstream libraries, and it is the only place that
 * defines the macros, so the functions exist exactly once in the program.
 *
 * stb_rect_pack comes first: stb_truetype then packs the glyph atlas with
 * its skyline packer instead of a plain row packer, and the rectangle type
 * becomes complete, so the fonts can pack glyphs that they name by glyph
 * number rather than by character.
 */

#define STB_RECT_PACK_IMPLEMENTATION
#include "stb_rect_pack.h"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

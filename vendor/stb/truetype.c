/*
 * Compiles the implementation of stb_truetype, which the header holds
 * behind STB_TRUETYPE_IMPLEMENTATION. This file belongs to Phantom, not to
 * the upstream library, and it is the only place that defines the macro,
 * so the functions exist exactly once in the program.
 */

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

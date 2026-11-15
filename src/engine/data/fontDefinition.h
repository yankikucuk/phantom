#pragma once

#include "engine/data/names.h"

#include <stdint.h>

/*
 * The roles in which the interface writes text. Each role uses a font that
 * the game chooses, so the look of the text belongs to the game's data.
 */
typedef enum FontRole {
    /* Labels, buttons, tooltips, messages and the text of missions. */
    FONT_ROLE_TEXT,
    /* Headings and numbers, such as the stock, the power and titles. */
    FONT_ROLE_HEADING,
    FONT_ROLE_COUNT,
} FontRole;

/*
 * The font of one role: a TrueType file inside the game folder, its size in
 * window pixels per em, and the smallest size to which the interface may
 * shrink a text so that it fits. A role whose file is empty has no font of
 * its own. Only drawing and the interface read the fonts.
 */
typedef struct FontDefinition {
    char file[DEFINITIONS_PATH_CAPACITY];
    uint32_t size;
    uint32_t smallest;
} FontDefinition;

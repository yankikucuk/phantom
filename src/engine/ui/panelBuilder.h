#pragma once

#include "engine/render/fonts.h"
#include "engine/render/panel.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The panel builder collects the boxes, texts and icons that the interface
 * shows over the map, such as the sidebar and the mission's objectives, as
 * the items of one panel for the renderer. It measures texts with the
 * game's fonts so it can centre them, shrink them to fit and break them
 * into lines. A text that does not fit even at its role's smallest size is
 * shortened with an ellipsis, so a cut is always visible and never silent.
 *
 * The fonts may be NULL, as in tests that lay out an interface without
 * drawing it. Texts then measure as empty and are drawn at size zero,
 * which the renderer skips.
 */

enum {
    PANEL_MAX_ITEMS = 768,
};

/* A rectangle of a panel in window coordinates. */
typedef struct PanelBox {
    float left;
    float top;
    float width;
    float height;
} PanelBox;

/* The items of a panel in the order in which they are drawn. */
typedef struct PanelList {
    uint32_t count;
    PanelItem items[PANEL_MAX_ITEMS];
} PanelList;

/* How one line of text fits into a width: the size it takes and the text as it is drawn. */
typedef struct PanelFit {
    uint32_t size;
    /* This is true when even the smallest size was too large and the text ends in an ellipsis. */
    bool shortened;
    char text[PANEL_TEXT_CAPACITY];
} PanelFit;

/* Returns the box with the given corner and size. */
PanelBox panelBox(float left, float top, float width, float height);

/* Adds an image item that shows the texture over the box. */
void panelAddImage(PanelList* list, const GraphicsTexture* texture, PanelBox area);

/* Empties the list for the next frame. */
void panelClear(PanelList* list);

/* Adds an item, which is dropped when the list is full. */
void panelAddItem(PanelList* list, PanelItem item);

/* Adds a box filled with the colour. */
void panelAddBox(PanelList* list, PanelBox area, Color color);

/* Adds one line of text whose line box has its top left corner at the point. */
void panelAddText(PanelList* list, FontRole role, uint32_t size, const char* text, float left,
                  float top, Color color);

/* Measures a text, or returns zero without fonts. */
float panelTextWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text);

/* Returns the height of a line of the role at the size, or zero without fonts. */
float panelLineHeight(const Fonts* fonts, FontRole role, uint32_t size);

/* Adds one line of text that is centred in the box. */
void panelAddCentredText(PanelList* list, const Fonts* fonts, FontRole role, uint32_t size,
                         const char* text, PanelBox area, Color color);

/*
 * Fits one line of text into the width: at the role's size when it fits,
 * at a smaller size down to the role's smallest when that fits, and
 * otherwise at the smallest size, shortened to end in an ellipsis.
 */
PanelFit panelFitLine(const Fonts* fonts, FontRole role, const char* text, float width);

/* Fits one line of text into the box, as panelFitLine does, and centres it there. */
void panelAddFittedText(PanelList* list, const Fonts* fonts, FontRole role, const char* text,
                        PanelBox area, Color color);

/*
 * Adds a text broken into lines no wider than the width, starting at the
 * point, with at most the given number of lines. When the text needs more,
 * the last line shown ends in an ellipsis. It returns the number of lines
 * added.
 */
uint32_t panelAddWrappedText(PanelList* list, const Fonts* fonts, FontRole role, uint32_t size,
                             const char* text, float left, float top, float width,
                             uint32_t maxLines, Color color);

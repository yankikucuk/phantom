#pragma once

#include "engine/render/fonts.h"
#include "engine/ui/panelBuilder.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Tooltips: a short text that appears in a box beside the mouse once it
 * has rested on something for a moment, and goes as soon as the mouse
 * leaves it. A tooltip belongs to whatever the program marks as hovered
 * each frame, by a key of its choosing, so widgets, a sidebar's buttons and
 * anything else can share one. Each frame the program begins it with the
 * frame's length, marks what lies under the mouse with tooltipHover, ends
 * the frame with tooltipEnd, and describes it last, so the box lies over
 * everything else; describing it again in the same frame draws the same.
 */

enum {
    /* A tooltip's text holds at most this many bytes. */
    TOOLTIP_TEXT_CAPACITY = 256,
};

/* The mouse rests this many seconds on a thing before its tooltip shows. */
static const float TOOLTIP_DELAY_SECONDS = 0.5F;

typedef struct Tooltip {
    /* What the mouse rests on, by its key, or zero for nothing, and for how long. */
    uint32_t key;
    float restedSeconds;
    /* Whether something was hovered in this frame, and its text. */
    bool hovered;
    char text[TOOLTIP_TEXT_CAPACITY];
    float frameSeconds;
} Tooltip;

/* Starts a frame that lasted the given number of seconds. */
void tooltipBegin(Tooltip* tooltip, float seconds);

/*
 * Marks the thing of the key, which must not be zero, as lying under the
 * mouse in this frame, with the text of its tooltip. The last mark of a
 * frame wins. Resting on the same key frame after frame counts toward the
 * delay; another key starts it again.
 */
void tooltipHover(Tooltip* tooltip, uint32_t key, const char* text);

/* Tells whether the tooltip shows in this frame: something is hovered and has waited long enough.
 */
bool tooltipShows(const Tooltip* tooltip);

/* Ends the frame: counts its time toward the delay, or forgets what is no longer hovered. */
void tooltipEnd(Tooltip* tooltip);

/*
 * Adds the tooltip's box beside the mouse when it shows, its text wrapped
 * to a moderate width, kept within the screen of the given size. Without
 * fonts nothing is drawn.
 */
void tooltipDescribe(const Tooltip* tooltip, PanelList* list, const Fonts* fonts, float mouseX,
                     float mouseY, float screenWidth, float screenHeight);

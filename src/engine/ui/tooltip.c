#include "engine/ui/tooltip.h"

#include <stdio.h>
#include <string.h>

static const Color TOOLTIP_EDGE = {120, 126, 140, 255};
static const Color TOOLTIP_BACK = {24, 26, 31, 240};
static const Color TOOLTIP_TEXT = {232, 234, 238, 255};

/* The box keeps this room around its text, and lies this far below and right of the mouse. */
static const float TOOLTIP_MARGIN = 6.0F;
static const float MOUSE_GAP_X = 14.0F;
static const float MOUSE_GAP_Y = 20.0F;
/* Lines are wrapped to at most this width, and a tooltip has at most this many lines. */
static const float TOOLTIP_WIDTH = 320.0F;
enum {
    TOOLTIP_MAX_LINES = 6,
};

void tooltipBegin(Tooltip* tooltip, float seconds) {
    tooltip->hovered = false;
    tooltip->frameSeconds = seconds;
}

void tooltipHover(Tooltip* tooltip, uint32_t key, const char* text) {
    if (key == 0 || text == NULL || text[0] == '\0') {
        return;
    }
    if (key != tooltip->key) {
        tooltip->key = key;
        tooltip->restedSeconds = 0.0F;
    }
    tooltip->hovered = true;
    snprintf(tooltip->text, sizeof tooltip->text, "%s", text);
}

bool tooltipShows(const Tooltip* tooltip) {
    return tooltip->hovered && tooltip->restedSeconds >= TOOLTIP_DELAY_SECONDS;
}

static float clampTo(float value, float smallest, float largest) {
    if (value > largest) {
        value = largest;
    }
    return value < smallest ? smallest : value;
}

/* Adds the box and the wrapped lines of the text beside the mouse, within the screen. */
static void addBox(const Tooltip* tooltip, PanelList* list, const Fonts* fonts, float mouseX,
                   float mouseY, float screenWidth, float screenHeight) {
    uint32_t size = fontsSize(fonts, FONT_ROLE_TEXT);
    FontLine lines[TOOLTIP_MAX_LINES];
    uint32_t needed = fontsWrap(fonts, FONT_ROLE_TEXT, size, tooltip->text, TOOLTIP_WIDTH, lines,
                                TOOLTIP_MAX_LINES);
    uint32_t count = needed < TOOLTIP_MAX_LINES ? needed : TOOLTIP_MAX_LINES;
    float widest = 0.0F;
    for (uint32_t line = 0; line < count; line++) {
        widest = lines[line].width > widest ? lines[line].width : widest;
    }
    float lineHeight = fontsLineHeight(fonts, FONT_ROLE_TEXT, size);
    float width = widest + 2.0F * TOOLTIP_MARGIN;
    float height = (float)count * lineHeight + 2.0F * TOOLTIP_MARGIN;
    float left = clampTo(mouseX + MOUSE_GAP_X, 0.0F, screenWidth - width);
    float top = mouseY + MOUSE_GAP_Y;
    /* A box that would leave the bottom of the screen goes above the mouse instead. */
    if (top + height > screenHeight) {
        top = clampTo(mouseY - height - TOOLTIP_MARGIN, 0.0F, screenHeight - height);
    }
    panelAddBox(list, panelBox(left - 1.0F, top - 1.0F, width + 2.0F, height + 2.0F), TOOLTIP_EDGE);
    panelAddBox(list, panelBox(left, top, width, height), TOOLTIP_BACK);
    panelAddWrappedText(list, fonts, FONT_ROLE_TEXT, size, tooltip->text, left + TOOLTIP_MARGIN,
                        top + TOOLTIP_MARGIN, TOOLTIP_WIDTH, TOOLTIP_MAX_LINES, TOOLTIP_TEXT);
}

void tooltipEnd(Tooltip* tooltip) {
    if (!tooltip->hovered) {
        tooltip->key = 0;
        tooltip->restedSeconds = 0.0F;
        return;
    }
    tooltip->restedSeconds += tooltip->frameSeconds;
}

void tooltipDescribe(const Tooltip* tooltip, PanelList* list, const Fonts* fonts, float mouseX,
                     float mouseY, float screenWidth, float screenHeight) {
    if (tooltipShows(tooltip) && fonts != NULL) {
        addBox(tooltip, list, fonts, mouseX, mouseY, screenWidth, screenHeight);
    }
}

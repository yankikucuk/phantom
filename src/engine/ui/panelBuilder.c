#include "engine/ui/panelBuilder.h"

#include "engine/render/utf8.h"

#include <stdio.h>
#include <string.h>

/* The ellipsis that ends a shortened text, in UTF-8. */
static const char ELLIPSIS[] = "\xE2\x80\xA6";

/* Tells whether a byte starts a character rather than continuing one. */
static bool startsCharacter(char byte) {
    return ((unsigned char)byte & 0xC0) != 0x80;
}

/*
 * Copies the first bytes of a text into a buffer of the given capacity.
 * When they do not fit, the copy ends at the last whole character that
 * does, so it never ends inside a character.
 */
static void copyBytes(char* buffer, size_t capacity, const char* text, size_t length) {
    if (length >= capacity) {
        length = capacity - 1;
        while (length > 0 && !startsCharacter(text[length])) {
            length--;
        }
    }
    memcpy(buffer, text, length);
    buffer[length] = '\0';
}

PanelBox panelBox(float left, float top, float width, float height) {
    return (PanelBox){left, top, width, height};
}

void panelClear(PanelList* list) {
    list->count = 0;
}

void panelAddImage(PanelList* list, const GraphicsTexture* texture, PanelBox area) {
    panelAddItem(list, (PanelItem){.kind = PANEL_IMAGE,
                                   .left = area.left,
                                   .top = area.top,
                                   .width = area.width,
                                   .height = area.height,
                                   .color = {255, 255, 255, 255},
                                   .texture = texture});
}

void panelAddItem(PanelList* list, PanelItem item) {
    if (list->count < PANEL_MAX_ITEMS) {
        list->items[list->count++] = item;
    }
}

void panelAddBox(PanelList* list, PanelBox area, Color color) {
    panelAddItem(list, (PanelItem){.kind = PANEL_BOX,
                                   .left = area.left,
                                   .top = area.top,
                                   .width = area.width,
                                   .height = area.height,
                                   .color = color});
}

void panelAddText(PanelList* list, FontRole role, uint32_t size, const char* text, float left,
                  float top, Color color) {
    PanelItem item = {.kind = PANEL_TEXT,
                      .left = left,
                      .top = top,
                      .color = color,
                      .font = (uint8_t)role,
                      .fontSize = (uint16_t)size};
    snprintf(item.text, sizeof item.text, "%s", text);
    panelAddItem(list, item);
}

float panelTextWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text) {
    return fonts == NULL ? 0.0F : fontsTextWidth(fonts, role, size, text);
}

float panelLineHeight(const Fonts* fonts, FontRole role, uint32_t size) {
    return fonts == NULL ? 0.0F : fontsLineHeight(fonts, role, size);
}

/*
 * Centres a line in the box. The line box is as high as the font's line,
 * so the letters sit in the optical middle whatever their size.
 */
void panelAddCentredText(PanelList* list, const Fonts* fonts, FontRole role, uint32_t size,
                         const char* text, PanelBox area, Color color) {
    float width = panelTextWidth(fonts, role, size, text);
    float height = panelLineHeight(fonts, role, size);
    panelAddText(list, role, size, text, area.left + (area.width - width) / 2.0F,
                 area.top + (area.height - height) / 2.0F, color);
}

/*
 * Writes the longest start of the text, cut between characters and without
 * trailing spaces, that fits into the width together with an ellipsis.
 */
static void shortenToWidth(const Fonts* fonts, FontRole role, uint32_t size, const char* text,
                           float width, char* buffer, size_t capacity) {
    size_t room = capacity - sizeof ELLIPSIS;
    size_t best = 0;
    const char* cursor = text;
    while (utf8Next(&cursor) != 0 && (size_t)(cursor - text) <= room) {
        char candidate[PANEL_TEXT_CAPACITY];
        size_t length = (size_t)(cursor - text);
        snprintf(candidate, sizeof candidate, "%.*s%s", (int)length, text, ELLIPSIS);
        if (panelTextWidth(fonts, role, size, candidate) > width) {
            break;
        }
        best = length;
    }
    while (best > 0 && text[best - 1] == ' ') {
        best--;
    }
    snprintf(buffer, capacity, "%.*s%s", (int)best, text, ELLIPSIS);
}

PanelFit panelFitLine(const Fonts* fonts, FontRole role, const char* text, float width) {
    PanelFit fit = {0};
    snprintf(fit.text, sizeof fit.text, "%s", text);
    if (fonts == NULL) {
        return fit;
    }
    fit.size = fontsFitSize(fonts, role, text, width);
    if (fit.size == 0) {
        fit.size = fontsSmallest(fonts, role);
        fit.shortened = true;
        shortenToWidth(fonts, role, fit.size, text, width, fit.text, sizeof fit.text);
    }
    return fit;
}

void panelAddFittedText(PanelList* list, const Fonts* fonts, FontRole role, const char* text,
                        PanelBox area, Color color) {
    PanelFit fit = panelFitLine(fonts, role, text, area.width);
    panelAddCentredText(list, fonts, role, fit.size, fit.text, area, color);
}

uint32_t panelAddWrappedText(PanelList* list, const Fonts* fonts, FontRole role, uint32_t size,
                             const char* text, float left, float top, float width,
                             uint32_t maxLines, Color color) {
    if (fonts == NULL || maxLines == 0) {
        return 0;
    }
    FontLine lines[PANEL_MAX_ITEMS / 8];
    uint32_t capacity = maxLines < sizeof lines / sizeof lines[0]
                            ? maxLines
                            : (uint32_t)(sizeof lines / sizeof lines[0]);
    uint32_t needed = fontsWrap(fonts, role, size, text, width, lines, capacity);
    uint32_t shown = needed < capacity ? needed : capacity;
    float lineHeight = fontsLineHeight(fonts, role, size);
    for (uint32_t line = 0; line < shown; line++) {
        char content[PANEL_TEXT_CAPACITY];
        copyBytes(content, sizeof content, text + lines[line].start, lines[line].length);
        bool moreFollow = line + 1 == shown && needed > shown;
        char drawn[PANEL_TEXT_CAPACITY];
        snprintf(drawn, sizeof drawn, "%s%s", content, moreFollow ? ELLIPSIS : "");
        /* A line that holds a single overlong word, or whose ellipsis does not fit, is shortened.
         */
        if (panelTextWidth(fonts, role, size, drawn) > width) {
            shortenToWidth(fonts, role, size, content, width, drawn, sizeof drawn);
        }
        panelAddText(list, role, size, drawn, left, top + (float)line * lineHeight, color);
    }
    return shown;
}

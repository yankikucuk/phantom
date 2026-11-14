#include "interface/widgets.h"

#include <stdio.h>
#include <string.h>

static const Color WIDGET_BACK = {40, 44, 52, 255};
static const Color WIDGET_HOVER = {54, 59, 70, 255};
static const Color WIDGET_LIT = {74, 82, 98, 255};
static const Color WIDGET_EDGE = {70, 76, 88, 255};
static const Color WIDGET_FILL = {92, 142, 214, 255};
static const Color WIDGET_TEXT = {226, 228, 232, 255};
static const Color WIDGET_FAINT = {150, 154, 162, 255};
static const Color WIDGET_CARET = {250, 228, 120, 255};

/* The room between a widget's edge and its text, in window pixels. */
static const float INNER_MARGIN = 6.0F;
static const float CARET_WIDTH = 2.0F;
static const float EDGE_WIDTH = 1.0F;

void widgetsBegin(WidgetContext* context, PanelList* list, const Fonts* fonts,
                  const PlatformInput* input) {
    context->list = list;
    context->fonts = fonts;
    context->input = input;
    context->mouseUsed = false;
    context->keyboardUsed = false;
}

bool widgetsEnd(WidgetContext* context) {
    /* A click anywhere but on the focused field, on another widget too, lets go of the keyboard. */
    if (context->input->leftPressed && context->held != context->focused) {
        context->focused = 0;
    }
    if (context->input->leftReleased) {
        context->held = 0;
    }
    bool wanted = widgetsWantText(context);
    bool changed = wanted != context->typing;
    context->typing = wanted;
    return changed;
}

bool widgetsWantText(const WidgetContext* context) {
    return context->focused != 0;
}

static bool mouseOver(const WidgetContext* context, PanelBox box) {
    const PlatformInput* input = context->input;
    return input->mouseInWindow && input->mouseX >= box.left &&
           input->mouseX < box.left + box.width && input->mouseY >= box.top &&
           input->mouseY < box.top + box.height;
}

/*
 * Notes the mouse over a widget and takes the button when it goes down
 * there. It returns true while the widget holds the mouse.
 */
static bool trackMouse(WidgetContext* context, uint32_t id, PanelBox box) {
    bool over = mouseOver(context, box);
    if (over) {
        context->mouseUsed = true;
        if (context->input->leftPressed) {
            context->held = id;
        }
    }
    if (context->held == id) {
        context->mouseUsed = true;
        return true;
    }
    return false;
}

static uint32_t textSize(const WidgetContext* context) {
    return context->fonts != NULL ? fontsSize(context->fonts, FONT_ROLE_TEXT) : 0;
}

/* Writes a line of text with its left end at the margin, in the middle of the box's height. */
static void addLabel(WidgetContext* context, PanelBox box, const char* text, Color color) {
    PanelBox inside = {box.left + INNER_MARGIN, box.top, box.width - 2.0F * INNER_MARGIN,
                       box.height};
    float lineHeight = panelLineHeight(context->fonts, FONT_ROLE_TEXT, textSize(context));
    PanelFit fit = context->fonts != NULL
                       ? panelFitLine(context->fonts, FONT_ROLE_TEXT, text, inside.width)
                       : (PanelFit){0};
    if (context->fonts == NULL) {
        snprintf(fit.text, sizeof fit.text, "%s", text);
    }
    panelAddText(context->list, FONT_ROLE_TEXT, fit.size, fit.text, inside.left,
                 box.top + (box.height - lineHeight) / 2.0F, color);
}

static void addFrame(WidgetContext* context, PanelBox box, Color back) {
    panelAddBox(context->list, box, WIDGET_EDGE);
    panelAddBox(context->list,
                panelBox(box.left + EDGE_WIDTH, box.top + EDGE_WIDTH, box.width - 2 * EDGE_WIDTH,
                         box.height - 2 * EDGE_WIDTH),
                back);
}

bool widgetButton(WidgetContext* context, uint32_t id, PanelBox box, const char* label,
                  bool selected) {
    bool held = trackMouse(context, id, box);
    bool over = mouseOver(context, box);
    bool clicked = held && over && context->input->leftReleased;
    Color back = selected ? WIDGET_LIT : (over ? WIDGET_HOVER : WIDGET_BACK);
    addFrame(context, box, back);
    addLabel(context, box, label, WIDGET_TEXT);
    return clicked;
}

bool widgetSlider(WidgetContext* context, uint32_t id, PanelBox box, const char* label,
                  float* value, float minimum, float maximum) {
    bool held = trackMouse(context, id, box);
    float before = *value;
    if (held && context->input->leftDown && box.width > 0.0F && maximum > minimum) {
        float share = (context->input->mouseX - box.left) / box.width;
        share = share < 0.0F ? 0.0F : (share > 1.0F ? 1.0F : share);
        *value = minimum + share * (maximum - minimum);
    }
    float share = maximum > minimum ? (*value - minimum) / (maximum - minimum) : 0.0F;
    addFrame(context, box, mouseOver(context, box) ? WIDGET_HOVER : WIDGET_BACK);
    panelAddBox(context->list,
                panelBox(box.left + EDGE_WIDTH, box.top + EDGE_WIDTH,
                         (box.width - 2 * EDGE_WIDTH) * share, box.height - 2 * EDGE_WIDTH),
                WIDGET_FILL);
    char text[PANEL_TEXT_CAPACITY];
    snprintf(text, sizeof text, "%s  %.2f", label, (double)*value);
    addLabel(context, box, text, WIDGET_TEXT);
    return *value != before;
}

/* Tells whether a byte continues a UTF-8 character rather than starting one. */
static bool continuesCharacter(char byte) {
    return ((unsigned char)byte & 0xC0U) == 0x80U;
}

static uint32_t previousCharacter(const char* text, uint32_t at) {
    while (at > 0) {
        at--;
        if (!continuesCharacter(text[at])) {
            break;
        }
    }
    return at;
}

static uint32_t nextCharacter(const char* text, uint32_t at) {
    size_t length = strlen(text);
    if (at < length) {
        at++;
        while (at < length && continuesCharacter(text[at])) {
            at++;
        }
    }
    return at;
}

/* Inserts the typed text at the cursor when it fits whole, as text fields hold no partial input. */
static bool insertTyped(WidgetContext* context, char* text, size_t capacity) {
    size_t typed = strlen(context->input->text);
    size_t length = strlen(text);
    if (typed == 0 || length + typed + 1 > capacity) {
        return false;
    }
    memmove(text + context->cursor + typed, text + context->cursor, length - context->cursor + 1);
    memcpy(text + context->cursor, context->input->text, typed);
    context->cursor += (uint32_t)typed;
    return true;
}

/* Removes the bytes from one place to another of the text. */
static void removeSpan(char* text, uint32_t from, uint32_t to) {
    memmove(text + from, text + to, strlen(text) - to + 1);
}

/* Applies the keys of one frame to the focused field. It returns true when the text changed. */
static bool editText(WidgetContext* context, char* text, size_t capacity) {
    const bool* pressed = context->input->keysPressed;
    uint32_t length = (uint32_t)strlen(text);
    context->cursor = context->cursor > length ? length : context->cursor;
    bool changed = insertTyped(context, text, capacity);
    if (pressed[PLATFORM_KEY_BACKSPACE] && context->cursor > 0) {
        uint32_t from = previousCharacter(text, context->cursor);
        removeSpan(text, from, context->cursor);
        context->cursor = from;
        changed = true;
    }
    if (pressed[PLATFORM_KEY_DELETE] && context->cursor < strlen(text)) {
        removeSpan(text, context->cursor, nextCharacter(text, context->cursor));
        changed = true;
    }
    if (pressed[PLATFORM_KEY_LEFT]) {
        context->cursor = previousCharacter(text, context->cursor);
    }
    if (pressed[PLATFORM_KEY_RIGHT]) {
        context->cursor = nextCharacter(text, context->cursor);
    }
    if (pressed[PLATFORM_KEY_HOME]) {
        context->cursor = 0;
    }
    if (pressed[PLATFORM_KEY_END]) {
        context->cursor = (uint32_t)strlen(text);
    }
    if (pressed[PLATFORM_KEY_ENTER] || pressed[PLATFORM_KEY_ESCAPE] || pressed[PLATFORM_KEY_TAB]) {
        context->focused = 0;
    }
    return changed;
}

/*
 * Returns the first byte of the text to draw, so that the part up to the
 * cursor fits in the width and the cursor stays in sight.
 */
static uint32_t firstShown(const WidgetContext* context, const char* text, float width) {
    uint32_t first = 0;
    uint32_t size = textSize(context);
    while (context->fonts != NULL && first < context->cursor &&
           fontsSpanWidth(context->fonts, FONT_ROLE_TEXT, size, text + first,
                          context->cursor - first) > width) {
        first = nextCharacter(text, first);
    }
    return first;
}

bool widgetTextField(WidgetContext* context, uint32_t id, PanelBox box, char* text,
                     size_t capacity) {
    capacity = capacity < WIDGET_TEXT_CAPACITY ? capacity : WIDGET_TEXT_CAPACITY;
    bool held = trackMouse(context, id, box);
    if (held && context->input->leftPressed && context->focused != id) {
        context->focused = id;
        context->cursor = (uint32_t)strlen(text);
    }
    bool focused = context->focused == id;
    bool changed = focused && editText(context, text, capacity);
    focused = context->focused == id;
    context->keyboardUsed |= focused;
    addFrame(context, box, focused ? WIDGET_LIT : WIDGET_BACK);
    float inner = box.width - 2.0F * INNER_MARGIN;
    uint32_t first = focused ? firstShown(context, text, inner) : 0;
    addLabel(context, box, text + first, WIDGET_TEXT);
    if (focused) {
        float caretLeft = box.left + INNER_MARGIN;
        if (context->fonts != NULL) {
            caretLeft += fontsSpanWidth(context->fonts, FONT_ROLE_TEXT, textSize(context),
                                        text + first, context->cursor - first);
        }
        panelAddBox(context->list,
                    panelBox(caretLeft, box.top + INNER_MARGIN / 2.0F, CARET_WIDTH,
                             box.height - INNER_MARGIN),
                    WIDGET_CARET);
    }
    return changed;
}

int32_t widgetList(WidgetContext* context, uint32_t id, PanelBox box, float rowHeight,
                   const char* const* labels, uint32_t count, int32_t selected, uint32_t* scroll) {
    uint32_t visible = rowHeight > 0.0F ? (uint32_t)(box.height / rowHeight) : 0;
    uint32_t lastScroll = count > visible ? count - visible : 0;
    bool over = mouseOver(context, box);
    if (over && context->input->wheel != 0.0F) {
        int32_t moved = (int32_t)*scroll - (int32_t)context->input->wheel;
        *scroll = moved < 0 ? 0 : (uint32_t)moved;
    }
    *scroll = *scroll > lastScroll ? lastScroll : *scroll;
    bool held = trackMouse(context, id, box);
    int32_t chosen = selected;
    if (held && over && context->input->leftPressed) {
        uint32_t row = *scroll + (uint32_t)((context->input->mouseY - box.top) / rowHeight);
        chosen = row < count ? (int32_t)row : selected;
    }
    addFrame(context, box, WIDGET_BACK);
    for (uint32_t shown = 0; shown < visible && *scroll + shown < count; shown++) {
        uint32_t row = *scroll + shown;
        PanelBox rowBox = {box.left + EDGE_WIDTH, box.top + (float)shown * rowHeight,
                           box.width - 2 * EDGE_WIDTH, rowHeight};
        if ((int32_t)row == chosen) {
            panelAddBox(context->list, rowBox, WIDGET_LIT);
        }
        addLabel(context, rowBox, labels[row], (int32_t)row == chosen ? WIDGET_TEXT : WIDGET_FAINT);
    }
    return chosen;
}

#pragma once

#include "engine/platform/platform.h"
#include "engine/ui/panelBuilder.h"
#include "engine/ui/tooltip.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The widgets of tool windows such as the map editor's: buttons, sliders,
 * one-line text fields and scrolling lists, drawn as the items of a panel.
 * They are immediate: each frame the program calls them again with its
 * own values, and a widget draws itself and tells what the user did, so
 * no widget keeps a copy of what it shows. The context remembers only
 * which widget the mouse holds or the keyboard types into, by the number
 * the program gives each widget; numbers must be unique and not zero.
 *
 * Without fonts, as in tests, texts measure as empty, so a widget still
 * answers to the mouse and the keyboard.
 *
 * A widget may carry a tooltip, which shows once the mouse has rested on
 * it for a moment and is drawn over everything when the frame ends. A list
 * that was clicked takes the arrow keys, Page Up, Page Down, Home and End
 * until a click elsewhere.
 */

enum {
    /* A text field edits at most this many bytes, one line of a panel's text. */
    WIDGET_TEXT_CAPACITY = PANEL_TEXT_CAPACITY,
};

/* What a frame of widgets needs to know besides the input: its length and the screen's size. */
typedef struct WidgetFrame {
    float seconds;
    float screenWidth;
    float screenHeight;
} WidgetFrame;

typedef struct WidgetContext {
    PanelList* list;
    const Fonts* fonts;
    const PlatformInput* input;
    WidgetFrame frame;
    Tooltip tooltip;
    /* The list that the keyboard moves through, or zero for none. */
    uint32_t keyedList;
    /* The widget that the left button went down on, which keeps the mouse until it comes up. */
    uint32_t held;
    /* The text field that has the keyboard, and where in its text the cursor stands. */
    uint32_t focused;
    uint32_t cursor;
    /* This is true when a widget lay under the mouse or took its button this frame. */
    bool mouseUsed;
    /* This is true when a text field had the keyboard this frame. */
    bool keyboardUsed;
    /* Whether a text field had the keyboard in the frame before, to tell the platform. */
    bool typing;
} WidgetContext;

/* Starts a frame of widgets, which add their items to the list. */
void widgetsBegin(WidgetContext* context, PanelList* list, const Fonts* fonts,
                  const PlatformInput* input, WidgetFrame frame);

/*
 * Ends the frame and adds the tooltip, when one shows, over everything. A
 * click anywhere but on the focused text field takes the keyboard from it,
 * and a click anywhere but on the keyed list takes the keys from that.
 * It returns true when text input must change from on to off or back, and
 * the program then asks the platform with platformStartTextInput or
 * platformStopTextInput as widgetsWantText tells.
 */
bool widgetsEnd(WidgetContext* context);

/* Tells whether a text field has the keyboard. */
bool widgetsWantText(const WidgetContext* context);

/* Draws a button, lit when it is selected. It returns true when it was clicked. */
bool widgetButton(WidgetContext* context, uint32_t id, PanelBox box, const char* label,
                  bool selected);

/*
 * Draws a slider with its label and value, which the mouse drags from the
 * minimum at the left to the maximum at the right. It returns true when
 * the value changed.
 */
bool widgetSlider(WidgetContext* context, uint32_t id, PanelBox box, const char* label,
                  float* value, float minimum, float maximum);

/*
 * Draws a one-line text field of the text, which must hold a terminated
 * string in a buffer of the capacity. Clicking it gives it the keyboard;
 * typing inserts at the cursor, Backspace and Delete remove whole UTF-8
 * characters, the arrows, Home and End move the cursor, and Enter, Escape,
 * Tab or a click elsewhere let go of the keyboard. It returns true when
 * the text changed.
 */
bool widgetTextField(WidgetContext* context, uint32_t id, PanelBox box, char* text,
                     size_t capacity);

/*
 * Draws a list of labels with rows of the given height, the selected one
 * lit; the scroll is the first row shown and belongs to the program. When
 * the rows do not fit, a scroll bar runs down the right side: the mouse
 * wheel over the list scrolls it, dragging the bar's thumb moves it, and a
 * click on the bar beside the thumb turns a page. A click on a row selects
 * it and gives the list the keys: the arrows move the selection by a row,
 * Page Up and Page Down by a page, and Home and End to the ends, and the
 * selection is kept in view. It returns the selected row, which a click or
 * a key may have changed.
 */
int32_t widgetList(WidgetContext* context, uint32_t id, PanelBox box, float rowHeight,
                   const char* const* labels, uint32_t count, int32_t selected, uint32_t* scroll);

/*
 * Gives the keyboard to the text field of the number, with the cursor at
 * the end of its text, as a key that opens a chat line does.
 */
void widgetFocus(WidgetContext* context, uint32_t id, const char* text);

/*
 * Gives the widget of the number, drawn in the box this frame, a tooltip
 * with the text, which shows once the mouse has rested on the box.
 */
void widgetTooltip(WidgetContext* context, uint32_t id, PanelBox box, const char* text);

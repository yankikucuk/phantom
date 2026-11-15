/*
 * Drives the widgets with made-up input and no fonts. A button must answer
 * a click that both went down and came up on it; a slider must follow the
 * mouse it holds, even past its ends; a text field must take the keyboard
 * when clicked, insert typed text at its cursor, remove whole UTF-8
 * characters and let go of the keyboard on Enter or a click elsewhere;
 * and a list must choose the clicked row and scroll with the wheel. The
 * host's button of a lobby slot must cycle it from open through the
 * computer's difficulties to closed and back to open.
 */

#include "check.h"
#include "engine/ui/widgets.h"
#include "strategy/interface/lobbyPanel.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum {
    BUTTON = 1,
    SLIDER,
    FIELD,
    LIST,
};

static PanelList panel;

static PlatformInput mouseAt(float x, float y) {
    return (PlatformInput){.mouseX = x, .mouseY = y, .mouseInWindow = true};
}

static PlatformInput pressAt(float x, float y) {
    PlatformInput input = mouseAt(x, y);
    input.leftPressed = true;
    input.leftDown = true;
    return input;
}

static PlatformInput releaseAt(float x, float y) {
    PlatformInput input = mouseAt(x, y);
    input.leftReleased = true;
    return input;
}

static bool frameOfButton(WidgetContext* context, PlatformInput input) {
    widgetsBegin(context, &panel, NULL, &input);
    bool clicked = widgetButton(context, BUTTON, panelBox(10, 10, 100, 30), "Paint", false);
    widgetsEnd(context);
    return clicked;
}

static void testButton(void) {
    WidgetContext context = {0};
    CHECK(!frameOfButton(&context, pressAt(20, 20)));
    CHECK(frameOfButton(&context, releaseAt(30, 25)));
    /* Going down outside and coming up on the button is no click. */
    CHECK(!frameOfButton(&context, pressAt(300, 300)));
    CHECK(!frameOfButton(&context, releaseAt(30, 25)));
    /* Going down on it and coming up outside is none either. */
    CHECK(!frameOfButton(&context, pressAt(20, 20)));
    CHECK(!frameOfButton(&context, releaseAt(300, 25)));
    CHECK(panel.count > 0);
}

static float frameOfSlider(WidgetContext* context, PlatformInput input, float value) {
    widgetsBegin(context, &panel, NULL, &input);
    widgetSlider(context, SLIDER, panelBox(0, 0, 200, 20), "Radius", &value, 1.0F, 9.0F);
    widgetsEnd(context);
    return value;
}

static void testSlider(void) {
    WidgetContext context = {0};
    float value = frameOfSlider(&context, pressAt(100, 10), 3.0F);
    CHECK(fabsf(value - 5.0F) < 0.001F);
    PlatformInput dragged = mouseAt(500, 300);
    dragged.leftDown = true;
    value = frameOfSlider(&context, dragged, value);
    CHECK(value == 9.0F);
    dragged.mouseX = -40;
    CHECK(frameOfSlider(&context, dragged, value) == 1.0F);
    frameOfSlider(&context, releaseAt(-40, 10), 1.0F);
    /* Once let go, moving the mouse over it changes nothing. */
    PlatformInput hovering = mouseAt(150, 10);
    CHECK(frameOfSlider(&context, hovering, 2.0F) == 2.0F);
}

static bool frameOfField(WidgetContext* context, PlatformInput input, char* text) {
    widgetsBegin(context, &panel, NULL, &input);
    bool changed = widgetTextField(context, FIELD, panelBox(0, 0, 200, 24), text, 16);
    widgetsEnd(context);
    return changed;
}

static PlatformInput typing(const char* text) {
    PlatformInput input = mouseAt(500, 500);
    snprintf(input.text, sizeof input.text, "%s", text);
    return input;
}

static PlatformInput pressingKey(PlatformKey key) {
    PlatformInput input = mouseAt(500, 500);
    input.keysPressed[key] = true;
    return input;
}

static void testTextField(void) {
    WidgetContext context = {0};
    char text[16] = "pass";
    CHECK(!frameOfField(&context, typing("x"), text) && strcmp(text, "pass") == 0);
    frameOfField(&context, pressAt(10, 10), text);
    CHECK(widgetsWantText(&context) && context.typing);
    CHECK(frameOfField(&context, typing("ağ"), text) && strcmp(text, "passağ") == 0);
    CHECK(frameOfField(&context, pressingKey(PLATFORM_KEY_BACKSPACE), text));
    CHECK(strcmp(text, "passa") == 0);
    frameOfField(&context, pressingKey(PLATFORM_KEY_HOME), text);
    CHECK(frameOfField(&context, typing("ğ"), text) && strcmp(text, "ğpassa") == 0);
    frameOfField(&context, pressingKey(PLATFORM_KEY_LEFT), text);
    CHECK(frameOfField(&context, pressingKey(PLATFORM_KEY_DELETE), text));
    CHECK(strcmp(text, "passa") == 0);
    /* What does not fit whole in the buffer is not typed at all. */
    CHECK(!frameOfField(&context, typing("0123456789abc"), text) && strcmp(text, "passa") == 0);
    frameOfField(&context, pressingKey(PLATFORM_KEY_ENTER), text);
    CHECK(!widgetsWantText(&context));

    frameOfField(&context, pressAt(10, 10), text);
    CHECK(widgetsWantText(&context));
    frameOfField(&context, releaseAt(10, 10), text);
    frameOfField(&context, pressAt(400, 400), text);
    CHECK(!widgetsWantText(&context));
}

static int32_t frameOfList(WidgetContext* context, PlatformInput input, int32_t selected,
                           uint32_t* scroll) {
    static const char* const labels[] = {"ground", "rock", "cliff", "sand", "ore", "water"};
    widgetsBegin(context, &panel, NULL, &input);
    int32_t chosen =
        widgetList(context, LIST, panelBox(0, 100, 120, 60), 20.0F, labels, 6, selected, scroll);
    widgetsEnd(context);
    return chosen;
}

static void testList(void) {
    WidgetContext context = {0};
    uint32_t scroll = 0;
    CHECK(frameOfList(&context, pressAt(30, 145), 0, &scroll) == 2);
    frameOfList(&context, releaseAt(30, 145), 2, &scroll);
    PlatformInput wheel = mouseAt(30, 110);
    wheel.wheel = -2.0F;
    frameOfList(&context, wheel, 2, &scroll);
    CHECK(scroll == 2);
    wheel.wheel = -5.0F;
    frameOfList(&context, wheel, 2, &scroll);
    CHECK(scroll == 3);
    CHECK(frameOfList(&context, pressAt(30, 105), 2, &scroll) == 3);
    frameOfList(&context, releaseAt(30, 105), 3, &scroll);
    CHECK(frameOfList(&context, pressAt(30, 300), 3, &scroll) == 3);
}

static void testLobbySlots(void) {
    NetSlot slot = {.kind = NET_SLOT_OPEN};
    for (uint8_t difficulty = 0; difficulty < 3; difficulty++) {
        slot = lobbyNextSlot(&slot, "standard");
        CHECK(slot.kind == NET_SLOT_COMPUTER && slot.difficulty == difficulty && slot.ready);
        CHECK(strcmp(slot.script, "standard") == 0);
    }
    slot = lobbyNextSlot(&slot, "standard");
    CHECK(slot.kind == NET_SLOT_CLOSED);
    slot = lobbyNextSlot(&slot, "standard");
    CHECK(slot.kind == NET_SLOT_OPEN);
}

int main(void) {
    testButton();
    testSlider();
    testTextField();
    testList();
    testLobbySlots();
    puts("widgetTest passed");
    return 0;
}

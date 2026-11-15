#include "strategy/interface/lobbyPanel.h"

#include <stdio.h>

static const Color BACK = {26, 28, 33, 235};
static const Color HEADING = {226, 228, 232, 255};
static const Color FAINT = {150, 154, 162, 255};
static const Color READY = {110, 220, 110, 255};

static const float PANEL_WIDTH = 560.0F;
static const float ROW_HEIGHT = 30.0F;
static const float MARGIN = 16.0F;
static const float GAP = 8.0F;
static const float BUTTON_WIDTH = 150.0F;
static const float SIT_WIDTH = 100.0F;

enum {
    WIDGET_READY = 1,
    WIDGET_START,
    WIDGET_LEAVE,
    /* The buttons that change the slots take the numbers from here on, then those that sit in them.
     */
    WIDGET_FIRST_SLOT,
    WIDGET_FIRST_SIT = WIDGET_FIRST_SLOT + NET_MAX_SLOTS,
};

static const char* const DIFFICULTIES[] = {"easy", "normal", "hard"};

NetSlot lobbyNextSlot(const NetSlot* slot, const char* computerScript) {
    NetSlot next = {.kind = NET_SLOT_OPEN};
    if (slot->kind == NET_SLOT_OPEN) {
        next = (NetSlot){.kind = NET_SLOT_COMPUTER, .difficulty = 0, .ready = true};
    } else if (slot->kind == NET_SLOT_COMPUTER && slot->difficulty < 2) {
        next = (NetSlot){.kind = NET_SLOT_COMPUTER,
                         .difficulty = (uint8_t)(slot->difficulty + 1),
                         .ready = true};
    } else if (slot->kind == NET_SLOT_COMPUTER) {
        next = (NetSlot){.kind = NET_SLOT_CLOSED};
    }
    if (next.kind == NET_SLOT_COMPUTER) {
        snprintf(next.script, sizeof next.script, "%s", computerScript);
        snprintf(next.name, sizeof next.name, "Computer");
    }
    return next;
}

/* Describes a slot in one line, such as "2. Guest, ready" or "3. Computer, normal". */
static void describeSlot(const NetSlot* slot, uint32_t number, bool local, char* line,
                         size_t capacity) {
    switch (slot->kind) {
    case NET_SLOT_HUMAN:
        snprintf(line, capacity, "%u. %s%s%s", number + 1, slot->name, local ? " (you)" : "",
                 slot->ready ? ", ready" : "");
        break;
    case NET_SLOT_COMPUTER:
        snprintf(line, capacity, "%u. Computer, %s", number + 1,
                 DIFFICULTIES[slot->difficulty < 3 ? slot->difficulty : 1]);
        break;
    case NET_SLOT_CLOSED:
        snprintf(line, capacity, "%u. Closed", number + 1);
        break;
    default:
        snprintf(line, capacity, "%u. Open", number + 1);
        break;
    }
}

static void addLine(WidgetContext* widgets, PanelBox box, FontRole role, const char* text,
                    Color color) {
    panelAddFittedText(widgets->list, widgets->fonts, role, text, box, color);
}

/* Writes a line of text from the left edge of the box, in the middle of its height. */
static void addLeftLine(WidgetContext* widgets, PanelBox box, const char* text, Color color) {
    uint32_t size = widgets->fonts != NULL ? fontsSize(widgets->fonts, FONT_ROLE_TEXT) : 0;
    float lineHeight = panelLineHeight(widgets->fonts, FONT_ROLE_TEXT, size);
    panelAddText(widgets->list, FONT_ROLE_TEXT, size, text, box.left,
                 box.top + (box.height - lineHeight) / 2.0F, color);
}

/* Tells whether every human is ready, which the host needs to start. */
static bool everyoneReady(const NetLobby* lobby) {
    for (uint32_t slot = 0; slot < lobby->slotCount; slot++) {
        if (lobby->slots[slot].kind == NET_SLOT_HUMAN && !lobby->slots[slot].ready) {
            return false;
        }
    }
    return true;
}

LobbyChoice lobbyPanelUpdate(WidgetContext* widgets, const LobbyView* view) {
    const NetLobby* lobby = view->lobby;
    LobbyChoice choice = {LOBBY_NOTHING, 0};
    /* The title, a row per slot, the buttons and the status line. */
    float height = MARGIN * 2.0F + ROW_HEIGHT * (float)(lobby->slotCount + 3) +
                   GAP * (float)(lobby->slotCount + 3);
    float left = (view->windowWidth - PANEL_WIDTH) / 2.0F;
    float top = (view->windowHeight - height) / 2.0F;
    panelAddBox(widgets->list, panelBox(left, top, PANEL_WIDTH, height), BACK);
    float inner = PANEL_WIDTH - 2.0F * MARGIN;
    float row = top + MARGIN;
    char line[160];
    snprintf(line, sizeof line, "Multiplayer game on %s",
             lobby->mapName[0] != '\0' ? lobby->mapName : "...");
    addLine(widgets, panelBox(left + MARGIN, row, inner, ROW_HEIGHT), FONT_ROLE_HEADING, line,
            HEADING);
    row += ROW_HEIGHT + GAP;
    for (uint32_t slot = 0; slot < lobby->slotCount; slot++) {
        const NetSlot* place = &lobby->slots[slot];
        describeSlot(place, slot, slot == view->localSlot, line, sizeof line);
        bool ready = place->kind == NET_SLOT_HUMAN && place->ready;
        float buttonsWidth = BUTTON_WIDTH + SIT_WIDTH + 2.0F * GAP;
        addLeftLine(widgets, panelBox(left + MARGIN, row, inner - buttonsWidth, ROW_HEIGHT), line,
                    ready ? READY : FAINT);
        float changeLeft = left + PANEL_WIDTH - MARGIN - BUTTON_WIDTH;
        if (view->hosting && place->kind != NET_SLOT_HUMAN &&
            widgetButton(widgets, WIDGET_FIRST_SLOT + slot,
                         panelBox(changeLeft, row, BUTTON_WIDTH, ROW_HEIGHT), "Change", false)) {
            choice = (LobbyChoice){LOBBY_CYCLE_SLOT, (uint8_t)slot};
        }
        if (place->kind == NET_SLOT_OPEN &&
            widgetButton(widgets, WIDGET_FIRST_SIT + slot,
                         panelBox(changeLeft - GAP - SIT_WIDTH, row, SIT_WIDTH, ROW_HEIGHT),
                         "Sit here", false)) {
            choice = (LobbyChoice){LOBBY_CHOOSE_SLOT, (uint8_t)slot};
        }
        row += ROW_HEIGHT + GAP;
    }
    row += GAP;
    bool localReady = view->localSlot < lobby->slotCount && lobby->slots[view->localSlot].ready;
    float third = (inner - 2.0F * GAP) / 3.0F;
    if (widgetButton(widgets, WIDGET_READY, panelBox(left + MARGIN, row, third, ROW_HEIGHT),
                     localReady ? "Not ready" : "Ready", localReady)) {
        choice = (LobbyChoice){LOBBY_TOGGLE_READY, view->localSlot};
    }
    if (view->hosting &&
        widgetButton(widgets, WIDGET_START,
                     panelBox(left + MARGIN + third + GAP, row, third, ROW_HEIGHT),
                     everyoneReady(lobby) ? "Start" : "Waiting...", false) &&
        everyoneReady(lobby)) {
        choice = (LobbyChoice){LOBBY_START, 0};
    }
    if (widgetButton(widgets, WIDGET_LEAVE,
                     panelBox(left + MARGIN + 2.0F * (third + GAP), row, third, ROW_HEIGHT),
                     "Leave", false)) {
        choice = (LobbyChoice){LOBBY_LEAVE, 0};
    }
    row += ROW_HEIGHT + GAP;
    if (view->status != NULL) {
        addLine(widgets, panelBox(left + MARGIN, row, inner, ROW_HEIGHT), FONT_ROLE_TEXT,
                view->status, FAINT);
    }
    return choice;
}

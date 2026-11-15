#pragma once

#include "engine/render/fonts.h"
#include "engine/ui/widgets.h"
#include "network/netClient.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The chat of a multiplayer game, as decision 64 of the project decides:
 * the last lines that the relay handed out, each after its writer's name,
 * at the bottom left of the map or the lobby, fading a while after they
 * arrived, and a line to type into. The chat key opens the line, Enter
 * sends it and Escape gives it up; while the line is open, the keys are
 * the line's.
 */

enum {
    /* The panel shows at most this many lines. */
    CHAT_PANEL_LINES = 6,
    /* The widget numbers of the panel, apart from every other screen's. */
    CHAT_PANEL_WIDGET = 19000,
};

/* A line as the panel shows it, with how long ago it arrived. */
typedef struct ChatPanelLine {
    char text[NET_NAME_CAPACITY + NET_REASON_CAPACITY + 4];
    float age;
} ChatPanelLine;

typedef struct ChatPanel {
    bool typing;
    char draft[NET_REASON_CAPACITY];
    /* The client's lines up to this number have been taken into the panel. */
    uint32_t seenCount;
    uint32_t lineCount;
    ChatPanelLine lines[CHAT_PANEL_LINES];
} ChatPanel;

/* Takes the client's new lines, with their writers' names from the lobby, and ages the shown ones.
 */
void chatPanelUpdate(ChatPanel* panel, const NetClient* client, float seconds);

/* Opens the line to type into, as the chat key does. */
void chatPanelOpen(ChatPanel* panel, WidgetContext* widgets);

/*
 * Describes the lines and, while it is open, the line to type into, along
 * the bottom left of an area of the size; a line that has faded is left
 * out unless the line to type into is open, which shows every line. It
 * sends the typed line through the client when Enter ends it, and closes
 * it on Escape.
 */
void chatPanelDescribe(ChatPanel* panel, WidgetContext* widgets, const Fonts* fonts, float width,
                       float height, NetClient* client);

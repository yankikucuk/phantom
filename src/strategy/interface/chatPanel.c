#include "strategy/interface/chatPanel.h"

#include <stdio.h>
#include <string.h>

/* A line shows fully for this long and fades over the last of it. */
static const float LINE_SECONDS = 12.0F;
static const float FADE_SECONDS = 2.0F;
static const float LINE_HEIGHT = 22.0F;
static const float PANEL_WIDTH = 480.0F;
static const float MARGIN = 10.0F;
static const Color LINE_BACK = {10, 11, 14, 150};
static const Color LINE_TEXT = {236, 234, 226, 255};

/* Adds a line at the bottom of the panel's list, moving the oldest out when it is full. */
static void addLine(ChatPanel* panel, const char* text) {
    if (panel->lineCount == CHAT_PANEL_LINES) {
        memmove(panel->lines, panel->lines + 1, sizeof(ChatPanelLine) * (CHAT_PANEL_LINES - 1));
        panel->lineCount--;
    }
    ChatPanelLine* line = &panel->lines[panel->lineCount++];
    snprintf(line->text, sizeof line->text, "%s", text);
    line->age = 0.0F;
}

void chatPanelUpdate(ChatPanel* panel, const NetClient* client, float seconds) {
    for (uint32_t number = 0; number < panel->lineCount; number++) {
        panel->lines[number].age += seconds;
    }
    for (; panel->seenCount < client->chatCount; panel->seenCount++) {
        const NetChatLine* line = netClientChatLine(client, panel->seenCount);
        if (line == NULL) {
            continue;
        }
        const char* name =
            line->slot < client->lobby.slotCount ? client->lobby.slots[line->slot].name : "?";
        char text[sizeof panel->lines[0].text];
        snprintf(text, sizeof text, "%s: %s", name, line->text);
        addLine(panel, text);
    }
}

void chatPanelOpen(ChatPanel* panel, WidgetContext* widgets) {
    panel->typing = true;
    panel->draft[0] = '\0';
    widgetFocus(widgets, CHAT_PANEL_WIDGET, panel->draft);
}

/* Returns how strongly a line still shows, from 1 to 0 as it fades, or 1 while typing. */
static float strengthOf(const ChatPanel* panel, const ChatPanelLine* line) {
    if (panel->typing || line->age < LINE_SECONDS - FADE_SECONDS) {
        return 1.0F;
    }
    float left = (LINE_SECONDS - line->age) / FADE_SECONDS;
    return left > 0.0F ? left : 0.0F;
}

/* Lets the typed line go out on Enter and closes it on Enter, Escape or a click elsewhere. */
static void endTyping(ChatPanel* panel, WidgetContext* widgets, NetClient* client) {
    if (widgets->focused == CHAT_PANEL_WIDGET) {
        return;
    }
    if (widgets->input->keysPressed[PLATFORM_KEY_ENTER] && panel->draft[0] != '\0') {
        netClientSendChat(client, panel->draft);
    }
    panel->typing = false;
    panel->draft[0] = '\0';
}

void chatPanelDescribe(ChatPanel* panel, WidgetContext* widgets, const Fonts* fonts, float width,
                       float height, NetClient* client) {
    float bottom = height - MARGIN - (panel->typing ? LINE_HEIGHT + 4.0F : 0.0F);
    float panelWidth = width - 2.0F * MARGIN < PANEL_WIDTH ? width - 2.0F * MARGIN : PANEL_WIDTH;
    for (uint32_t number = panel->lineCount; number > 0; number--) {
        const ChatPanelLine* line = &panel->lines[number - 1];
        float strength = strengthOf(panel, line);
        if (strength <= 0.0F) {
            continue;
        }
        bottom -= LINE_HEIGHT;
        Color back = LINE_BACK;
        Color text = LINE_TEXT;
        back.alpha = (uint8_t)((float)back.alpha * strength);
        text.alpha = (uint8_t)((float)text.alpha * strength);
        PanelBox box = panelBox(MARGIN, bottom, panelWidth, LINE_HEIGHT);
        panelAddBox(widgets->list, box, back);
        panelAddFittedText(widgets->list, fonts, FONT_ROLE_TEXT, line->text,
                           panelBox(box.left + 6.0F, box.top, box.width - 12.0F, box.height), text);
    }
    if (!panel->typing) {
        return;
    }
    PanelBox field = panelBox(MARGIN, height - MARGIN - LINE_HEIGHT, panelWidth, LINE_HEIGHT);
    widgetTextField(widgets, CHAT_PANEL_WIDGET, field, panel->draft, sizeof panel->draft);
    endTyping(panel, widgets, client);
}

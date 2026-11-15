/*
 * Tests the chat panel over a relay on the loopback network, without fonts
 * or a window: the line opens and takes the keys, Enter sends what was
 * typed, which comes back from the relay with the writer's name, Escape
 * closes the line without sending, and a line fades after a while unless
 * the line to type into is open.
 */

#include "strategy/interface/chatPanel.h"
#include "check.h"
#include "network/netServer.h"
#include "network/netTransport.h"

#include <stdlib.h>
#include <string.h>

static PanelList list;
static WidgetContext widgets;

static void frame(ChatPanel* panel, NetClient* client, PlatformInput input, float seconds) {
    panelClear(&list);
    widgetsBegin(&widgets, &list, NULL, &input, (WidgetFrame){seconds, 1280.0F, 720.0F});
    chatPanelUpdate(panel, client, seconds);
    chatPanelDescribe(panel, &widgets, NULL, 1040.0F, 720.0F, client);
    widgetsEnd(&widgets);
}

static PlatformInput pressing(PlatformKey key) {
    PlatformInput input = {0};
    input.keysPressed[key] = true;
    return input;
}

/* Runs the relay and the client until the client has the number of lines, or the time is up. */
static void exchange(NetServer* server, NetClient* client, uint32_t lines, uint32_t milliseconds) {
    uint32_t started = netTransportTime();
    while (client->chatCount < lines && netTransportTime() - started < milliseconds) {
        netServerUpdate(server);
        netClientUpdate(client);
    }
}

/*
 * Opens the relay on a port that the system chooses, so tests that run at
 * once under ctest -j never take the same port.
 */
static NetServer* createServer(uint16_t* port) {
    char error[256];
    NetServer* server = netServerCreate(0, "crossing", 1, 2, 7, error, sizeof error);
    if (server != NULL) {
        *port = netServerPort(server);
    }
    return server;
}

int main(void) {
    CHECK(netTransportStartup());
    uint16_t port = 0;
    NetServer* server = createServer(&port);
    CHECK(server != NULL);
    static NetClient client;
    CHECK(netClientCreate(&client, "127.0.0.1", port, "Host", 7));
    uint32_t started = netTransportTime();
    while (client.state != NET_CLIENT_LOBBY && netTransportTime() - started < 5000) {
        netServerUpdate(server);
        netClientUpdate(&client);
    }
    while (client.lobby.slots[client.slot].kind != NET_SLOT_HUMAN &&
           netTransportTime() - started < 5000) {
        netServerUpdate(server);
        netClientUpdate(&client);
    }
    CHECK(client.state == NET_CLIENT_LOBBY);

    static ChatPanel panel;
    frame(&panel, &client, (PlatformInput){0}, 0.1F);
    chatPanelOpen(&panel, &widgets);
    CHECK(panel.typing && widgetsWantText(&widgets));
    PlatformInput typed = {0};
    strcpy(typed.text, "hello");
    frame(&panel, &client, typed, 0.1F);
    CHECK(strcmp(panel.draft, "hello") == 0);
    frame(&panel, &client, pressing(PLATFORM_KEY_ENTER), 0.1F);
    CHECK(!panel.typing && panel.draft[0] == '\0');
    exchange(server, &client, 1, 5000);
    frame(&panel, &client, (PlatformInput){0}, 0.1F);
    CHECK(panel.lineCount == 1 && strcmp(panel.lines[0].text, "Host: hello") == 0);

    /* Escape gives the line up, and nothing is sent. */
    chatPanelOpen(&panel, &widgets);
    strcpy(typed.text, "never");
    frame(&panel, &client, typed, 0.1F);
    frame(&panel, &client, pressing(PLATFORM_KEY_ESCAPE), 0.1F);
    CHECK(!panel.typing);
    exchange(server, &client, 2, 500);
    CHECK(client.chatCount == 1);

    /* After a while the line fades out, and opening the line to type shows it again. */
    uint32_t shown = list.count;
    frame(&panel, &client, (PlatformInput){0}, 20.0F);
    CHECK(list.count < shown);
    chatPanelOpen(&panel, &widgets);
    frame(&panel, &client, (PlatformInput){0}, 0.1F);
    CHECK(list.count >= shown);

    netClientDestroy(&client);
    netServerDestroy(server);
    netTransportShutdown();
    return EXIT_SUCCESS;
}

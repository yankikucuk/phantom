#include "strategy/application/lobbyScreen.h"

#include "strategy/interface/chatPanel.h"

#include "engine/render/camera.h"
#include "engine/terrain/terrainSet.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapLoader.h"
#include "strategy/interface/lobbyPanel.h"
#include "strategy/render/renderer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ERROR_CAPACITY = 512,
    STATUS_CAPACITY = 160,
};

/* What the lobby draws: the map in the background, with its renderer and camera. */
typedef struct LobbyStage {
    GameDefinitions* definitions;
    GameMap map;
    bool mapLoaded;
    char mapName[NET_MAP_CAPACITY];
    Renderer* renderer;
    Camera camera;
    WorldSnapshot* snapshot;
    PanelList* panel;
    WidgetContext widgets;
    PlatformInput input;
    /* When the last frame was drawn, by platformNanoseconds, which times the tooltips. */
    uint64_t lastFrame;
    /* The players talk in the lobby as they do in the game. */
    ChatPanel chat;
    char status[STATUS_CAPACITY];
} LobbyStage;

static void releaseMap(LobbyStage* stage) {
    if (stage->renderer != NULL) {
        rendererDestroy(stage->renderer);
        stage->renderer = NULL;
    }
    if (stage->mapLoaded) {
        mapRelease(&stage->map);
        stage->mapLoaded = false;
    }
}

/* Shows another map behind the lobby; a map that cannot be shown leaves the old one. */
static void showMap(LobbyStage* stage, Platform* platform, const char* gameFolder,
                    const char* mapName) {
    if (strcmp(stage->mapName, mapName) == 0) {
        return;
    }
    snprintf(stage->mapName, sizeof stage->mapName, "%s", mapName);
    char error[ERROR_CAPACITY];
    GameMap map;
    TerrainSet set;
    if (!mapLoad(gameFolder, mapName, stage->definitions, &map, error, sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        return;
    }
    ContentFolders content = modsContent(stage->definitions->mods, gameFolder);
    if (!definitionsLoadTerrainSet(&content, map.terrainSet, stage->definitions, &set, error,
                                   sizeof error)) {
        fprintf(stderr, "phantom: %s\n", error);
        mapRelease(&map);
        return;
    }
    releaseMap(stage);
    stage->map = map;
    stage->mapLoaded = true;
    stage->renderer = rendererCreate(platform, stage->definitions, &stage->definitions->view,
                                     &stage->map, &set, &content);
    cameraCreate(&stage->camera, &stage->definitions->view, (float)map.width, (float)map.height);
}

/* Sends the player's choice to the relay, or to the host's own relay. */
static bool carryOut(MultiplayerSession* session, const LobbySettings* settings,
                     LobbyChoice choice) {
    NetClient* client = &session->client;
    const NetLobby* lobby = &client->lobby;
    switch (choice.action) {
    case LOBBY_TOGGLE_READY:
        multiplayerSetReady(session,
                            !(client->slot < lobby->slotCount && lobby->slots[client->slot].ready));
        break;
    case LOBBY_CYCLE_SLOT: {
        const NetSlot* slot = &netServerLobby(session->server)->slots[choice.slot];
        NetSlot next = lobbyNextSlot(slot, settings->computerScript);
        netServerSetSlot(session->server, choice.slot, (NetSlotKind)next.kind, next.script,
                         next.difficulty);
        break;
    }
    case LOBBY_CHOOSE_SLOT:
        multiplayerChooseSlot(session, choice.slot);
        break;
    case LOBBY_START:
        netServerStart(session->server, settings->seed);
        break;
    case LOBBY_LEAVE:
        return false;
    default:
        break;
    }
    return true;
}

static void describeConnection(LobbyStage* stage, const MultiplayerSession* session) {
    const NetClient* client = &session->client;
    if (client->state == NET_CLIENT_LOBBY && client->lobby.mapName[0] != '\0' &&
        !multiplayerMapMatches(session)) {
        snprintf(stage->status, sizeof stage->status,
                 "This machine's copy of %s differs from the host's", client->lobby.mapName);
        return;
    }
    switch (client->state) {
    case NET_CLIENT_CONNECTING:
        snprintf(stage->status, sizeof stage->status, "Connecting...");
        break;
    case NET_CLIENT_REFUSED:
        snprintf(stage->status, sizeof stage->status, "Refused: %s", client->reason);
        break;
    case NET_CLIENT_LOST:
        snprintf(stage->status, sizeof stage->status, "The connection to the host was lost");
        break;
    default:
        snprintf(stage->status, sizeof stage->status, "Waiting for every player to be ready");
        break;
    }
}

static void drawLobby(LobbyStage* stage, Platform* platform, LobbyChoice* choice,
                      MultiplayerSession* session) {
    int width = 0;
    int height = 0;
    platformWindowSize(platform, &width, &height);
    cameraSetViewSize(&stage->camera, (float)width, (float)height);
    panelClear(stage->panel);
    uint64_t now = platformNanoseconds();
    float seconds = stage->lastFrame != 0 ? (float)(now - stage->lastFrame) / 1e9F : 0.0F;
    stage->lastFrame = now;
    widgetsBegin(&stage->widgets, stage->panel, rendererFonts(stage->renderer), &stage->input,
                 (WidgetFrame){seconds, (float)width, (float)height});
    LobbyView view = {
        .lobby = &session->client.lobby,
        .localSlot = session->client.slot,
        .hosting = multiplayerHosting(session),
        .status = stage->status,
        .windowWidth = (float)width,
        .windowHeight = (float)height,
    };
    *choice = lobbyPanelUpdate(&stage->widgets, &view);
    chatPanelUpdate(&stage->chat, &session->client, seconds);
    bool wasTyping = stage->chat.typing;
    chatPanelDescribe(&stage->chat, &stage->widgets, rendererFonts(stage->renderer), (float)width,
                      (float)height, &session->client);
    /* Enter opens the line when no other field has the keyboard, from the next frame on. */
    if (!wasTyping && !widgetsWantText(&stage->widgets) &&
        stage->input.keysPressed[PLATFORM_KEY_ENTER]) {
        chatPanelOpen(&stage->chat, &stage->widgets);
    }
    if (widgetsEnd(&stage->widgets)) {
        if (widgetsWantText(&stage->widgets)) {
            platformStartTextInput(platform);
        } else {
            platformStopTextInput(platform);
        }
    }
    RenderOverlay overlay = {0};
    RenderPanel panel = {stage->panel->items, stage->panel->count};
    RenderScene scene = {stage->definitions,
                         &stage->map,
                         stage->snapshot,
                         stage->snapshot,
                         1.0F,
                         &overlay,
                         &panel,
                         NULL,
                         NULL,
                         -1};
    renderFrame(stage->renderer, &stage->camera, &scene);
}

bool lobbyScreenRun(Platform* platform, MultiplayerSession* session,
                    const LobbySettings* settings) {
    LobbyStage stage = {0};
    stage.definitions = malloc(sizeof *stage.definitions);
    stage.snapshot = calloc(1, sizeof *stage.snapshot);
    stage.panel = malloc(sizeof *stage.panel);
    char error[ERROR_CAPACITY];
    bool ready = stage.definitions != NULL && stage.snapshot != NULL && stage.panel != NULL &&
                 definitionsLoadForGame(settings->gameFolder, NULL, settings->mods,
                                        stage.definitions, error, sizeof error);
    bool started = false;
    if (ready) {
        showMap(&stage, platform, settings->gameFolder, settings->firstMap);
    }
    while (ready && stage.renderer != NULL && platformPollEvents(platform, &stage.input)) {
        multiplayerUpdate(session);
        NetClient* client = &session->client;
        if (client->state == NET_CLIENT_PLAYING) {
            started = true;
            break;
        }
        if (client->lobby.mapName[0] != '\0') {
            showMap(&stage, platform, settings->gameFolder, client->lobby.mapName);
        }
        describeConnection(&stage, session);
        LobbyChoice choice;
        drawLobby(&stage, platform, &choice, session);
        /* A refused or lost connection stays on the screen with its reason until the player leaves.
         */
        if (!carryOut(session, settings, choice)) {
            break;
        }
    }
    releaseMap(&stage);
    free(stage.definitions);
    free(stage.snapshot);
    free(stage.panel);
    return started;
}

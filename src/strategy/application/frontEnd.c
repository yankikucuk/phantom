#include "strategy/application/frontEnd.h"

#include "network/netDiscovery.h"
#include "network/netTransport.h"

#include "engine/save/saveFile.h"
#include "engine/ui/menus.h"
#include "engine/ui/screenRenderer.h"
#include "engine/ui/widgets.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    MAX_SAVES = 64,
    LIST_ROW_HEIGHT = 28,
    /* The numbers of the widgets, one range per screen. */
    MAIN_WIDGETS = 100,
    SKIRMISH_WIDGETS = 200,
    MISSION_WIDGETS = 300,
    LOAD_WIDGETS = 400,
    MULTIPLAYER_WIDGETS = 500,
    CAMPAIGN_WIDGETS = 600,
    /* The difficulties of a slot's computer opponent, after the open slot. */
    SLOT_OPEN = 0,
    SLOT_LEVELS = 4,
};

static const Color BACKGROUND = {20, 22, 27, 255};
static const Color TEXT_COLOR = {214, 210, 198, 255};
static const Color FAINT_COLOR = {140, 138, 130, 255};

typedef enum FrontEndScreen {
    SCREEN_MAIN,
    SCREEN_SKIRMISH,
    SCREEN_MISSIONS,
    SCREEN_CAMPAIGNS,
    SCREEN_LOAD,
    SCREEN_MULTIPLAYER,
    SCREEN_SETTINGS,
} FrontEndScreen;

/* A saved game of the player's folder, with what the list shows of it. */
typedef struct SavedGame {
    char file[FRONT_END_TEXT_CAPACITY];
    char label[FRONT_END_TEXT_CAPACITY * 2];
    int64_t savedAt;
} SavedGame;

/* Everything the menus remember from one frame to the next. */
struct FrontEnd {
    const FrontEndSetup* setup;
    FrontEndResult* result;
    FrontEndScreen screen;
    bool done;
    WidgetContext widgets;
    PanelList panel;
    PlatformInput input;
    /* When the last frame was drawn, by platformNanoseconds, which times the tooltips. */
    uint64_t lastFrame;
    SettingsScreen settingsScreen;
    /*
     * The games found on the local network while the multiplayer screen
     * shows, their labels, the one chosen and the list's scroll.
     */
    NetDiscovery* discovery;
    char foundLabels[NET_DISCOVERY_MAX_GAMES][128];
    const char* foundLabelPointers[NET_DISCOVERY_MAX_GAMES];
    int32_t chosenFound;
    uint32_t foundScroll;
    float width;
    float height;
    const Fonts* fonts;
    MapList maps;
    const char* mapLabels[MAP_LIST_CAPACITY];
    int32_t mapRows[MAP_LIST_CAPACITY];
    uint32_t mapRowCount;
    int32_t chosenMap;
    uint32_t mapScroll;
    /* The skirmish's slots after the player's: open or a computer's difficulty, and its name. */
    uint32_t slotLevels[WORLD_MAX_PLAYERS];
    uint32_t slotNames[WORLD_MAX_PLAYERS];
    bool fogDisabled;
    SavedGame saves[MAX_SAVES];
    const char* saveLabels[MAX_SAVES];
    uint32_t saveCount;
    int32_t chosenSave;
    /* The thumbnail of the chosen saved game, uploaded when the choice changes, and whose. */
    GraphicsTexture* thumbnail;
    int32_t thumbnailSave;
    float thumbnailAspect;
    uint32_t saveScroll;
    int32_t chosenCampaign;
    uint32_t campaignScroll;
    char portText[16];
    ScreenRenderer* renderer;
};

static const char* const LEVEL_LABELS[SLOT_LEVELS] = {"Open", "Computer: easy", "Computer: normal",
                                                      "Computer: hard"};

/* Lists the maps of one kind: missions or not, and the labels the list shows. */
static void listMaps(FrontEnd* front, bool missions) {
    front->mapRowCount = 0;
    for (uint32_t number = 0; number < front->maps.count; number++) {
        const MapListEntry* entry = &front->maps.entries[number];
        if (entry->mission == missions) {
            front->mapRows[front->mapRowCount] = (int32_t)number;
            front->mapLabels[front->mapRowCount] = entry->title;
            front->mapRowCount++;
        }
    }
    front->chosenMap = front->mapRowCount > 0 ? 0 : -1;
    front->mapScroll = 0;
}

static int compareSaves(const void* first, const void* second) {
    int64_t a = ((const SavedGame*)first)->savedAt;
    int64_t b = ((const SavedGame*)second)->savedAt;
    return (a < b) - (a > b);
}

/* Lists the saved games of the player's folder, the newest first. */
static void listSaves(FrontEnd* front) {
    front->saveCount = 0;
    front->chosenSave = -1;
    front->saveScroll = 0;
    front->thumbnailSave = -2;
    DIR* directory = opendir(front->setup->saveFolder);
    if (directory == NULL) {
        return;
    }
    for (struct dirent* entry = readdir(directory); entry != NULL && front->saveCount < MAX_SAVES;
         entry = readdir(directory)) {
        size_t length = strlen(entry->d_name);
        if (length < 5 || length >= FRONT_END_TEXT_CAPACITY ||
            strcmp(entry->d_name + length - 4, ".phs") != 0) {
            continue;
        }
        char path[FRONT_END_TEXT_CAPACITY * 4];
        snprintf(path, sizeof path, "%s%s", front->setup->saveFolder, entry->d_name);
        SaveHeader header;
        char error[SAVE_ERROR_CAPACITY];
        if (!saveFileReadHeader(path, &header, error, sizeof error)) {
            continue;
        }
        SavedGame* save = &front->saves[front->saveCount++];
        snprintf(save->file, sizeof save->file, "%s", entry->d_name);
        save->savedAt = header.savedAt;
        time_t when = (time_t)header.savedAt;
        struct tm* local = localtime(&when);
        char date[32] = "";
        if (local != NULL) {
            strftime(date, sizeof date, "%Y-%m-%d %H:%M", local);
        }
        uint32_t seconds = header.ticksPerSecond > 0 ? header.tick / header.ticksPerSecond : 0;
        snprintf(save->label, sizeof save->label, "%.*s  -  %s  -  %u:%02u  -  %s",
                 (int)(length - 4), entry->d_name, header.mapName, seconds / 60, seconds % 60,
                 date);
    }
    closedir(directory);
    qsort(front->saves, front->saveCount, sizeof front->saves[0], compareSaves);
    for (uint32_t number = 0; number < front->saveCount; number++) {
        front->saveLabels[number] = front->saves[number].label;
    }
    front->chosenSave = front->saveCount > 0 ? 0 : -1;
}

/* Goes to another screen, preparing what it lists. */
/*
 * Listens for the games on the local network while the multiplayer screen
 * shows, and stops listening when it goes. Without the discovery port,
 * which another program may hold, the list simply stays empty.
 */
static void listenForGames(FrontEnd* front, bool listening) {
    if (listening && front->discovery == NULL && netTransportStartup()) {
        front->discovery = netDiscoveryCreate(NET_DISCOVERY_PORT);
        front->chosenFound = -1;
        if (front->discovery == NULL) {
            netTransportShutdown();
        }
    } else if (!listening && front->discovery != NULL) {
        netDiscoveryDestroy(front->discovery);
        front->discovery = NULL;
        netTransportShutdown();
    }
}

/*
 * Lists the games heard on the local network below the buttons; choosing
 * one puts its address into the field to join.
 */
static void describeFoundGames(FrontEnd* front, float top) {
    if (front->discovery == NULL) {
        return;
    }
    const NetFoundGame* games = NULL;
    uint32_t count = netDiscoveryPoll(front->discovery, &games);
    float left = front->width / 2.0F - 260.0F;
    panelAddFittedText(&front->panel, front->fonts, FONT_ROLE_TEXT,
                       count > 0 ? "Games on this network" : "No game found on this network yet",
                       panelBox(left, top, 520.0F, 26.0F), FAINT_COLOR);
    for (uint32_t number = 0; number < count; number++) {
        const NetBeaconInfo* info = &games[number].info;
        snprintf(front->foundLabels[number], sizeof front->foundLabels[number],
                 "%s on %s, %u of %u free, at %s:%u", info->gameName, info->mapName,
                 info->freeSlots, info->slots, games[number].address, info->port);
        front->foundLabelPointers[number] = front->foundLabels[number];
    }
    if (count == 0) {
        return;
    }
    int32_t chosen =
        widgetList(&front->widgets, MULTIPLAYER_WIDGETS + 20,
                   panelBox(left, top + 30.0F, 520.0F, 4.0F * LIST_ROW_HEIGHT), LIST_ROW_HEIGHT,
                   front->foundLabelPointers, count, front->chosenFound, &front->foundScroll);
    if (chosen != front->chosenFound && chosen >= 0 && (uint32_t)chosen < count) {
        snprintf(front->result->address, sizeof front->result->address, "%s:%u",
                 games[chosen].address, games[chosen].info.port);
    }
    front->chosenFound = chosen;
}

static void goTo(FrontEnd* front, FrontEndScreen screen) {
    front->screen = screen;
    if (screen == SCREEN_SKIRMISH || screen == SCREEN_MISSIONS) {
        listMaps(front, screen == SCREEN_MISSIONS);
    } else if (screen == SCREEN_LOAD) {
        listSaves(front);
    } else if (screen == SCREEN_SETTINGS) {
        front->settingsScreen = (SettingsScreen){0};
    }
    listenForGames(front, screen == SCREEN_MULTIPLAYER);
}

static void describeMain(FrontEnd* front) {
    static const char* const labels[] = {"Skirmish",    "Missions", "Campaigns", "Load game",
                                         "Multiplayer", "Settings", "Quit"};
    static const FrontEndScreen targets[] = {SCREEN_SKIRMISH, SCREEN_MISSIONS,    SCREEN_CAMPAIGNS,
                                             SCREEN_LOAD,     SCREEN_MULTIPLAYER, SCREEN_SETTINGS};
    enum { ROWS = sizeof labels / sizeof labels[0] };
    MenuColumn column = menuColumn(front->width, front->height, 300.0F, ROWS);
    menuTitle(&front->panel, front->fonts, &column, front->setup->definitions->title);
    for (uint32_t row = 0; row < ROWS; row++) {
        if (!widgetButton(&front->widgets, MAIN_WIDGETS + row, menuRow(&column, row), labels[row],
                          false)) {
            continue;
        }
        if (row == ROWS - 1) {
            front->result->choice = FRONT_END_QUIT;
            front->done = true;
        } else {
            goTo(front, targets[row]);
        }
    }
}

/* Draws the list of maps on the left half of a screen and returns its chosen entry, or NULL. */
static const MapListEntry* describeMapList(FrontEnd* front, uint32_t widget, const char* empty) {
    PanelBox area = panelBox(40.0F, 90.0F, front->width / 2.0F - 60.0F, front->height - 190.0F);
    if (front->mapRowCount == 0) {
        panelAddFittedText(&front->panel, front->fonts, FONT_ROLE_TEXT, empty,
                           panelBox(area.left, area.top, area.width, 30.0F), FAINT_COLOR);
        return NULL;
    }
    front->chosenMap = widgetList(&front->widgets, widget, area, LIST_ROW_HEIGHT, front->mapLabels,
                                  front->mapRowCount, front->chosenMap, &front->mapScroll);
    return front->chosenMap >= 0 ? &front->maps.entries[front->mapRows[front->chosenMap]] : NULL;
}

/* The two buttons at the bottom of a screen: the action at the right and Back at the left. */
static bool describeActions(FrontEnd* front, uint32_t widget, const char* action, bool possible) {
    PanelBox back = panelBox(40.0F, front->height - 70.0F, 160.0F, MENU_ROW_HEIGHT);
    PanelBox go = panelBox(front->width - 200.0F, front->height - 70.0F, 160.0F, MENU_ROW_HEIGHT);
    if (widgetButton(&front->widgets, widget, back, "Back", false)) {
        goTo(front, SCREEN_MAIN);
    }
    return widgetButton(&front->widgets, widget + 1, go, action, false) && possible;
}

static void screenTitle(FrontEnd* front, const char* title) {
    panelAddCentredText(&front->panel, front->fonts, FONT_ROLE_HEADING, MENU_TITLE_SIZE, title,
                        panelBox(0.0F, 24.0F, front->width, 50.0F), TEXT_COLOR);
}

/* Fills the result's match with the opponents of the skirmish's slots. */
static void chooseOpponents(FrontEnd* front, const MapListEntry* map) {
    MatchSettings* match = &front->result->match;
    for (uint32_t slot = 1; slot < map->playerCount && slot < WORLD_MAX_PLAYERS; slot++) {
        if (front->slotLevels[slot] == SLOT_OPEN || front->setup->opponentCount == 0) {
            continue;
        }
        MatchOpponent* opponent = &match->opponents[match->opponentCount++];
        *opponent =
            (MatchOpponent){.player = (uint8_t)slot,
                            .difficulty = (OpponentDifficulty)(front->slotLevels[slot] - 1)};
        snprintf(opponent->script, sizeof opponent->script, "%s",
                 front->setup->opponentNames[front->slotNames[slot]]);
    }
}

/* Starts a match on the map, as a mission or as a skirmish. */
static void play(FrontEnd* front, const MapListEntry* map, bool mission) {
    FrontEndResult* result = front->result;
    snprintf(result->mapName, sizeof result->mapName, "%s", map->name);
    result->match = (MatchSettings){
        .gameFolder = front->setup->gameFolder,
        .seed = (uint64_t)time(NULL),
        .fogDisabled = front->fogDisabled,
    };
    if (mission) {
        result->match.missionName = result->mapName;
    } else {
        result->match.mapName = result->mapName;
        chooseOpponents(front, map);
    }
    result->choice = FRONT_END_PLAY;
    front->done = true;
}

/* The slots of the map after the player's, each a button that cycles its opponent. */
static void describeSlots(FrontEnd* front, const MapListEntry* map) {
    float left = front->width / 2.0F + 20.0F;
    float width = front->width / 2.0F - 60.0F;
    float top = 90.0F;
    panelAddFittedText(&front->panel, front->fonts, FONT_ROLE_TEXT, "You play the first side.",
                       panelBox(left, top, width, 30.0F), TEXT_COLOR);
    for (uint32_t slot = 1; slot < map->playerCount && slot < WORLD_MAX_PLAYERS; slot++) {
        top += MENU_ROW_HEIGHT + MENU_ROW_GAP;
        char label[FRONT_END_TEXT_CAPACITY];
        uint32_t level = front->slotLevels[slot];
        if (level != SLOT_OPEN && front->setup->opponentCount > 1) {
            snprintf(label, sizeof label, "Side %u: %s (%s)", slot + 1, LEVEL_LABELS[level],
                     front->setup->opponentNames[front->slotNames[slot]]);
        } else {
            snprintf(label, sizeof label, "Side %u: %s", slot + 1, LEVEL_LABELS[level]);
        }
        if (widgetButton(&front->widgets, SKIRMISH_WIDGETS + 10 + slot,
                         panelBox(left, top, width, MENU_ROW_HEIGHT), label, false)) {
            /* A click cycles the difficulty, and past hard the next opponent's open slot. */
            front->slotLevels[slot] = (level + 1) % SLOT_LEVELS;
            if (front->slotLevels[slot] == SLOT_OPEN && front->setup->opponentCount > 0) {
                front->slotNames[slot] = (front->slotNames[slot] + 1) % front->setup->opponentCount;
            }
        }
    }
    top += MENU_ROW_HEIGHT + MENU_ROW_GAP * 3;
    if (widgetButton(&front->widgets, SKIRMISH_WIDGETS + 2,
                     panelBox(left, top, width, MENU_ROW_HEIGHT),
                     front->fogDisabled ? "Fog of war: off" : "Fog of war: on", false)) {
        front->fogDisabled = !front->fogDisabled;
    }
}

static void describeSkirmish(FrontEnd* front) {
    screenTitle(front, "Skirmish");
    const MapListEntry* map = describeMapList(front, SKIRMISH_WIDGETS, "The game has no maps.");
    if (map != NULL) {
        describeSlots(front, map);
    }
    if (describeActions(front, SKIRMISH_WIDGETS + 4, "Start", map != NULL)) {
        play(front, map, false);
    }
}

static void describeMissions(FrontEnd* front) {
    screenTitle(front, "Missions");
    const MapListEntry* map = describeMapList(front, MISSION_WIDGETS, "The game has no missions.");
    if (describeActions(front, MISSION_WIDGETS + 4, "Start", map != NULL)) {
        play(front, map, true);
    }
}

static void describeCampaigns(FrontEnd* front) {
    screenTitle(front, "Campaigns");
    const FrontEndSetup* setup = front->setup;
    PanelBox area = panelBox(40.0F, 90.0F, front->width - 80.0F, front->height - 190.0F);
    if (setup->campaignCount == 0) {
        panelAddFittedText(&front->panel, front->fonts, FONT_ROLE_TEXT,
                           "The game has no campaigns.",
                           panelBox(area.left, area.top, area.width, 30.0F), FAINT_COLOR);
    } else {
        front->chosenCampaign = widgetList(&front->widgets, CAMPAIGN_WIDGETS, area, LIST_ROW_HEIGHT,
                                           setup->campaignTitles, setup->campaignCount,
                                           front->chosenCampaign, &front->campaignScroll);
    }
    bool chosen =
        front->chosenCampaign >= 0 && (uint32_t)front->chosenCampaign < setup->campaignCount;
    if (describeActions(front, CAMPAIGN_WIDGETS + 4, "Play", chosen)) {
        snprintf(front->result->campaign, sizeof front->result->campaign, "%s",
                 setup->campaignNames[front->chosenCampaign]);
        front->result->choice = FRONT_END_CAMPAIGN;
        front->done = true;
    }
}

/* Uploads the thumbnail of the chosen saved game when the choice changed, or none. */
static void loadThumbnail(FrontEnd* front) {
    if (front->thumbnailSave == front->chosenSave) {
        return;
    }
    graphicsDestroyTexture(front->setup->platform, front->thumbnail);
    front->thumbnail = NULL;
    front->thumbnailSave = front->chosenSave;
    if (front->chosenSave < 0) {
        return;
    }
    char path[FRONT_END_TEXT_CAPACITY * 4];
    snprintf(path, sizeof path, "%s%s", front->setup->saveFolder,
             front->saves[front->chosenSave].file);
    SaveFile file;
    char error[SAVE_ERROR_CAPACITY];
    if (!saveFileRead(path, &file, error, sizeof error)) {
        return;
    }
    if (file.header.thumbnail != NULL) {
        GraphicsImage image = {(uint8_t*)file.header.thumbnail, (int)file.header.thumbnailWidth,
                               (int)file.header.thumbnailHeight};
        front->thumbnail = graphicsCreateTexture(front->setup->platform, &image);
        front->thumbnailAspect =
            (float)file.header.thumbnailWidth / (float)file.header.thumbnailHeight;
    }
    saveFileRelease(&file);
}

static void describeLoad(FrontEnd* front) {
    screenTitle(front, "Load game");
    /* The list leaves room at the right for the chosen game's thumbnail. */
    float preview = front->width > 900.0F ? 300.0F : 0.0F;
    PanelBox area = panelBox(40.0F, 90.0F, front->width - 80.0F - preview, front->height - 190.0F);
    if (front->saveCount == 0) {
        panelAddFittedText(&front->panel, front->fonts, FONT_ROLE_TEXT,
                           "No game has been saved yet.",
                           panelBox(area.left, area.top, area.width, 30.0F), FAINT_COLOR);
    } else {
        front->chosenSave =
            widgetList(&front->widgets, LOAD_WIDGETS, area, LIST_ROW_HEIGHT, front->saveLabels,
                       front->saveCount, front->chosenSave, &front->saveScroll);
        loadThumbnail(front);
        if (front->thumbnail != NULL && preview > 0.0F) {
            float width = preview - 20.0F;
            panelAddImage(&front->panel, front->thumbnail,
                          panelBox(area.left + area.width + 20.0F, area.top, width,
                                   width / front->thumbnailAspect));
        }
    }
    if (describeActions(front, LOAD_WIDGETS + 4, "Load", front->chosenSave >= 0)) {
        FrontEndResult* result = front->result;
        snprintf(result->loadPath, sizeof result->loadPath, "%s%s", front->setup->saveFolder,
                 front->saves[front->chosenSave].file);
        result->match =
            (MatchSettings){.gameFolder = front->setup->gameFolder, .loadPath = result->loadPath};
        result->choice = FRONT_END_PLAY;
        front->done = true;
    }
}

/* A labelled text field on a row of the multiplayer screen. */
static void describeField(FrontEnd* front, uint32_t widget, float top, const char* label,
                          char* text, size_t capacity) {
    float left = front->width / 2.0F - 260.0F;
    panelAddFittedText(&front->panel, front->fonts, FONT_ROLE_TEXT, label,
                       panelBox(left, top, 180.0F, MENU_ROW_HEIGHT), TEXT_COLOR);
    widgetTextField(&front->widgets, widget, panelBox(left + 190.0F, top, 330.0F, MENU_ROW_HEIGHT),
                    text, capacity);
}

static void describeMultiplayer(FrontEnd* front) {
    screenTitle(front, "Multiplayer");
    FrontEndResult* result = front->result;
    float top = front->height / 2.0F - 120.0F;
    float step = MENU_ROW_HEIGHT + MENU_ROW_GAP;
    describeField(front, MULTIPLAYER_WIDGETS, top, "Your name", result->playerName,
                  sizeof result->playerName);
    describeField(front, MULTIPLAYER_WIDGETS + 1, top + step, "Port to host on", front->portText,
                  sizeof front->portText);
    describeField(front, MULTIPLAYER_WIDGETS + 2, top + 2 * step, "Address to join",
                  result->address, sizeof result->address);
    float left = front->width / 2.0F - 260.0F;
    long port = strtol(front->portText, NULL, 10);
    bool validPort = port > 0 && port <= 65535;
    if (widgetButton(&front->widgets, MULTIPLAYER_WIDGETS + 3,
                     panelBox(left, top + 3.5F * step, 250.0F, MENU_ROW_HEIGHT), "Host a game",
                     false) &&
        validPort && result->playerName[0] != '\0') {
        result->port = (uint16_t)port;
        result->choice = FRONT_END_HOST;
        front->done = true;
    }
    if (widgetButton(&front->widgets, MULTIPLAYER_WIDGETS + 4,
                     panelBox(left + 270.0F, top + 3.5F * step, 250.0F, MENU_ROW_HEIGHT),
                     "Join the address", false) &&
        strchr(result->address, ':') != NULL && result->playerName[0] != '\0') {
        result->choice = FRONT_END_JOIN;
        front->done = true;
    }
    describeFoundGames(front, top + 4.8F * step);
    describeActions(front, MULTIPLAYER_WIDGETS + 6, "", false);
}

static void describeSettings(FrontEnd* front) {
    if (settingsScreenDescribe(&front->settingsScreen, &front->widgets, front->fonts, front->width,
                               front->height, front->setup->settings, front->setup->keys)) {
        settingsWrite(front->setup->saveFolder, front->setup->settings);
        goTo(front, SCREEN_MAIN);
    }
}

static void describe(FrontEnd* front) {
    switch (front->screen) {
    case SCREEN_MAIN:
        describeMain(front);
        break;
    case SCREEN_SKIRMISH:
        describeSkirmish(front);
        break;
    case SCREEN_MISSIONS:
        describeMissions(front);
        break;
    case SCREEN_CAMPAIGNS:
        describeCampaigns(front);
        break;
    case SCREEN_LOAD:
        describeLoad(front);
        break;
    case SCREEN_MULTIPLAYER:
        describeMultiplayer(front);
        break;
    case SCREEN_SETTINGS:
        describeSettings(front);
        break;
    }
}

FrontEnd* frontEndCreate(const FrontEndSetup* setup, FrontEndResult* result) {
    *result = (FrontEndResult){.choice = FRONT_END_QUIT, .port = 41234};
    snprintf(result->playerName, sizeof result->playerName, "Player");
    FrontEnd* front = calloc(1, sizeof *front);
    if (front == NULL) {
        return NULL;
    }
    front->renderer =
        screenRendererCreate(setup->platform, setup->definitions->fonts, setup->content);
    if (front->renderer == NULL) {
        free(front);
        return NULL;
    }
    front->setup = setup;
    front->result = result;
    front->fonts = screenRendererFonts(front->renderer);
    snprintf(front->portText, sizeof front->portText, "%u", result->port);
    for (uint32_t slot = 1; slot < WORLD_MAX_PLAYERS; slot++) {
        front->slotLevels[slot] = 2;
    }
    mapListGather(setup->gameFolder, setup->definitions, &front->maps);
    return front;
}

bool frontEndFrame(FrontEnd* front, const PlatformInput* input) {
    const FrontEndSetup* setup = front->setup;
    front->input = *input;
    int width = 0;
    int height = 0;
    platformWindowSize(setup->platform, &width, &height);
    front->width = (float)width;
    front->height = (float)height;
    panelClear(&front->panel);
    uint64_t now = platformNanoseconds();
    float seconds = front->lastFrame != 0 ? (float)(now - front->lastFrame) / 1e9F : 0.0F;
    front->lastFrame = now;
    widgetsBegin(&front->widgets, &front->panel, front->fonts, &front->input,
                 (WidgetFrame){seconds, front->width, front->height});
    describe(front);
    if (widgetsEnd(&front->widgets)) {
        if (widgetsWantText(&front->widgets)) {
            platformStartTextInput(setup->platform);
        } else {
            platformStopTextInput(setup->platform);
        }
    }
    screenRendererDraw(front->renderer, &front->panel, BACKGROUND);
    return front->done;
}

void frontEndDestroy(FrontEnd* front) {
    if (front != NULL) {
        listenForGames(front, false);
        graphicsDestroyTexture(front->setup->platform, front->thumbnail);
        platformStopTextInput(front->setup->platform);
        screenRendererDestroy(front->renderer);
        free(front);
    }
}

void frontEndRun(const FrontEndSetup* setup, FrontEndResult* result) {
    FrontEnd* front = frontEndCreate(setup, result);
    if (front == NULL) {
        return;
    }
    PlatformInput input = {0};
    while (platformPollEvents(setup->platform, &input) && !frontEndFrame(front, &input)) {
    }
    frontEndDestroy(front);
}

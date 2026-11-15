/*
 * Tests the interface without a graphics card: every label of the test
 * game must fit its sidebar button without being shortened, the panel
 * builder must shrink, wrap and shorten texts that are too wide, with a
 * visible ellipsis rather than a silent cut, the orders of a kind must go
 * to its primary factory and fall back to the shortest queue, and a
 * mission's objectives, messages and outcome must appear over the map.
 */

#include "check.h"
#include "economyDefinitions.h"
#include "engine/ui/panelBuilder.h"
#include "engine/ui/videoPanel.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/interface/missionPanel.h"
#include "strategy/interface/sidebar.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The ellipsis that ends a shortened text, in UTF-8. */
static const char ELLIPSIS[] = "\xE2\x80\xA6";

typedef struct Game {
    GameDefinitions definitions;
    Fonts* fonts;
} Game;

static Game* loadGame(void) {
    Game* game = calloc(1, sizeof *game);
    CHECK(game != NULL);
    char error[256];
    bool loaded = definitionsLoad(PHANTOM_GAME_FOLDER, &game->definitions, error, sizeof error);
    if (loaded) {
        game->fonts = fontsLoad(game->definitions.fonts, testContent(PHANTOM_GAME_FOLDER), error,
                                sizeof error);
    }
    if (!loaded || game->fonts == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded && game->fonts != NULL);
    return game;
}

static void unloadGame(Game* game) {
    fontsDestroy(game->fonts);
    free(game);
}

static bool endsWithEllipsis(const char* text) {
    size_t length = strlen(text);
    return length >= 3 && strcmp(text + length - 3, ELLIPSIS) == 0;
}

/* Every button of both tabs writes its label without an ellipsis, at the smallest size or larger.
 */
static void testLabelsFit(const Game* game) {
    Sidebar sidebar = {0};
    uint32_t checked = 0;
    for (uint32_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        sidebar.tab = (uint8_t)tab;
        sidebarLayout(&sidebar, &game->definitions, 48, 32, 1280.0F, 720.0F);
        for (uint32_t number = 0; number < sidebar.buttonCount; number++) {
            const char* label = game->definitions.entityTypes[sidebar.buttonTypes[number]].label;
            PanelBox box = sidebarLabelBox(sidebar.buttons[number]);
            PanelFit fit = panelFitLine(game->fonts, FONT_ROLE_TEXT, label, box.width);
            if (fit.shortened) {
                fprintf(stderr, "the label %s does not fit its button\n", label);
            }
            CHECK(!fit.shortened && strcmp(fit.text, label) == 0);
            CHECK(fit.size >= fontsSmallest(game->fonts, FONT_ROLE_TEXT));
            CHECK(fontsTextWidth(game->fonts, FONT_ROLE_TEXT, fit.size, label) <= box.width);
            CHECK(fontsLineHeight(game->fonts, FONT_ROLE_TEXT, fit.size) <= box.height);
            checked++;
        }
    }
    CHECK(checked >= 9);
}

/* A long Turkish label shrinks, and one too long even then ends in an ellipsis. */
static void testFittingShrinksThenShortens(const Game* game) {
    const char* label = "Ağır Zırhlı Araç";
    float full = fontsTextWidth(game->fonts, FONT_ROLE_TEXT, 14, label);
    PanelFit shrunk = panelFitLine(game->fonts, FONT_ROLE_TEXT, label, full * 0.9F);
    CHECK(!shrunk.shortened && shrunk.size < 14 && strcmp(shrunk.text, label) == 0);
    PanelFit shortened = panelFitLine(game->fonts, FONT_ROLE_TEXT, label, full * 0.5F);
    CHECK(shortened.shortened && shortened.size == 11);
    CHECK(endsWithEllipsis(shortened.text));
    CHECK(strncmp(shortened.text, label, strlen(shortened.text) - 3) == 0);
    CHECK(fontsTextWidth(game->fonts, FONT_ROLE_TEXT, 11, shortened.text) <= full * 0.5F);
}

/* A wrapped text keeps its words, and a text with more lines than allowed shows an ellipsis. */
static void testWrappedText(const Game* game) {
    PanelList* list = calloc(1, sizeof *list);
    CHECK(list != NULL);
    const char* message = "Reinforcements have arrived at the western road.";
    float width = fontsTextWidth(game->fonts, FONT_ROLE_TEXT, 14, "Reinforcements have");
    uint32_t lines = panelAddWrappedText(list, game->fonts, FONT_ROLE_TEXT, 14, message, 10.0F,
                                         20.0F, width, 8, (Color){255, 255, 255, 255});
    CHECK(lines == list->count && lines >= 3);
    CHECK(strcmp(list->items[0].text, "Reinforcements have") == 0);
    CHECK(list->items[1].top > list->items[0].top);
    CHECK(!endsWithEllipsis(list->items[lines - 1].text));

    panelClear(list);
    lines = panelAddWrappedText(list, game->fonts, FONT_ROLE_TEXT, 14, message, 10.0F, 20.0F, width,
                                2, (Color){255, 255, 255, 255});
    CHECK(lines == 2 && endsWithEllipsis(list->items[1].text));
    CHECK(fontsTextWidth(game->fonts, FONT_ROLE_TEXT, 14, list->items[1].text) <= width);
    free(list);
}

/* Without fonts the panel still lays out, with texts of size zero that the renderer skips. */
static void testWithoutFonts(void) {
    PanelFit fit = panelFitLine(NULL, FONT_ROLE_TEXT, "Barracks", 10.0F);
    CHECK(fit.size == 0 && !fit.shortened && strcmp(fit.text, "Barracks") == 0);
    CHECK(panelTextWidth(NULL, FONT_ROLE_HEADING, 17, "4700") == 0.0F);
}

/* Applies one command on the next tick and publishes the world. */
static void giveAndPublish(World* world, Command command, WorldSnapshot* snapshot) {
    command.tick = world->tick + 1;
    worldTick(world, &command, 1);
    worldPublish(world, snapshot);
}

static Command factoryOrder(uint8_t type, Handle factory, uint16_t parameter) {
    Command command = {.type = type, .parameter = parameter, .entityCount = 1};
    command.entities[0] = factory;
    return command;
}

/*
 * Two barracks produce dummies. Without a primary factory the order goes
 * to the shortest queue, which is the first barracks on a tie. Once the
 * second is primary, the orders go there until its queue is full, and
 * then back to the shortest queue, as they do once it is destroyed.
 */
static void testPrimaryFactoryTakesOrders(void) {
    GameDefinitions definitions = testEconomyDefinitions();
    World* world = malloc(sizeof *world);
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    static uint8_t terrain[32 * 32];
    CHECK(world != NULL && snapshot != NULL);
    CHECK(worldCreate(world, &definitions, 32, 32, terrain, 1, 5));
    worldSpawn(world, TEST_PLANT, 0, testPosition(4, 4), 0);
    Handle first = worldSpawn(world, TEST_BARRACKS, 0, testPosition(8, 4), 0);
    Handle second = worldSpawn(world, TEST_BARRACKS, 0, testPosition(12, 4), 0);
    worldTick(world, NULL, 0);
    worldPublish(world, snapshot);
    InterfaceView view = {.definitions = &definitions,
                          .snapshot = snapshot,
                          .windowWidth = 1280.0F,
                          .windowHeight = 720.0F};
    CHECK(handleEquals(sidebarStatus(&view, 0, TEST_DUMMY).freeFactory, first));

    giveAndPublish(world, factoryOrder(COMMAND_PRIMARY, second, 0), snapshot);
    CHECK(handleEquals(sidebarStatus(&view, 0, TEST_DUMMY).freeFactory, second));
    giveAndPublish(world, factoryOrder(COMMAND_PRODUCE, second, TEST_DUMMY), snapshot);
    CHECK(handleEquals(sidebarStatus(&view, 0, TEST_DUMMY).freeFactory, second));

    /* The second barracks' queue holds two orders, so a full queue sends the next to the first. */
    giveAndPublish(world, factoryOrder(COMMAND_PRODUCE, second, TEST_DUMMY), snapshot);
    CHECK(handleEquals(sidebarStatus(&view, 0, TEST_DUMMY).freeFactory, first));

    world->pendingDamage[handleIndex(second)] = 1000 * FIXED_ONE;
    worldTick(world, NULL, 0);
    worldPublish(world, snapshot);
    CHECK(interfaceFindEntity(snapshot, second) == NULL);
    CHECK(handleEquals(sidebarStatus(&view, 0, TEST_DUMMY).freeFactory, first));
    worldDestroy(world);
    free(world);
    free(snapshot);
}

/* Finds the text item with the text, or returns NULL. */
static const PanelItem* findText(const PanelList* list, const char* text) {
    for (uint32_t number = 0; number < list->count; number++) {
        if (list->items[number].kind == PANEL_TEXT && strcmp(list->items[number].text, text) == 0) {
            return &list->items[number];
        }
    }
    return NULL;
}

/* Tells whether a box of exactly the colour lies in the list. */
static bool hasBox(const PanelList* list, Color color) {
    for (uint32_t number = 0; number < list->count; number++) {
        const PanelItem* item = &list->items[number];
        if (item->kind == PANEL_BOX && item->color.red == color.red &&
            item->color.green == color.green && item->color.blue == color.blue) {
            return true;
        }
    }
    return false;
}

/*
 * The objectives show with their marks, a message shows until its end
 * tick, and the banner tells the local player the outcome once the
 * mission is over.
 */
static void testMissionPanel(const Game* game) {
    MissionStatus* status = calloc(1, sizeof *status);
    WorldSnapshot* snapshot = calloc(1, sizeof *snapshot);
    PanelList* list = calloc(1, sizeof *list);
    CHECK(status != NULL && snapshot != NULL && list != NULL);
    strcpy(status->title, "Foothold");
    status->objectiveCount = 2;
    status->objectives[0] = (MissionObjective){"pass", "Take the pass.", MISSION_OBJECTIVE_DONE};
    status->objectives[1] = (MissionObjective){"yard", "Keep the yard.", MISSION_OBJECTIVE_FAILED};
    status->messageCount = 1;
    status->messages[0] = (MissionMessage){"Reinforcements have arrived.", 100, 280};
    snapshot->tick = 200;
    InterfaceView view = {.definitions = &game->definitions,
                          .snapshot = snapshot,
                          .windowWidth = 1280.0F,
                          .windowHeight = 720.0F,
                          .fonts = game->fonts,
                          .mission = status};
    missionPanelDescribe(&view, 0, 1040.0F, list);
    CHECK(findText(list, "Foothold") != NULL && findText(list, "Take the pass.") != NULL);
    CHECK(findText(list, "Foothold")->font == FONT_ROLE_HEADING);
    CHECK(findText(list, "Keep the yard.")->font == FONT_ROLE_TEXT);
    CHECK(hasBox(list, (Color){110, 210, 100, 255}) && hasBox(list, (Color){235, 80, 60, 255}));
    const PanelItem* message = findText(list, "Reinforcements have arrived.");
    CHECK(message != NULL && message->top > 600.0F && message->color.alpha == 255);
    CHECK(findText(list, "Mission accomplished") == NULL);

    /* In its last second the message fades, and once it has ended it is gone. */
    panelClear(list);
    snapshot->tick = 265;
    missionPanelDescribe(&view, 0, 1040.0F, list);
    message = findText(list, "Reinforcements have arrived.");
    CHECK(message != NULL && message->color.alpha < 255);
    panelClear(list);
    snapshot->tick = 280;
    status->over = true;
    status->outcomes[0] = MISSION_LOST;
    status->outcomes[1] = MISSION_WON;
    missionPanelDescribe(&view, 0, 1040.0F, list);
    CHECK(findText(list, "Reinforcements have arrived.") == NULL);
    const PanelItem* banner = findText(list, "Mission failed");
    CHECK(banner != NULL && banner->fontSize == 2 * fontsSize(game->fonts, FONT_ROLE_HEADING));
    panelClear(list);
    missionPanelDescribe(&view, 1, 1040.0F, list);
    CHECK(findText(list, "Mission accomplished") != NULL);

    /* A game that is not a mission shows nothing of it. */
    panelClear(list);
    view.mission = NULL;
    missionPanelDescribe(&view, 0, 1040.0F, list);
    CHECK(list->count == 0);
    free(status);
    free(snapshot);
    free(list);
}

/* Returns the first item of the kind in the list, or NULL. */
static const PanelItem* findKind(const PanelList* list, PanelItemKind kind) {
    for (uint32_t number = 0; number < list->count; number++) {
        if (list->items[number].kind == kind) {
            return &list->items[number];
        }
    }
    return NULL;
}

/*
 * A cut-scene covers the window in black, fits the picture without
 * changing its shape and centres its subtitle near the bottom; a panel
 * video sits at the top right of the map area with its subtitle below. A
 * paused cut-scene shows its sign, and a transparent panel video no frame.
 * The picture is a stand-in pointer, because the layout never reads it.
 */
static void testVideoPanels(const Game* game) {
    PanelList* list = calloc(1, sizeof *list);
    CHECK(list != NULL);
    const GraphicsVideo* picture = (const GraphicsVideo*)list;
    InterfaceVideo video = {picture, 1920, 1080, "Hold the line, commander.", false, false};
    videoPanelDescribeCutscene(list, game->fonts, 1280.0F, 1024.0F, &video);
    CHECK(list->items[0].kind == PANEL_BOX && list->items[0].width == 1280.0F);
    const PanelItem* shown = findKind(list, PANEL_VIDEO);
    CHECK(shown != NULL && shown->video == picture && shown->width == 1280.0F);
    CHECK(shown->height == 720.0F && shown->top == 152.0F);
    const PanelItem* subtitle = findText(list, "Hold the line, commander.");
    CHECK(subtitle != NULL && subtitle->top > 800.0F);
    float subtitleWidth =
        fontsTextWidth(game->fonts, FONT_ROLE_TEXT, subtitle->fontSize, subtitle->text);
    CHECK(fabsf(subtitle->left + subtitleWidth / 2.0F - 640.0F) < 1.0F);
    /* A paused cut-scene adds its sign of two bars over the picture. */
    uint32_t playingItems = list->count;
    panelClear(list);
    video.paused = true;
    videoPanelDescribeCutscene(list, game->fonts, 1280.0F, 1024.0F, &video);
    CHECK(list->count == playingItems + 2);
    video.paused = false;

    panelClear(list);
    video.subtitle = NULL;
    video.picture = NULL;
    videoPanelDescribeCorner(list, game->fonts, 1040.0F, &video);
    CHECK(findKind(list, PANEL_VIDEO) == NULL && findKind(list, PANEL_TEXT) == NULL);
    video.picture = picture;
    videoPanelDescribeCorner(list, game->fonts, 1040.0F, &video);
    shown = findKind(list, PANEL_VIDEO);
    CHECK(shown != NULL && shown->left + shown->width <= 1040.0F && shown->top < 20.0F);
    CHECK(fabsf(shown->width / shown->height - 16.0F / 9.0F) < 0.01F);
    /* A transparent panel video draws no frame behind it, so the map shows through. */
    CHECK(list->items[0].kind == PANEL_BOX);
    panelClear(list);
    video.transparent = true;
    videoPanelDescribeCorner(list, game->fonts, 1040.0F, &video);
    CHECK(list->items[0].kind == PANEL_VIDEO);
    free(list);
}

int main(void) {
    testPrimaryFactoryTakesOrders();
    Game* game = loadGame();
    testLabelsFit(game);
    testFittingShrinksThenShortens(game);
    testWrappedText(game);
    testMissionPanel(game);
    testVideoPanels(game);
    unloadGame(game);
    testWithoutFonts();
    return EXIT_SUCCESS;
}

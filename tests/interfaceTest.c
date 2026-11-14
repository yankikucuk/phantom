/*
 * Tests the interface without a graphics card: every label of the test
 * game must fit its sidebar button without being shortened, and the panel
 * builder must shrink, wrap and shorten texts that are too wide, with a
 * visible ellipsis rather than a silent cut.
 */

#include "check.h"
#include "data/definitionsLoader.h"
#include "interface/panelBuilder.h"
#include "interface/sidebar.h"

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
        game->fonts = fontsLoad(&game->definitions, PHANTOM_GAME_FOLDER, error, sizeof error);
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
    for (uint8_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        sidebar.tab = tab;
        sidebarLayout(&sidebar, &game->definitions, 1280.0F, 720.0F);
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

int main(void) {
    Game* game = loadGame();
    testLabelsFit(game);
    testFittingShrinksThenShortens(game);
    testWrappedText(game);
    unloadGame(game);
    testWithoutFonts();
    return EXIT_SUCCESS;
}

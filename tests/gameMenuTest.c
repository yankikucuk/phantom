/*
 * Tests the menus over a running match without fonts or a window: F10's
 * game menu answers Resume, Save, Leave and Quit and opens the settings,
 * which report their change on the way back, and the end of a mission
 * offers to continue a campaign only after a victory.
 */

#include "strategy/application/gameMenu.h"
#include "check.h"
#include "engine/ui/menus.h"

#include <stdlib.h>

enum {
    WIDTH = 1280,
    HEIGHT = 720,
};

static PanelList list;
static WidgetContext widgets;

/* Describes the menu once with the input and returns the choice. */
static GameMenuChoice frame(GameMenu* menu, GameSettings* settings, PlatformInput input) {
    panelClear(&list);
    widgetsBegin(&widgets, &list, NULL, &input, (WidgetFrame){0.1F, 1280.0F, 720.0F});
    GameMenuChoice choice = gameMenuDescribe(menu, &widgets, NULL, WIDTH, HEIGHT, settings, true);
    widgetsEnd(&widgets);
    return choice;
}

/* Clicks the box's middle: a press and a release, and returns the choice of the release. */
static GameMenuChoice click(GameMenu* menu, GameSettings* settings, PanelBox box) {
    float x = box.left + box.width / 2.0F;
    float y = box.top + box.height / 2.0F;
    frame(menu, settings,
          (PlatformInput){.mouseX = x,
                          .mouseY = y,
                          .mouseInWindow = true,
                          .leftDown = true,
                          .leftPressed = true});
    return frame(
        menu, settings,
        (PlatformInput){.mouseX = x, .mouseY = y, .mouseInWindow = true, .leftReleased = true});
}

static PanelBox mainRow(uint32_t row) {
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 300.0F, 5);
    return menuRow(&column, row);
}

static void testGameMenu(void) {
    GameSettings settings = settingsDefaults();
    GameMenu menu = {0};
    CHECK(frame(&menu, &settings, (PlatformInput){0}) == GAME_MENU_NOTHING);
    gameMenuToggle(&menu);
    CHECK(menu.page == GAME_MENU_MAIN);
    CHECK(click(&menu, &settings, mainRow(0)) == GAME_MENU_RESUME && menu.page == GAME_MENU_CLOSED);
    gameMenuToggle(&menu);
    CHECK(click(&menu, &settings, mainRow(1)) == GAME_MENU_SAVE && menu.page == GAME_MENU_CLOSED);
    gameMenuToggle(&menu);
    CHECK(click(&menu, &settings, mainRow(2)) == GAME_MENU_NOTHING);
    CHECK(menu.page == GAME_MENU_SETTINGS);
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 420.0F, SETTINGS_VOLUME_COUNT + 2);
    CHECK(click(&menu, &settings, menuRow(&column, SETTINGS_VOLUME_COUNT + 1)) ==
          GAME_MENU_SETTINGS_CHANGED);
    CHECK(menu.page == GAME_MENU_MAIN);
    CHECK(click(&menu, &settings, mainRow(3)) == GAME_MENU_LEAVE);
    CHECK(click(&menu, &settings, mainRow(4)) == GAME_MENU_QUIT);
}

/* Clicks the first button of the end screen and returns the choice. */
static GameMenuChoice clickEnd(const MissionStatus* status, bool inCampaign) {
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 460.0F, status->objectiveCount + 3);
    float x = column.left + column.width / 2.0F;
    float y = column.top + (float)status->objectiveCount * 26.0F + MENU_ROW_GAP * 2 + 10.0F;
    PlatformInput press = {
        .mouseX = x, .mouseY = y, .mouseInWindow = true, .leftDown = true, .leftPressed = true};
    PlatformInput release = {.mouseX = x, .mouseY = y, .mouseInWindow = true, .leftReleased = true};
    GameMenuChoice choice = GAME_MENU_NOTHING;
    for (int step = 0; step < 2; step++) {
        panelClear(&list);
        widgetsBegin(&widgets, &list, NULL, step == 0 ? &press : &release,
                     (WidgetFrame){0.1F, 1280.0F, 720.0F});
        choice = gameMenuDescribeEnd(&widgets, NULL, WIDTH, HEIGHT, status, 0, inCampaign);
        widgetsEnd(&widgets);
    }
    return choice;
}

static void testEndScreen(void) {
    MissionStatus status = {.objectiveCount = 1, .over = true};
    status.objectives[0].state = MISSION_OBJECTIVE_DONE;
    status.outcomes[0] = MISSION_WON;
    CHECK(clickEnd(&status, true) == GAME_MENU_CONTINUE);
    CHECK(clickEnd(&status, false) == GAME_MENU_LEAVE);
    status.outcomes[0] = MISSION_LOST;
    CHECK(clickEnd(&status, true) == GAME_MENU_LEAVE);
}

int main(void) {
    testGameMenu();
    testEndScreen();
    return EXIT_SUCCESS;
}

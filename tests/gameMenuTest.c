/*
 * Tests the menus over a running match without fonts or a window: F10's
 * game menu answers Resume, Save, Leave and Quit and opens the settings,
 * which report their change on the way back and rebind the keys of the
 * interface's actions on their keys page, and the end of a mission
 * offers to continue a campaign only after a victory.
 */

#include "strategy/application/gameMenu.h"
#include "check.h"
#include "engine/ui/menus.h"
#include "strategy/interface/interfaceKeys.h"

#include <stdlib.h>
#include <string.h>

enum {
    WIDTH = 1280,
    HEIGHT = 720,
};

static PanelList list;
static WidgetContext widgets;
static KeyBindings bindings;

/* Describes the menu once with the input and returns the choice. */
static GameMenuChoice frame(GameMenu* menu, GameSettings* settings, PlatformInput input) {
    panelClear(&list);
    widgetsBegin(&widgets, &list, NULL, &input, (WidgetFrame){0.1F, 1280.0F, 720.0F});
    GameMenuChoice choice =
        gameMenuDescribe(menu, &widgets, NULL, WIDTH, HEIGHT, settings, &bindings, true);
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
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 420.0F, SETTINGS_VOLUME_COUNT + 3);
    CHECK(click(&menu, &settings, menuRow(&column, SETTINGS_VOLUME_COUNT + 2)) ==
          GAME_MENU_SETTINGS_CHANGED);
    CHECK(menu.page == GAME_MENU_MAIN);
    CHECK(click(&menu, &settings, mainRow(3)) == GAME_MENU_LEAVE);
    CHECK(click(&menu, &settings, mainRow(4)) == GAME_MENU_QUIT);
}

/* Returns the box of the key button of the action on the keys page, as menus.c lays it out. */
static PanelBox keyButton(uint32_t action) {
    float width = 460.0F;
    float height = (float)(bindings.count + 1) * 34.0F + MENU_ROW_HEIGHT;
    float top = (HEIGHT - height) / 2.0F;
    top = top > 80.0F ? top : 80.0F;
    float left = (WIDTH - width) / 2.0F;
    return panelBox(left + width * 0.6F, top + (float)action * 34.0F, width * 0.4F, 28.0F);
}

static GameMenuChoice pressKey(GameMenu* menu, GameSettings* settings, PlatformKey key) {
    PlatformInput input = {.mouseX = 5.0F, .mouseY = 5.0F, .mouseInWindow = true};
    input.keysPressed[key] = true;
    return frame(menu, settings, input);
}

/*
 * The settings' keys page binds the next key pressed to the clicked
 * action and writes it into the settings; a key that another action had
 * hands that action the old key, Escape cancels the wait, and Defaults
 * gives every action its default key again.
 */
static void testKeysPage(void) {
    GameSettings settings = settingsDefaults();
    keyBindingsResolve(&bindings, INTERFACE_ACTIONS, INTERFACE_ACTION_COUNT, &settings);
    GameMenu menu = {0};
    gameMenuToggle(&menu);
    click(&menu, &settings, mainRow(2));
    MenuColumn column = menuColumn(WIDTH, HEIGHT, 420.0F, SETTINGS_VOLUME_COUNT + 3);
    click(&menu, &settings, menuRow(&column, SETTINGS_VOLUME_COUNT + 1));
    CHECK(menu.settings.page == SETTINGS_PAGE_KEYS);

    click(&menu, &settings, keyButton(INTERFACE_ACTION_ATTACK_MOVE));
    CHECK(menu.settings.capturing == INTERFACE_ACTION_ATTACK_MOVE + 1);
    pressKey(&menu, &settings, PLATFORM_KEY_Q);
    CHECK(menu.settings.capturing == 0);
    CHECK(interfaceKey(&bindings, INTERFACE_ACTION_ATTACK_MOVE) == PLATFORM_KEY_Q);
    CHECK(strcmp(settingsBinding(&settings, "attackMove"), "Q") == 0);

    /* F5 belongs to the quick save, which takes the attack move's Q in return. */
    click(&menu, &settings, keyButton(INTERFACE_ACTION_ATTACK_MOVE));
    pressKey(&menu, &settings, PLATFORM_KEY_F5);
    CHECK(interfaceKey(&bindings, INTERFACE_ACTION_ATTACK_MOVE) == PLATFORM_KEY_F5);
    CHECK(interfaceKey(&bindings, INTERFACE_ACTION_QUICK_SAVE) == PLATFORM_KEY_Q);
    CHECK(strcmp(settingsBinding(&settings, "quickSave"), "Q") == 0);

    click(&menu, &settings, keyButton(INTERFACE_ACTION_SKIP));
    pressKey(&menu, &settings, PLATFORM_KEY_ESCAPE);
    CHECK(menu.settings.capturing == 0);
    CHECK(interfaceKey(&bindings, INTERFACE_ACTION_SKIP) == PLATFORM_KEY_SPACE);

    float buttonsTop = keyButton(bindings.count).top;
    click(&menu, &settings, panelBox((WIDTH - 460.0F) / 2.0F, buttonsTop, 100.0F, 30.0F));
    CHECK(interfaceKey(&bindings, INTERFACE_ACTION_ATTACK_MOVE) == PLATFORM_KEY_A);
    CHECK(strcmp(settingsBinding(&settings, "quickSave"), "F5") == 0);

    /* The bindings survive the settings file, and a key name of no key keeps the default. */
    GameSettings reread = settingsDefaults();
    settingsBind(&reread, "attackMove", "Q");
    settingsBind(&reread, "gameMenu", "No such key");
    KeyBindings resolved;
    keyBindingsResolve(&resolved, INTERFACE_ACTIONS, INTERFACE_ACTION_COUNT, &reread);
    CHECK(interfaceKey(&resolved, INTERFACE_ACTION_ATTACK_MOVE) == PLATFORM_KEY_Q);
    CHECK(interfaceKey(&resolved, INTERFACE_ACTION_GAME_MENU) == PLATFORM_KEY_F10);
    CHECK(platformKeyNamed("Page Down") == PLATFORM_KEY_PAGE_DOWN);
    CHECK(strcmp(platformKeyName(PLATFORM_KEY_DIGIT7), "7") == 0);
}

/*
 * In a replay, 0 chooses everything and a player's digit that player's
 * eyes; digits beyond the players choose nothing, and so does a digit
 * bound to an action of the interface.
 */
static void testReplayViewpoint(void) {
    PlatformInput input = {0};
    CHECK(interfaceReplayViewpoint(&input, &bindings, 2) == -1);
    input.keysPressed[PLATFORM_KEY_DIGIT2] = true;
    CHECK(interfaceReplayViewpoint(&input, &bindings, 2) == 2);
    CHECK(interfaceReplayViewpoint(&input, &bindings, 1) == -1);
    input.keysPressed[PLATFORM_KEY_DIGIT2] = false;
    input.keysPressed[PLATFORM_KEY_DIGIT0] = true;
    CHECK(interfaceReplayViewpoint(&input, &bindings, 2) == 0);
    GameSettings bound = settingsDefaults();
    settingsBind(&bound, "quickSave", "0");
    KeyBindings quickSaveOnZero;
    keyBindingsResolve(&quickSaveOnZero, INTERFACE_ACTIONS, INTERFACE_ACTION_COUNT, &bound);
    CHECK(interfaceReplayViewpoint(&input, &quickSaveOnZero, 2) == -1);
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
    keyBindingsResolve(&bindings, INTERFACE_ACTIONS, INTERFACE_ACTION_COUNT, NULL);
    testGameMenu();
    testKeysPage();
    testReplayViewpoint();
    testEndScreen();
    return EXIT_SUCCESS;
}

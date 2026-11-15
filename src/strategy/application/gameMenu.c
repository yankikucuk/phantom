#include "strategy/application/gameMenu.h"

#include "engine/ui/menus.h"

#include <stdio.h>

enum {
    MENU_WIDGETS = 700,
    END_WIDGETS = 800,
    OBJECTIVE_ROW = 26,
};

static const Color TEXT_COLOR = {214, 210, 198, 255};
static const Color DONE_COLOR = {120, 200, 120, 255};
static const Color FAILED_COLOR = {220, 110, 100, 255};

void gameMenuToggle(GameMenu* menu) {
    menu->page = menu->page == GAME_MENU_CLOSED ? GAME_MENU_MAIN : GAME_MENU_CLOSED;
}

GameMenuChoice gameMenuDescribe(GameMenu* menu, WidgetContext* widgets, const Fonts* fonts,
                                float width, float height, GameSettings* settings,
                                KeyBindings* bindings, bool canSave) {
    if (menu->page == GAME_MENU_CLOSED) {
        return GAME_MENU_NOTHING;
    }
    menuVeil(widgets->list, width, height);
    if (menu->page == GAME_MENU_SETTINGS) {
        if (settingsScreenDescribe(&menu->settings, widgets, fonts, width, height, settings,
                                   bindings)) {
            menu->page = GAME_MENU_MAIN;
            return GAME_MENU_SETTINGS_CHANGED;
        }
        return GAME_MENU_NOTHING;
    }
    static const char* const labels[] = {"Resume", "Save game", "Settings", "Leave the match",
                                         "Quit the game"};
    enum { ROWS = sizeof labels / sizeof labels[0] };
    MenuColumn column = menuColumn(width, height, 300.0F, ROWS);
    menuTitle(widgets->list, fonts, &column, "Game menu");
    GameMenuChoice choice = GAME_MENU_NOTHING;
    for (uint32_t row = 0; row < ROWS; row++) {
        if (row == 1 && !canSave) {
            continue;
        }
        if (widgetButton(widgets, MENU_WIDGETS + row, menuRow(&column, row), labels[row], false)) {
            static const GameMenuChoice choices[] = {GAME_MENU_RESUME, GAME_MENU_SAVE,
                                                     GAME_MENU_NOTHING, GAME_MENU_LEAVE,
                                                     GAME_MENU_QUIT};
            choice = choices[row];
            if (row == 2) {
                menu->page = GAME_MENU_SETTINGS;
                menu->settings = (SettingsScreen){0};
            }
        }
    }
    if (choice == GAME_MENU_RESUME || choice == GAME_MENU_SAVE) {
        menu->page = GAME_MENU_CLOSED;
    }
    return choice;
}

/* Returns the heading of the end of a mission for the player. */
static const char* endHeading(const MissionStatus* status, uint8_t localPlayer) {
    if (status->outcomes[localPlayer] == MISSION_WON) {
        return "Victory";
    }
    return status->outcomes[localPlayer] == MISSION_LOST ? "Defeat" : "The mission is over";
}

GameMenuChoice gameMenuDescribeEnd(WidgetContext* widgets, const Fonts* fonts, float width,
                                   float height, const MissionStatus* status, uint8_t localPlayer,
                                   bool inCampaign) {
    menuVeil(widgets->list, width, height);
    uint32_t objectives = status->objectiveCount;
    MenuColumn column = menuColumn(width, height, 460.0F, objectives + 3);
    menuTitle(widgets->list, fonts, &column, endHeading(status, localPlayer));
    float top = column.top;
    for (uint32_t number = 0; number < objectives; number++) {
        const MissionObjective* objective = &status->objectives[number];
        Color color = objective->state == MISSION_OBJECTIVE_DONE     ? DONE_COLOR
                      : objective->state == MISSION_OBJECTIVE_FAILED ? FAILED_COLOR
                                                                     : TEXT_COLOR;
        char line[MISSION_TEXT_CAPACITY + 8];
        snprintf(line, sizeof line, "%s %s",
                 objective->state == MISSION_OBJECTIVE_DONE     ? "+"
                 : objective->state == MISSION_OBJECTIVE_FAILED ? "x"
                                                                : "-",
                 objective->text);
        panelAddFittedText(widgets->list, fonts, FONT_ROLE_TEXT, line,
                           panelBox(column.left, top, column.width, OBJECTIVE_ROW), color);
        top += OBJECTIVE_ROW;
    }
    bool won = status->outcomes[localPlayer] == MISSION_WON;
    MenuColumn buttons = {column.left, top + MENU_ROW_GAP * 2, column.width};
    uint32_t row = 0;
    if (inCampaign && won &&
        widgetButton(widgets, END_WIDGETS, menuRow(&buttons, row++), "Continue the campaign",
                     false)) {
        return GAME_MENU_CONTINUE;
    }
    if (widgetButton(widgets, END_WIDGETS + 1, menuRow(&buttons, row++), "Leave the match",
                     false)) {
        return GAME_MENU_LEAVE;
    }
    if (widgetButton(widgets, END_WIDGETS + 2, menuRow(&buttons, row), "Quit the game", false)) {
        return GAME_MENU_QUIT;
    }
    return GAME_MENU_NOTHING;
}

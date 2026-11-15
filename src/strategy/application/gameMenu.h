#pragma once

#include "engine/data/settings.h"
#include "engine/render/fonts.h"
#include "engine/ui/menus.h"
#include "engine/ui/panelBuilder.h"
#include "engine/ui/widgets.h"
#include "strategy/mission/missionStatus.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The menus over a running match, as decision 60 of the project decides:
 * the game menu that F10 opens, with the player's settings, and the screen
 * at the end of a mission. They are drawn over the game behind a veil and
 * answer with what the player chose; the application acts on it.
 */

typedef enum GameMenuChoice {
    GAME_MENU_NOTHING,
    GAME_MENU_RESUME,
    GAME_MENU_SAVE,
    GAME_MENU_SETTINGS_CHANGED,
    /* The player leaves the match for the front end, or leaves the game. */
    GAME_MENU_LEAVE,
    GAME_MENU_QUIT,
    /* At the end of a campaign's mission, the player goes on to the next. */
    GAME_MENU_CONTINUE,
} GameMenuChoice;

typedef enum GameMenuPage {
    GAME_MENU_CLOSED,
    GAME_MENU_MAIN,
    GAME_MENU_SETTINGS,
} GameMenuPage;

typedef struct GameMenu {
    GameMenuPage page;
    SettingsScreen settings;
} GameMenu;

/* Opens the menu at its first page, or closes it. */
void gameMenuToggle(GameMenu* menu);

/*
 * Describes the open menu over the game with its widgets, and returns the
 * player's choice. The settings page changes the settings and the key
 * bindings at once and answers GAME_MENU_SETTINGS_CHANGED when the player
 * leaves it, so the caller writes them and applies the volumes.
 */
GameMenuChoice gameMenuDescribe(GameMenu* menu, WidgetContext* widgets, const Fonts* fonts,
                                float width, float height, GameSettings* settings,
                                KeyBindings* bindings, bool canSave);

/*
 * Describes the screen at the end of a mission for the local player,
 * counted from zero: victory, defeat or the mission's end, its objectives
 * as they ended, and the way on. A campaign's mission offers to continue
 * when the player won it.
 */
GameMenuChoice gameMenuDescribeEnd(WidgetContext* widgets, const Fonts* fonts, float width,
                                   float height, const MissionStatus* status, uint8_t localPlayer,
                                   bool inCampaign);

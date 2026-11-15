#pragma once

#include "engine/data/settings.h"
#include "engine/render/fonts.h"
#include "engine/ui/keyBindings.h"
#include "engine/ui/panelBuilder.h"
#include "engine/ui/widgets.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The parts of menu screens that any game shares: a column of rows in the
 * middle of the window, a title above it, a dimmed veil over a game that
 * a menu interrupts, and the screen of the player's settings. The game's
 * own screens are built from these and the widgets.
 */

enum {
    MENU_ROW_HEIGHT = 36,
    MENU_ROW_GAP = 10,
    MENU_TITLE_SIZE = 30,
};

/* A column of rows of equal height, centred in the window. */
typedef struct MenuColumn {
    float left;
    float top;
    float width;
} MenuColumn;

/* Returns the column of the width that holds the rows, centred in the window. */
MenuColumn menuColumn(float windowWidth, float windowHeight, float width, uint32_t rows);

/* Returns the box of a row of the column, counted from zero. */
PanelBox menuRow(const MenuColumn* column, uint32_t row);

/* Writes the title of a menu, centred above its column. */
void menuTitle(PanelList* list, const Fonts* fonts, const MenuColumn* column, const char* title);

/* Covers the whole window with a veil, so a menu stands out over a game. */
void menuVeil(PanelList* list, float windowWidth, float windowHeight);

/*
 * Describes the screen of the player's settings: a slider for every
 * volume, a field for the language of subtitles, a button to the keys when
 * the game has key bindings, and a button to go back. The keys page lists
 * every action with its key; clicking one waits for the next key pressed,
 * which Escape cancels, and binds it, and Defaults gives every action its
 * default again. Everything changes the settings at once; it returns true
 * when the player pressed Back on the first page, and the caller then
 * writes the settings. The widget numbers from SETTINGS_SCREEN_FIRST_WIDGET
 * on are its own.
 */
enum {
    SETTINGS_SCREEN_FIRST_WIDGET = 9000,
};

typedef enum SettingsPage {
    SETTINGS_PAGE_MAIN,
    SETTINGS_PAGE_KEYS,
} SettingsPage;

/* What the settings screen remembers between frames: its page, and the action awaiting a key. */
typedef struct SettingsScreen {
    SettingsPage page;
    /* The action whose key the next key press gives, plus one, or zero for none. */
    uint32_t capturing;
} SettingsScreen;

bool settingsScreenDescribe(SettingsScreen* screen, WidgetContext* widgets, const Fonts* fonts,
                            float windowWidth, float windowHeight, GameSettings* settings,
                            KeyBindings* bindings);

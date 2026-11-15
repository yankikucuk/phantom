#include "engine/ui/menus.h"

#include <stdio.h>
#include <string.h>

static const Color TITLE_COLOR = {236, 232, 220, 255};
static const Color VEIL_COLOR = {8, 9, 12, 190};

/* The labels of the volumes, in the order of SettingsVolume. */
static const char* const VOLUME_LABELS[SETTINGS_VOLUME_COUNT] = {
    "Master volume", "Music", "Effects", "Voices", "Interface", "Videos",
};

MenuColumn menuColumn(float windowWidth, float windowHeight, float width, uint32_t rows) {
    float height = (float)rows * MENU_ROW_HEIGHT + (float)(rows > 0 ? rows - 1 : 0) * MENU_ROW_GAP;
    float left = (windowWidth - width) / 2.0F;
    float top = (windowHeight - height) / 2.0F;
    return (MenuColumn){left > 0.0F ? left : 0.0F, top > 80.0F ? top : 80.0F, width};
}

PanelBox menuRow(const MenuColumn* column, uint32_t row) {
    return panelBox(column->left, column->top + (float)row * (MENU_ROW_HEIGHT + MENU_ROW_GAP),
                    column->width, MENU_ROW_HEIGHT);
}

void menuTitle(PanelList* list, const Fonts* fonts, const MenuColumn* column, const char* title) {
    PanelBox area =
        panelBox(column->left - column->width, column->top - 70.0F, column->width * 3.0F, 50.0F);
    panelAddCentredText(list, fonts, FONT_ROLE_HEADING, MENU_TITLE_SIZE, title, area, TITLE_COLOR);
}

void menuVeil(PanelList* list, float windowWidth, float windowHeight) {
    panelAddBox(list, panelBox(0.0F, 0.0F, windowWidth, windowHeight), VEIL_COLOR);
}

enum {
    /* The widgets of the first page, then those of the keys page, by their offsets. */
    KEYS_BUTTON = SETTINGS_VOLUME_COUNT + 2,
    KEYS_DEFAULTS = 90,
    KEYS_BACK = 91,
    KEYS_FIRST_ACTION = 100,
};

/* The rows of the keys page are lower than a menu's, so a game's actions fit. */
static const float KEY_ROW_HEIGHT = 28.0F;
static const float KEY_ROW_GAP = 6.0F;
static const float KEY_LABEL_SHARE = 0.6F;

/*
 * While an action waits for its key, the first key pressed binds it, and
 * Escape cancels. The keys are the screen's while it waits.
 */
static void captureKey(SettingsScreen* screen, WidgetContext* widgets, GameSettings* settings,
                       KeyBindings* bindings) {
    if (screen->capturing == 0) {
        return;
    }
    widgets->keyboardUsed = true;
    const bool* pressed = widgets->input->keysPressed;
    if (pressed[PLATFORM_KEY_ESCAPE]) {
        screen->capturing = 0;
        return;
    }
    for (uint32_t key = 0; key < PLATFORM_KEY_COUNT; key++) {
        if (pressed[key] && keyBindingsAllows((PlatformKey)key)) {
            keyBindingsAssign(bindings, settings, screen->capturing - 1, (PlatformKey)key);
            screen->capturing = 0;
            return;
        }
    }
}

/* Describes the keys page: every action with its key, then Defaults and Back. */
static void describeKeys(SettingsScreen* screen, WidgetContext* widgets, const Fonts* fonts,
                         float windowWidth, float windowHeight, GameSettings* settings,
                         KeyBindings* bindings) {
    captureKey(screen, widgets, settings, bindings);
    float width = 460.0F;
    float height = (float)(bindings->count + 1) * (KEY_ROW_HEIGHT + KEY_ROW_GAP) + MENU_ROW_HEIGHT;
    float top = (windowHeight - height) / 2.0F;
    MenuColumn column = {(windowWidth - width) / 2.0F, top > 80.0F ? top : 80.0F, width};
    menuTitle(widgets->list, fonts, &column, "Keys");
    float labelWidth = width * KEY_LABEL_SHARE;
    for (uint32_t action = 0; action < bindings->count; action++) {
        float rowTop = column.top + (float)action * (KEY_ROW_HEIGHT + KEY_ROW_GAP);
        panelAddFittedText(widgets->list, fonts, FONT_ROLE_TEXT, bindings->actions[action].label,
                           panelBox(column.left, rowTop, labelWidth - 10.0F, KEY_ROW_HEIGHT),
                           TITLE_COLOR);
        bool waiting = screen->capturing == action + 1;
        const char* shown =
            waiting ? "Press a key" : platformKeyName(keyBindingsKey(bindings, action));
        PanelBox button =
            panelBox(column.left + labelWidth, rowTop, width - labelWidth, KEY_ROW_HEIGHT);
        if (widgetButton(widgets, SETTINGS_SCREEN_FIRST_WIDGET + KEYS_FIRST_ACTION + action, button,
                         shown, waiting)) {
            screen->capturing = action + 1;
        }
    }
    float buttonsTop =
        column.top + (float)bindings->count * (KEY_ROW_HEIGHT + KEY_ROW_GAP) + KEY_ROW_GAP;
    float half = (width - MENU_ROW_GAP) / 2.0F;
    if (widgetButton(widgets, SETTINGS_SCREEN_FIRST_WIDGET + KEYS_DEFAULTS,
                     panelBox(column.left, buttonsTop, half, MENU_ROW_HEIGHT), "Defaults", false)) {
        keyBindingsReset(bindings, settings);
        screen->capturing = 0;
    }
    if (widgetButton(widgets, SETTINGS_SCREEN_FIRST_WIDGET + KEYS_BACK,
                     panelBox(column.left + half + MENU_ROW_GAP, buttonsTop, half, MENU_ROW_HEIGHT),
                     "Back", false)) {
        screen->page = SETTINGS_PAGE_MAIN;
        screen->capturing = 0;
    }
}

bool settingsScreenDescribe(SettingsScreen* screen, WidgetContext* widgets, const Fonts* fonts,
                            float windowWidth, float windowHeight, GameSettings* settings,
                            KeyBindings* bindings) {
    if (screen->page == SETTINGS_PAGE_KEYS && bindings != NULL) {
        describeKeys(screen, widgets, fonts, windowWidth, windowHeight, settings, bindings);
        return false;
    }
    bool hasKeys = bindings != NULL && bindings->count > 0;
    uint32_t rows = SETTINGS_VOLUME_COUNT + 2 + (hasKeys ? 1 : 0);
    MenuColumn column = menuColumn(windowWidth, windowHeight, 420.0F, rows);
    menuTitle(widgets->list, fonts, &column, "Settings");
    for (uint32_t volume = 0; volume < SETTINGS_VOLUME_COUNT; volume++) {
        float value = (float)settings->volumes[volume];
        if (widgetSlider(widgets, SETTINGS_SCREEN_FIRST_WIDGET + volume, menuRow(&column, volume),
                         VOLUME_LABELS[volume], &value, 0.0F, 100.0F)) {
            settings->volumes[volume] = (uint32_t)(value + 0.5F);
        }
    }
    /* The language of subtitles, such as en or tr, with its label at the left of the row. */
    PanelBox languageRow = menuRow(&column, SETTINGS_VOLUME_COUNT);
    PanelBox label = panelBox(languageRow.left, languageRow.top, 200.0F, languageRow.height);
    panelAddFittedText(widgets->list, fonts, FONT_ROLE_TEXT, "Subtitle language", label,
                       TITLE_COLOR);
    widgetTextField(widgets, SETTINGS_SCREEN_FIRST_WIDGET + SETTINGS_VOLUME_COUNT,
                    panelBox(languageRow.left + 210.0F, languageRow.top, languageRow.width - 210.0F,
                             languageRow.height),
                    settings->language, sizeof settings->language);
    uint32_t row = SETTINGS_VOLUME_COUNT + 1;
    if (hasKeys && widgetButton(widgets, SETTINGS_SCREEN_FIRST_WIDGET + KEYS_BUTTON,
                                menuRow(&column, row++), "Keys", false)) {
        screen->page = SETTINGS_PAGE_KEYS;
    }
    return widgetButton(widgets, SETTINGS_SCREEN_FIRST_WIDGET + SETTINGS_VOLUME_COUNT + 1,
                        menuRow(&column, row), "Back", false);
}

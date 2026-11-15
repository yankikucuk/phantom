#include "engine/ui/menus.h"

#include <stdio.h>
#include <string.h>

static const Color TITLE_COLOR = {236, 232, 220, 255};
static const Color VEIL_COLOR = {8, 9, 12, 190};

/* The labels of the volumes, in the order of SettingsVolume. */
static const char* const VOLUME_LABELS[SETTINGS_VOLUME_COUNT] = {
    "Master volume", "Music", "Effects", "Voices", "Interface",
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

bool settingsScreenDescribe(WidgetContext* widgets, const Fonts* fonts, float windowWidth,
                            float windowHeight, GameSettings* settings) {
    enum { ROWS = SETTINGS_VOLUME_COUNT + 2 };
    MenuColumn column = menuColumn(windowWidth, windowHeight, 420.0F, ROWS);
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
    return widgetButton(widgets, SETTINGS_SCREEN_FIRST_WIDGET + SETTINGS_VOLUME_COUNT + 1,
                        menuRow(&column, SETTINGS_VOLUME_COUNT + 1), "Back", false);
}

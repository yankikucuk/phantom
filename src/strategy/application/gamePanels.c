#include "strategy/application/gamePanels.h"

void gamePanelsDescribe(const GameCode* code, WidgetContext* widgets, const Fonts* fonts,
                        const GameDefinitions* definitions, const WorldSnapshot* snapshot,
                        uint8_t localPlayer, float width, float height) {
    if (code == NULL) {
        return;
    }
    for (uint32_t number = 0; number < code->panelCount && number < GAME_PANELS_MAX; number++) {
        const PhantomPanelDefinition* definition = &code->panels[number];
        PhantomPanel panel = {
            .widgets = widgets,
            .fonts = fonts,
            .definitions = definitions,
            .snapshot = snapshot,
            .localPlayer = localPlayer,
            .width = width,
            .height = height,
            .firstWidget = GAME_PANEL_FIRST_WIDGET + number * GAME_PANEL_WIDGETS,
        };
        definition->onDescribe(&panel, definition->userData);
    }
}

#pragma once

#include "engine/render/fonts.h"
#include "engine/ui/widgets.h"
#include "phantom/panel.h"
#include "strategy/match/gameCode.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The game's own panels of phantom/panel.h, as the window describes them
 * every frame over the map, under the menus. The public functions in
 * src/api/panel.c work on this frame's PhantomPanel.
 */

enum {
    /* A game has at most this many panels, each with its own band of widget numbers. */
    GAME_PANELS_MAX = 8,
    GAME_PANEL_FIRST_WIDGET = 20000,
    GAME_PANEL_WIDGETS = 1000,
};

/* What a panel's handler may draw on and read during its call. */
struct PhantomPanel {
    WidgetContext* widgets;
    const Fonts* fonts;
    const GameDefinitions* definitions;
    const WorldSnapshot* snapshot;
    uint8_t localPlayer;
    float width;
    float height;
    /* The widget number of the panel's button 0, from which its ids count. */
    uint32_t firstWidget;
};

/*
 * Calls every panel of the code, in its order, to describe itself with the
 * widgets over the map area of the size, for the local player, counted from
 * zero, with what the snapshot shows.
 */
void gamePanelsDescribe(const GameCode* code, WidgetContext* widgets, const Fonts* fonts,
                        const GameDefinitions* definitions, const WorldSnapshot* snapshot,
                        uint8_t localPlayer, float width, float height);

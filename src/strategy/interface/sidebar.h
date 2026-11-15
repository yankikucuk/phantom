#pragma once

#include "engine/core/handle.h"
#include "engine/ui/panelBuilder.h"
#include "strategy/interface/interfaceView.h"
#include "strategy/render/renderer.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The sidebar on the right side of the window, as classic strategy games
 * have it. From the top down it shows the stock of every resource, the
 * power that the player's buildings make and use, two tabs for buildings
 * and units, a button for every entity type that can be built, and the
 * buttons that sell and repair the selected buildings and make the selected
 * factories primary. The sidebar lays
 * itself out for the size of the window, answers which part of it lies
 * under a point, and describes itself as the items of a panel, which the
 * renderer draws without knowing what they mean. Labels and buttons are
 * written in the game's text font, and the stock and the power in its
 * heading font.
 */

enum {
    SIDEBAR_WIDTH = 240,
    SIDEBAR_MAX_BUTTONS = 24,
};

typedef enum SidebarTab {
    SIDEBAR_TAB_BUILDINGS,
    SIDEBAR_TAB_UNITS,
    SIDEBAR_TAB_COUNT,
} SidebarTab;

/* The parts of the sidebar that a point can lie on. */
typedef enum SidebarTarget {
    /* The point lies on the map, outside the sidebar. */
    SIDEBAR_OUTSIDE,
    /* The point lies on the sidebar, but on nothing that reacts. */
    SIDEBAR_PANEL,
    SIDEBAR_TAB,
    SIDEBAR_BUTTON,
    SIDEBAR_SELL,
    SIDEBAR_REPAIR,
    SIDEBAR_PRIMARY,
    /* The minimap, where a click moves the camera and a right click orders the selection. */
    SIDEBAR_MINIMAP,
} SidebarTarget;

/* What lies under a point: the part, and the tab or the entity type of a button. */
typedef struct SidebarHit {
    SidebarTarget target;
    uint32_t value;
} SidebarHit;

/* The layout of the sidebar for one frame. */
typedef struct Sidebar {
    PanelBox panel;
    /* The whole map fitted into the top of the sidebar, keeping its proportions. */
    PanelBox minimap;
    PanelBox tabs[SIDEBAR_TAB_COUNT];
    PanelBox sell;
    PanelBox repair;
    PanelBox primary;
    float stockTop;
    float powerTop;
    uint8_t tab;
    /*
     * The buttons of the open tab fill rows of two between the tabs and the
     * actions. When there are more rows than room, the area scrolls: the
     * scroll is the first row shown, which the interface keeps, and only
     * the buttons of the rows shown are laid out.
     */
    PanelBox buttonArea;
    uint32_t scrollRow;
    uint32_t rowCount;
    uint32_t visibleRows;
    uint32_t buttonCount;
    uint16_t buttonTypes[SIDEBAR_MAX_BUTTONS];
    PanelBox buttons[SIDEBAR_MAX_BUTTONS];
} Sidebar;

/*
 * How the production of one entity type stands for a player, as the
 * snapshot shows it. An available type has its prerequisites and a
 * factory that produces it. The free factory is the one that the next
 * order goes to: the primary factory of a kind that produces the type,
 * while it has room in its queue, and otherwise the factory with room that
 * holds the fewest orders. The ready factory holds a finished order of the
 * type at its head, and the last factory holds the last order of the type,
 * which a cancel takes away first.
 */
typedef struct ProductionStatus {
    bool available;
    bool affordable;
    uint32_t queued;
    bool producing;
    Fixed progress;
    bool ready;
    Handle freeFactory;
    Handle readyFactory;
    Handle lastFactory;
} ProductionStatus;

/*
 * Lays out the sidebar along the right edge of a window of the given size:
 * the minimap of a map of the size at its top, and a button for every
 * entity type of the open tab that can be built.
 */
void sidebarLayout(Sidebar* sidebar, const GameDefinitions* definitions, uint32_t mapWidth,
                   uint32_t mapHeight, float windowWidth, float windowHeight);

/*
 * Scrolls the buttons by the rows, up for negative ones, within the rows
 * there are; the next layout shows the rows from there on.
 */
void sidebarScroll(Sidebar* sidebar, int32_t rows);

/* Opens the tab, which shows its buttons from the first row on. */
void sidebarOpenTab(Sidebar* sidebar, uint8_t tab);

/* Writes the map place under a point of the minimap, which must lie on it. */
void sidebarMinimapPlace(const Sidebar* sidebar, uint32_t mapWidth, uint32_t mapHeight, float x,
                         float y, float* mapX, float* mapY);

/* Tells which part of the sidebar lies under the point. */
SidebarHit sidebarHitTest(const Sidebar* sidebar, float x, float y);

/*
 * Writes the tooltip of what lies under the hit for the player: a button
 * tells its type's label and hotkey, its cost and time, the buildings it
 * still needs and its description; the tabs and the actions tell what they
 * do. It returns false when the hit has no tooltip.
 */
bool sidebarTooltip(const Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                    SidebarHit hit, char* text, size_t capacity);

/* Finds how the production of the entity type stands for the player. */
ProductionStatus sidebarStatus(const InterfaceView* view, uint8_t player, uint16_t entityType);

/*
 * Returns the box in which a button writes its label, below its icon. Every
 * label is fitted into this box, and the sidebar test checks that each
 * label of the game fits without being shortened.
 */
PanelBox sidebarLabelBox(PanelBox button);

/*
 * Adds the laid out sidebar for the player to the panel: the stock, the
 * power, the tabs, the buttons with their icons, progress, queue counts and
 * dimming, and the buttons for selling and repairing.
 */
void sidebarDescribe(const Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                     PanelList* panel);

#include "phantom/panel.h"

#include "engine/ui/panelBuilder.h"
#include "strategy/application/gamePanels.h"

#include <string.h>

/*
 * The public functions of a game's panels. They draw through the frame's
 * widgets and read the snapshot that the window shows, as
 * strategy/application/gamePanels.h lays the panel out.
 */

static Color colorOf(PhantomColor color) {
    return (Color){color.red, color.green, color.blue, color.alpha};
}

/* Returns the widget number of a panel's id, or zero for an id out of its range. */
static uint32_t widgetOf(const PhantomPanel* panel, int id) {
    if (id < 1 || id >= GAME_PANEL_WIDGETS) {
        return 0;
    }
    return panel->firstWidget + (uint32_t)id;
}

void phantomPanelArea(const PhantomPanel* panel, float* width, float* height) {
    *width = panel->width;
    *height = panel->height;
}

int phantomPanelLocalPlayer(const PhantomPanel* panel) {
    return panel->localPlayer + 1;
}

uint32_t phantomPanelTick(const PhantomPanel* panel) {
    return panel->snapshot->tick;
}

int64_t phantomPanelStock(const PhantomPanel* panel, const char* resource) {
    for (uint32_t number = 0; number < panel->definitions->resourceCount; number++) {
        if (resource != NULL && strcmp(panel->definitions->resources[number].name, resource) == 0) {
            return panel->snapshot->players[panel->localPlayer].stock[number];
        }
    }
    return -1;
}

uint32_t phantomPanelCountOwn(const PhantomPanel* panel, const char* type) {
    uint32_t count = 0;
    for (uint32_t number = 0; type != NULL && number < panel->snapshot->entityCount; number++) {
        const EntityView* view = &panel->snapshot->entities[number];
        count += view->owner == panel->localPlayer &&
                 strcmp(panel->definitions->entityTypes[view->entityType].name, type) == 0;
    }
    return count;
}

void phantomPanelBox(PhantomPanel* panel, float left, float top, float width, float height,
                     PhantomColor color) {
    panelAddBox(panel->widgets->list, panelBox(left, top, width, height), colorOf(color));
}

void phantomPanelText(PhantomPanel* panel, float left, float top, const char* text,
                      PhantomColor color, bool heading) {
    if (text == NULL || panel->fonts == NULL) {
        return;
    }
    FontRole role = heading ? FONT_ROLE_HEADING : FONT_ROLE_TEXT;
    panelAddText(panel->widgets->list, role, fontsSize(panel->fonts, role), text, left, top,
                 colorOf(color));
}

float phantomPanelTextWidth(const PhantomPanel* panel, const char* text) {
    if (text == NULL || panel->fonts == NULL) {
        return 0.0F;
    }
    return panelTextWidth(panel->fonts, FONT_ROLE_TEXT, fontsSize(panel->fonts, FONT_ROLE_TEXT),
                          text);
}

bool phantomPanelButton(PhantomPanel* panel, int id, float left, float top, float width,
                        float height, const char* label) {
    uint32_t widget = widgetOf(panel, id);
    if (widget == 0 || label == NULL) {
        return false;
    }
    return widgetButton(panel->widgets, widget, panelBox(left, top, width, height), label, false);
}

void phantomPanelTooltip(PhantomPanel* panel, int id, float left, float top, float width,
                         float height, const char* text) {
    uint32_t widget = widgetOf(panel, id);
    if (widget != 0 && text != NULL) {
        widgetTooltip(panel->widgets, widget, panelBox(left, top, width, height), text);
    }
}

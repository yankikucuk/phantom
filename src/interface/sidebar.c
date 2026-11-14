#include "interface/sidebar.h"

#include "render/bitmapFont.h"

#include <stdio.h>
#include <string.h>

/* The sidebar keeps this margin inside its edges and between its parts. */
static const float MARGIN = 8.0F;
static const float LINE_HEIGHT = 20.0F;
static const float TAB_HEIGHT = 24.0F;
static const float BUTTON_HEIGHT = 78.0F;
static const float ACTION_HEIGHT = 24.0F;
/* The icon of a button fills its top, above the label. */
static const float ICON_HEIGHT = 58.0F;
/* Headings and numbers are drawn with font pixels of two, labels with font pixels of one. */
static const float LARGE_TEXT = 2.0F;
static const float SMALL_TEXT = 1.0F;

static const Color PANEL_BACK = {26, 28, 33, 255};
static const Color PANEL_EDGE = {70, 76, 88, 255};
static const Color TEXT = {226, 228, 232, 255};
static const Color FAINT_TEXT = {150, 154, 162, 255};
static const Color TAB_OPEN = {74, 82, 98, 255};
static const Color TAB_CLOSED = {40, 44, 52, 255};
static const Color BUTTON_BACK = {44, 48, 57, 255};
static const Color ICON_PLAIN = {255, 255, 255, 255};
static const Color ICON_UNAFFORDABLE = {170, 150, 150, 255};
static const Color ICON_LOCKED = {130, 130, 136, 255};
static const Color LOCKED_VEIL = {10, 10, 12, 110};
static const Color PROGRESS_VEIL = {0, 0, 0, 140};
static const Color PROGRESS_BAR = {110, 220, 110, 255};
static const Color READY_TEXT = {250, 228, 120, 255};
static const Color COUNT_BACK = {0, 0, 0, 170};
static const Color POWER_BACK = {16, 16, 18, 255};
static const Color POWER_GOOD = {110, 210, 100, 255};
static const Color POWER_SHORT = {235, 80, 60, 255};

static const char* const TAB_NAMES[SIDEBAR_TAB_COUNT] = {"BUILD", "UNITS"};

static SidebarBox box(float left, float top, float width, float height) {
    return (SidebarBox){left, top, width, height};
}

static bool belongsToTab(const EntityDefinition* type, uint8_t tab) {
    bool building = (type->components & COMPONENT_BUILDING) != 0;
    return tab == SIDEBAR_TAB_BUILDINGS ? building : !building;
}

/* Every entity type of the open tab that some factory produces gets a button. */
static void layoutButtons(Sidebar* sidebar, const GameDefinitions* definitions, float top) {
    float inner = sidebar->panel.width - 2.0F * MARGIN;
    float width = (inner - MARGIN) / 2.0F;
    sidebar->buttonCount = 0;
    for (uint32_t type = 0; type < definitions->entityTypeCount; type++) {
        const EntityDefinition* definition = &definitions->entityTypes[type];
        if (!definition->buildable || definition->build.producers == 0 ||
            !belongsToTab(definition, sidebar->tab) ||
            sidebar->buttonCount == SIDEBAR_MAX_BUTTONS) {
            continue;
        }
        uint32_t number = sidebar->buttonCount++;
        uint32_t column = number % 2;
        uint32_t row = number / 2;
        float left = sidebar->panel.left + MARGIN + (float)column * (width + MARGIN);
        float buttonTop = top + (float)row * (BUTTON_HEIGHT + MARGIN);
        sidebar->buttonTypes[number] = (uint16_t)type;
        sidebar->buttons[number] = box(left, buttonTop, width, BUTTON_HEIGHT);
    }
}

void sidebarLayout(Sidebar* sidebar, const GameDefinitions* definitions, float windowWidth,
                   float windowHeight) {
    sidebar->panel = box(windowWidth - SIDEBAR_WIDTH, 0.0F, SIDEBAR_WIDTH, windowHeight);
    float left = sidebar->panel.left + MARGIN;
    float inner = SIDEBAR_WIDTH - 2.0F * MARGIN;
    float half = (inner - MARGIN) / 2.0F;
    sidebar->stockTop = MARGIN + 2.0F;
    sidebar->powerTop = sidebar->stockTop + LINE_HEIGHT * (float)definitions->resourceCount;
    float tabTop = sidebar->powerTop + LINE_HEIGHT + 14.0F;
    for (uint32_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        sidebar->tabs[tab] = box(left + (float)tab * (half + MARGIN), tabTop, half, TAB_HEIGHT);
    }
    layoutButtons(sidebar, definitions, tabTop + TAB_HEIGHT + MARGIN);
    float actionTop = windowHeight - MARGIN - ACTION_HEIGHT;
    sidebar->sell = box(left, actionTop, half, ACTION_HEIGHT);
    sidebar->repair = box(left + half + MARGIN, actionTop, half, ACTION_HEIGHT);
}

static bool contains(SidebarBox area, float x, float y) {
    return x >= area.left && x < area.left + area.width && y >= area.top &&
           y < area.top + area.height;
}

SidebarHit sidebarHitTest(const Sidebar* sidebar, float x, float y) {
    if (!contains(sidebar->panel, x, y)) {
        return (SidebarHit){SIDEBAR_OUTSIDE, 0};
    }
    for (uint32_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        if (contains(sidebar->tabs[tab], x, y)) {
            return (SidebarHit){SIDEBAR_TAB, tab};
        }
    }
    for (uint32_t number = 0; number < sidebar->buttonCount; number++) {
        if (contains(sidebar->buttons[number], x, y)) {
            return (SidebarHit){SIDEBAR_BUTTON, sidebar->buttonTypes[number]};
        }
    }
    if (contains(sidebar->sell, x, y)) {
        return (SidebarHit){SIDEBAR_SELL, 0};
    }
    if (contains(sidebar->repair, x, y)) {
        return (SidebarHit){SIDEBAR_REPAIR, 0};
    }
    return (SidebarHit){SIDEBAR_PANEL, 0};
}

/* Counts the orders of the type in one factory and notes what the factory offers. */
static void readFactory(const InterfaceView* view, const FactoryView* factory,
                        const EntityView* entity, uint16_t entityType, ProductionStatus* status,
                        uint32_t* shortestQueue) {
    uint32_t queueLength = view->definitions->entityTypes[entity->entityType].factory.queueLength;
    if (factory->queueCount < queueLength && factory->queueCount < *shortestQueue) {
        *shortestQueue = factory->queueCount;
        status->freeFactory = factory->entity;
    }
    for (uint32_t position = 0; position < factory->queueCount; position++) {
        if (factory->queue[position] == entityType) {
            status->queued++;
            status->lastFactory = factory->entity;
        }
    }
    if (factory->queueCount > 0 && factory->queue[0] == entityType) {
        status->producing = true;
        status->progress =
            factory->progress > status->progress ? factory->progress : status->progress;
        if (factory->ready) {
            status->ready = true;
            status->readyFactory = factory->entity;
        }
    }
}

ProductionStatus sidebarStatus(const InterfaceView* view, uint8_t player, uint16_t entityType) {
    ProductionStatus status = {0};
    const BuildDefinition* build = &view->definitions->entityTypes[entityType].build;
    const WorldSnapshot* snapshot = view->snapshot;
    bool hasFactory = false;
    uint32_t shortestQueue = UINT32_MAX;
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        const FactoryView* factory = &snapshot->factories[number];
        const EntityView* entity = interfaceFindEntity(snapshot, factory->entity);
        if (entity == NULL || entity->owner != player ||
            !(build->producers & ((EntityTypeSet)1 << entity->entityType))) {
            continue;
        }
        hasFactory = true;
        readFactory(view, factory, entity, entityType, &status, &shortestQueue);
    }
    const PlayerEconomy* economy = &snapshot->players[player];
    status.available =
        hasFactory && (economy->buildings & build->prerequisites) == build->prerequisites;
    status.affordable = true;
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        status.affordable &= economy->stock[resource] >= build->cost[resource];
    }
    return status;
}

static void addItem(Sidebar* sidebar, PanelItem item) {
    if (sidebar->itemCount < SIDEBAR_MAX_ITEMS) {
        sidebar->items[sidebar->itemCount++] = item;
    }
}

static void addBox(Sidebar* sidebar, SidebarBox area, Color color) {
    addItem(sidebar, (PanelItem){.kind = PANEL_BOX,
                                 .left = area.left,
                                 .top = area.top,
                                 .width = area.width,
                                 .height = area.height,
                                 .color = color});
}

/* Adds a text whose font pixels are the given size, with its top left corner at the point. */
static void addText(Sidebar* sidebar, const char* text, float left, float top, float pixel,
                    Color color) {
    PanelItem item = {
        .kind = PANEL_TEXT, .left = left, .top = top, .height = pixel, .color = color};
    snprintf(item.text, sizeof item.text, "%s", text);
    addItem(sidebar, item);
}

/* Adds a text that is centred in the box. */
static void addCentredText(Sidebar* sidebar, const char* text, SidebarBox area, float pixel,
                           Color color) {
    float width = bitmapFontTextWidth(text, pixel);
    float height = FONT_GLYPH_HEIGHT * pixel;
    addText(sidebar, text, area.left + (area.width - width) / 2.0F,
            area.top + (area.height - height) / 2.0F, pixel, color);
}

/* Adds a line with a name on the left and a value on the right. */
static void addLine(Sidebar* sidebar, const char* name, const char* value, float top,
                    Color valueColor) {
    float left = sidebar->panel.left + MARGIN;
    float right = sidebar->panel.left + sidebar->panel.width - MARGIN;
    addText(sidebar, name, left, top, LARGE_TEXT, FAINT_TEXT);
    addText(sidebar, value, right - bitmapFontTextWidth(value, LARGE_TEXT), top, LARGE_TEXT,
            valueColor);
}

static void describeStock(Sidebar* sidebar, const InterfaceView* view, uint8_t player) {
    const GameDefinitions* definitions = view->definitions;
    for (uint32_t resource = 0; resource < definitions->resourceCount; resource++) {
        const ResourceType* type = &definitions->resources[resource];
        char amount[PANEL_TEXT_CAPACITY];
        snprintf(amount, sizeof amount, "%u", view->snapshot->players[player].stock[resource]);
        Color color = {type->red, type->green, type->blue, 255};
        addLine(sidebar, type->name, amount, sidebar->stockTop + LINE_HEIGHT * (float)resource,
                color);
    }
}

/*
 * The power line shows what the buildings use and make, and the bar below
 * it fills with the share of the power that is used. It turns red when
 * the buildings use more than they make.
 */
static void describePower(Sidebar* sidebar, const PlayerEconomy* economy) {
    bool shortOfPower = economy->powerUsed > economy->powerMade;
    char value[PANEL_TEXT_CAPACITY];
    snprintf(value, sizeof value, "%d/%d", economy->powerUsed, economy->powerMade);
    addLine(sidebar, "POWER", value, sidebar->powerTop, shortOfPower ? POWER_SHORT : TEXT);
    float width = sidebar->panel.width - 2.0F * MARGIN;
    SidebarBox bar = box(sidebar->panel.left + MARGIN, sidebar->powerTop + 18.0F, width, 6.0F);
    addBox(sidebar, bar, POWER_BACK);
    float share = 1.0F;
    if (economy->powerMade > 0 && !shortOfPower) {
        share = (float)economy->powerUsed / (float)economy->powerMade;
    }
    bar.width *= economy->powerMade == 0 && economy->powerUsed == 0 ? 0.0F : share;
    addBox(sidebar, bar, shortOfPower ? POWER_SHORT : POWER_GOOD);
}

static void describeTabs(Sidebar* sidebar) {
    for (uint32_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        bool open = tab == sidebar->tab;
        addBox(sidebar, sidebar->tabs[tab], open ? TAB_OPEN : TAB_CLOSED);
        addCentredText(sidebar, TAB_NAMES[tab], sidebar->tabs[tab], LARGE_TEXT,
                       open ? TEXT : FAINT_TEXT);
    }
}

/*
 * Covers the part of the icon that is still to be produced with a veil
 * that shrinks from the top as production advances, and draws a bar of
 * the progress below the icon.
 */
static void describeProgress(Sidebar* sidebar, SidebarBox icon, Fixed progress) {
    float done = (float)progress / (float)FIXED_ONE;
    SidebarBox veil = box(icon.left, icon.top, icon.width, icon.height * (1.0F - done));
    addBox(sidebar, veil, PROGRESS_VEIL);
    addBox(sidebar, box(icon.left, icon.top + icon.height - 3.0F, icon.width * done, 3.0F),
           PROGRESS_BAR);
}

static void describeButton(Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                           uint32_t number) {
    SidebarBox button = sidebar->buttons[number];
    uint16_t type = sidebar->buttonTypes[number];
    ProductionStatus status = sidebarStatus(view, player, type);
    addBox(sidebar, button, BUTTON_BACK);
    SidebarBox icon =
        box(button.left + 4.0F, button.top + 4.0F, button.width - 8.0F, ICON_HEIGHT - 8.0F);
    Color tint = !status.available   ? ICON_LOCKED
                 : status.affordable ? ICON_PLAIN
                                     : ICON_UNAFFORDABLE;
    addItem(sidebar, (PanelItem){.kind = PANEL_ICON,
                                 .left = icon.left,
                                 .top = icon.top,
                                 .width = icon.width,
                                 .height = icon.height,
                                 .color = tint,
                                 .entityType = type,
                                 .owner = player});
    if (status.producing && !status.ready) {
        describeProgress(sidebar, icon, status.progress);
    }
    if (status.ready) {
        addCentredText(sidebar, "READY", icon, LARGE_TEXT, READY_TEXT);
    }
    if (status.queued > 0) {
        char count[PANEL_TEXT_CAPACITY];
        snprintf(count, sizeof count, "%u", status.queued);
        float width = bitmapFontTextWidth(count, LARGE_TEXT);
        SidebarBox badge =
            box(button.left + button.width - width - 8.0F, button.top + 2.0F, width + 6.0F, 18.0F);
        addBox(sidebar, badge, COUNT_BACK);
        addCentredText(sidebar, count, badge, LARGE_TEXT, TEXT);
    }
    /* A label that is too long for large letters is written in small ones. */
    const char* name = view->definitions->entityTypes[type].label;
    SidebarBox label =
        box(button.left, button.top + ICON_HEIGHT, button.width, BUTTON_HEIGHT - ICON_HEIGHT);
    float pixel =
        bitmapFontTextWidth(name, LARGE_TEXT) <= button.width - 2.0F ? LARGE_TEXT : SMALL_TEXT;
    addCentredText(sidebar, name, label, pixel, status.available ? TEXT : FAINT_TEXT);
    if (!status.available) {
        addBox(sidebar, button, LOCKED_VEIL);
    }
}

void sidebarDescribe(Sidebar* sidebar, const InterfaceView* view, uint8_t player) {
    sidebar->itemCount = 0;
    addBox(sidebar, sidebar->panel, PANEL_BACK);
    addBox(sidebar, box(sidebar->panel.left, 0.0F, 2.0F, sidebar->panel.height), PANEL_EDGE);
    describeStock(sidebar, view, player);
    describePower(sidebar, &view->snapshot->players[player]);
    describeTabs(sidebar);
    for (uint32_t number = 0; number < sidebar->buttonCount; number++) {
        describeButton(sidebar, view, player, number);
    }
    addBox(sidebar, sidebar->sell, TAB_CLOSED);
    addCentredText(sidebar, "SELL", sidebar->sell, LARGE_TEXT, TEXT);
    addBox(sidebar, sidebar->repair, TAB_CLOSED);
    addCentredText(sidebar, "REPAIR", sidebar->repair, LARGE_TEXT, TEXT);
}

#include "strategy/interface/sidebar.h"

#include <stdio.h>
#include <string.h>

/* The sidebar keeps this margin inside its edges and between its parts. */
static const float MARGIN = 8.0F;
static const float LINE_HEIGHT = 24.0F;
/* The baseline of a line of the stock or the power lies this far below the line's top. */
static const float LINE_BASELINE = 18.0F;
static const float TAB_HEIGHT = 26.0F;
static const float BUTTON_HEIGHT = 80.0F;
static const float ACTION_HEIGHT = 26.0F;
/* The icon of a button fills its top, above the label. */
static const float ICON_HEIGHT = 58.0F;
/* A label keeps this much room from the edges of its button. */
static const float LABEL_INSET = 3.0F;
/* The bar that marks a scrolling button area is this wide. */
static const float SCROLL_MARK_WIDTH = 3.0F;

static const Color PANEL_BACK = {26, 28, 33, 255};
/* The minimap of a player without its provider. */
static const Color MINIMAP_DARK = {8, 9, 11, 255};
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

static const char* const TAB_NAMES[SIDEBAR_TAB_COUNT] = {"Buildings", "Units"};

static bool belongsToTab(const EntityDefinition* type, uint8_t tab) {
    bool building = (type->components & COMPONENT_BUILDING) != 0;
    return tab == SIDEBAR_TAB_BUILDINGS ? building : !building;
}

static bool hasButton(const EntityDefinition* definition, uint8_t tab) {
    return definition->buildable && definition->build.producers != 0 &&
           belongsToTab(definition, tab);
}

/*
 * Every entity type of the open tab that some factory produces gets a
 * button, in rows of two from the top of the area; the rows before the
 * scroll and those past the area's bottom are left out.
 */
static void layoutButtons(Sidebar* sidebar, const GameDefinitions* definitions) {
    PanelBox area = sidebar->buttonArea;
    float width = (area.width - MARGIN) / 2.0F;
    uint32_t typeCount = 0;
    for (uint32_t type = 0; type < definitions->entityTypeCount; type++) {
        typeCount += hasButton(&definitions->entityTypes[type], sidebar->tab);
    }
    sidebar->rowCount = (typeCount + 1) / 2;
    float rowStep = BUTTON_HEIGHT + MARGIN;
    sidebar->visibleRows = area.height > 0.0F ? (uint32_t)((area.height + MARGIN) / rowStep) : 0;
    uint32_t lastScroll =
        sidebar->rowCount > sidebar->visibleRows ? sidebar->rowCount - sidebar->visibleRows : 0;
    sidebar->scrollRow = sidebar->scrollRow > lastScroll ? lastScroll : sidebar->scrollRow;
    sidebar->buttonCount = 0;
    uint32_t position = 0;
    for (uint32_t type = 0; type < definitions->entityTypeCount; type++) {
        if (!hasButton(&definitions->entityTypes[type], sidebar->tab)) {
            continue;
        }
        uint32_t row = position / 2;
        uint32_t column = position % 2;
        position++;
        bool shown = row >= sidebar->scrollRow && row < sidebar->scrollRow + sidebar->visibleRows;
        if (!shown || sidebar->buttonCount == SIDEBAR_MAX_BUTTONS) {
            continue;
        }
        uint32_t number = sidebar->buttonCount++;
        float left = area.left + (float)column * (width + MARGIN);
        float buttonTop = area.top + (float)(row - sidebar->scrollRow) * rowStep;
        sidebar->buttonTypes[number] = (uint16_t)type;
        sidebar->buttons[number] = panelBox(left, buttonTop, width, BUTTON_HEIGHT);
    }
}

void sidebarScroll(Sidebar* sidebar, int32_t rows) {
    int32_t moved = (int32_t)sidebar->scrollRow + rows;
    sidebar->scrollRow = moved < 0 ? 0 : (uint32_t)moved;
    uint32_t lastScroll =
        sidebar->rowCount > sidebar->visibleRows ? sidebar->rowCount - sidebar->visibleRows : 0;
    sidebar->scrollRow = sidebar->scrollRow > lastScroll ? lastScroll : sidebar->scrollRow;
}

void sidebarOpenTab(Sidebar* sidebar, uint8_t tab) {
    sidebar->tab = tab < SIDEBAR_TAB_COUNT ? tab : 0;
    sidebar->scrollRow = 0;
}

/* Fits the map into a square of the sidebar's width, keeping its proportions and centring it. */
static PanelBox minimapBox(float left, float top, float side, uint32_t mapWidth,
                           uint32_t mapHeight) {
    float width = side;
    float height = side;
    if (mapWidth > mapHeight) {
        height = side * (float)mapHeight / (float)mapWidth;
    } else if (mapHeight > mapWidth) {
        width = side * (float)mapWidth / (float)mapHeight;
    }
    return panelBox(left + (side - width) / 2.0F, top + (side - height) / 2.0F, width, height);
}

void sidebarLayout(Sidebar* sidebar, const GameDefinitions* definitions, uint32_t mapWidth,
                   uint32_t mapHeight, float windowWidth, float windowHeight) {
    sidebar->panel = panelBox(windowWidth - SIDEBAR_WIDTH, 0.0F, SIDEBAR_WIDTH, windowHeight);
    float left = sidebar->panel.left + MARGIN;
    float inner = SIDEBAR_WIDTH - 2.0F * MARGIN;
    float half = (inner - MARGIN) / 2.0F;
    sidebar->minimap =
        minimapBox(left, MARGIN, inner, mapWidth > 0 ? mapWidth : 1, mapHeight > 0 ? mapHeight : 1);
    float mapBottom = sidebar->minimap.top + sidebar->minimap.height;
    sidebar->stockTop = mapBottom + MARGIN;
    sidebar->powerTop = sidebar->stockTop + LINE_HEIGHT * (float)definitions->resourceCount;
    float tabTop = sidebar->powerTop + LINE_HEIGHT + 16.0F;
    for (uint32_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        sidebar->tabs[tab] =
            panelBox(left + (float)tab * (half + MARGIN), tabTop, half, TAB_HEIGHT);
    }
    float actionTop = windowHeight - MARGIN - ACTION_HEIGHT;
    float buttonsTop = tabTop + TAB_HEIGHT + MARGIN;
    sidebar->buttonArea = panelBox(left, buttonsTop, inner, actionTop - MARGIN - buttonsTop);
    layoutButtons(sidebar, definitions);
    float third = (inner - 2.0F * MARGIN) / 3.0F;
    sidebar->sell = panelBox(left, actionTop, third, ACTION_HEIGHT);
    sidebar->repair = panelBox(left + third + MARGIN, actionTop, third, ACTION_HEIGHT);
    sidebar->primary = panelBox(left + 2.0F * (third + MARGIN), actionTop, third, ACTION_HEIGHT);
}

void sidebarMinimapPlace(const Sidebar* sidebar, uint32_t mapWidth, uint32_t mapHeight, float x,
                         float y, float* mapX, float* mapY) {
    const PanelBox* box = &sidebar->minimap;
    *mapX = (x - box->left) / box->width * (float)mapWidth;
    *mapY = (1.0F - (y - box->top) / box->height) * (float)mapHeight;
}

static bool contains(PanelBox area, float x, float y) {
    return x >= area.left && x < area.left + area.width && y >= area.top &&
           y < area.top + area.height;
}

SidebarHit sidebarHitTest(const Sidebar* sidebar, float x, float y) {
    if (!contains(sidebar->panel, x, y)) {
        return (SidebarHit){SIDEBAR_OUTSIDE, 0};
    }
    if (contains(sidebar->minimap, x, y)) {
        return (SidebarHit){SIDEBAR_MINIMAP, 0};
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
    if (contains(sidebar->primary, x, y)) {
        return (SidebarHit){SIDEBAR_PRIMARY, 0};
    }
    return (SidebarHit){SIDEBAR_PANEL, 0};
}

/*
 * The shortest queues with room among all factories and among the primary
 * ones, which decide the factory that takes the next order.
 */
typedef struct QueueChoice {
    uint32_t shortest;
    Handle shortestFactory;
    uint32_t shortestPrimary;
    Handle primaryFactory;
} QueueChoice;

/* Counts the orders of the type in one factory and notes what the factory offers. */
static void readFactory(const InterfaceView* view, const FactoryView* factory,
                        const EntityView* entity, uint16_t entityType, ProductionStatus* status,
                        QueueChoice* choice) {
    uint32_t queueLength = view->definitions->entityTypes[entity->entityType].factory.queueLength;
    bool hasRoom = factory->queueCount < queueLength;
    if (hasRoom && factory->queueCount < choice->shortest) {
        choice->shortest = factory->queueCount;
        choice->shortestFactory = factory->entity;
    }
    if (hasRoom && factory->primary && factory->queueCount < choice->shortestPrimary) {
        choice->shortestPrimary = factory->queueCount;
        choice->primaryFactory = factory->entity;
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
    QueueChoice choice = {UINT32_MAX, HANDLE_NONE, UINT32_MAX, HANDLE_NONE};
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        const FactoryView* factory = &snapshot->factories[number];
        const EntityView* entity = interfaceFindEntity(snapshot, factory->entity);
        if (entity == NULL || entity->owner != player ||
            !(build->producers & ((EntityTypeSet)1 << entity->entityType))) {
            continue;
        }
        hasFactory = true;
        readFactory(view, factory, entity, entityType, &status, &choice);
    }
    /* Without a primary factory with room, the order falls back to the shortest queue. */
    status.freeFactory =
        handleIsNone(choice.primaryFactory) ? choice.shortestFactory : choice.primaryFactory;
    const PlayerEconomy* economy = &snapshot->players[player];
    status.available =
        hasFactory && (economy->buildings & build->prerequisites) == build->prerequisites;
    status.affordable = true;
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        status.affordable &= economy->stock[resource] >= build->cost[resource];
    }
    return status;
}

/* Returns the size of a role, or zero when there are no fonts. */
static uint32_t sizeOf(const Fonts* fonts, FontRole role) {
    return fonts == NULL ? 0 : fontsSize(fonts, role);
}

/* Returns the top of a line box of the role's size whose baseline lies at the height. */
static float topForBaseline(const Fonts* fonts, FontRole role, float baseline) {
    return fonts == NULL ? baseline : baseline - fontsAscent(fonts, role, fontsSize(fonts, role));
}

/*
 * Adds a line with a name in the text font on the left and a value in the
 * heading font on the right, both standing on one baseline.
 */
static void addLine(PanelList* panel, const Fonts* fonts, PanelBox area, const char* name,
                    const char* value, float top, Color valueColor) {
    float left = area.left + MARGIN;
    float right = area.left + area.width - MARGIN;
    float baseline = top + LINE_BASELINE;
    panelAddText(panel, FONT_ROLE_TEXT, sizeOf(fonts, FONT_ROLE_TEXT), name, left,
                 topForBaseline(fonts, FONT_ROLE_TEXT, baseline), FAINT_TEXT);
    uint32_t size = sizeOf(fonts, FONT_ROLE_HEADING);
    float width = panelTextWidth(fonts, FONT_ROLE_HEADING, size, value);
    panelAddText(panel, FONT_ROLE_HEADING, size, value, right - width,
                 topForBaseline(fonts, FONT_ROLE_HEADING, baseline), valueColor);
}

static void describeStock(const Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                          PanelList* panel) {
    const GameDefinitions* definitions = view->definitions;
    for (uint32_t resource = 0; resource < definitions->resourceCount; resource++) {
        const ResourceType* type = &definitions->resources[resource];
        char amount[PANEL_TEXT_CAPACITY];
        snprintf(amount, sizeof amount, "%u", view->snapshot->players[player].stock[resource]);
        Color color = {type->red, type->green, type->blue, 255};
        addLine(panel, view->fonts, sidebar->panel, type->label, amount,
                sidebar->stockTop + LINE_HEIGHT * (float)resource, color);
    }
}

/*
 * The power line shows what the buildings use and make, and the bar below
 * it fills with the share of the power that is used. It turns red when
 * the buildings use more than they make.
 */
static void describePower(const Sidebar* sidebar, const InterfaceView* view,
                          const PlayerEconomy* economy, PanelList* panel) {
    bool shortOfPower = economy->powerUsed > economy->powerMade;
    char value[PANEL_TEXT_CAPACITY];
    snprintf(value, sizeof value, "%d / %d", economy->powerUsed, economy->powerMade);
    addLine(panel, view->fonts, sidebar->panel, "Power", value, sidebar->powerTop,
            shortOfPower ? POWER_SHORT : TEXT);
    float width = sidebar->panel.width - 2.0F * MARGIN;
    PanelBox bar =
        panelBox(sidebar->panel.left + MARGIN, sidebar->powerTop + LINE_HEIGHT, width, 6.0F);
    panelAddBox(panel, bar, POWER_BACK);
    float share = 1.0F;
    if (economy->powerMade > 0 && !shortOfPower) {
        share = (float)economy->powerUsed / (float)economy->powerMade;
    }
    bar.width *= economy->powerMade == 0 && economy->powerUsed == 0 ? 0.0F : share;
    panelAddBox(panel, bar, shortOfPower ? POWER_SHORT : POWER_GOOD);
}

static void describeTabs(const Sidebar* sidebar, const Fonts* fonts, PanelList* panel) {
    for (uint32_t tab = 0; tab < SIDEBAR_TAB_COUNT; tab++) {
        bool open = tab == sidebar->tab;
        panelAddBox(panel, sidebar->tabs[tab], open ? TAB_OPEN : TAB_CLOSED);
        panelAddFittedText(panel, fonts, FONT_ROLE_TEXT, TAB_NAMES[tab], sidebar->tabs[tab],
                           open ? TEXT : FAINT_TEXT);
    }
}

/*
 * Covers the part of the icon that is still to be produced with a veil
 * that shrinks from the top as production advances, and draws a bar of
 * the progress below the icon.
 */
static void describeProgress(PanelList* panel, PanelBox icon, Fixed progress) {
    float done = (float)progress / (float)FIXED_ONE;
    PanelBox veil = panelBox(icon.left, icon.top, icon.width, icon.height * (1.0F - done));
    panelAddBox(panel, veil, PROGRESS_VEIL);
    panelAddBox(panel, panelBox(icon.left, icon.top + icon.height - 3.0F, icon.width * done, 3.0F),
                PROGRESS_BAR);
}

/* Shows the number of queued orders in a dark badge at the top right of the button. */
static void describeQueueCount(PanelList* panel, const Fonts* fonts, PanelBox button,
                               uint32_t queued) {
    char count[PANEL_TEXT_CAPACITY];
    snprintf(count, sizeof count, "%u", queued);
    uint32_t size = sizeOf(fonts, FONT_ROLE_HEADING);
    float width = panelTextWidth(fonts, FONT_ROLE_HEADING, size, count);
    PanelBox badge = panelBox(button.left + button.width - width - 10.0F, button.top + 2.0F,
                              width + 8.0F, 22.0F);
    panelAddBox(panel, badge, COUNT_BACK);
    panelAddCentredText(panel, fonts, FONT_ROLE_HEADING, size, count, badge, TEXT);
}

PanelBox sidebarLabelBox(PanelBox button) {
    return panelBox(button.left + LABEL_INSET, button.top + ICON_HEIGHT,
                    button.width - 2.0F * LABEL_INSET, BUTTON_HEIGHT - ICON_HEIGHT);
}

static void describeButton(const Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                           uint32_t number, PanelList* panel) {
    PanelBox button = sidebar->buttons[number];
    uint16_t type = sidebar->buttonTypes[number];
    ProductionStatus status = sidebarStatus(view, player, type);
    panelAddBox(panel, button, BUTTON_BACK);
    PanelBox icon =
        panelBox(button.left + 4.0F, button.top + 4.0F, button.width - 8.0F, ICON_HEIGHT - 8.0F);
    Color tint = !status.available   ? ICON_LOCKED
                 : status.affordable ? ICON_PLAIN
                                     : ICON_UNAFFORDABLE;
    panelAddItem(panel, (PanelItem){.kind = PANEL_ICON,
                                    .left = icon.left,
                                    .top = icon.top,
                                    .width = icon.width,
                                    .height = icon.height,
                                    .color = tint,
                                    .subject = type,
                                    .player = player});
    if (status.producing && !status.ready) {
        describeProgress(panel, icon, status.progress);
    }
    if (status.ready) {
        /* A dark band behind the word keeps it readable over any icon. */
        PanelBox band =
            panelBox(icon.left, icon.top + icon.height / 2.0F - 11.0F, icon.width, 22.0F);
        panelAddBox(panel, band, COUNT_BACK);
        panelAddFittedText(panel, view->fonts, FONT_ROLE_TEXT, "Ready", band, READY_TEXT);
    }
    if (status.queued > 0) {
        describeQueueCount(panel, view->fonts, button, status.queued);
    }
    panelAddFittedText(panel, view->fonts, FONT_ROLE_TEXT,
                       view->definitions->entityTypes[type].label, sidebarLabelBox(button),
                       status.available ? TEXT : FAINT_TEXT);
    if (!status.available) {
        panelAddBox(panel, button, LOCKED_VEIL);
    }
}

/*
 * Marks a scrolling button area with a thin bar along the sidebar's right
 * edge, whose lit part stands for the rows shown.
 */
static void describeScroll(const Sidebar* sidebar, PanelList* panel) {
    if (sidebar->rowCount <= sidebar->visibleRows || sidebar->rowCount == 0) {
        return;
    }
    PanelBox area = sidebar->buttonArea;
    PanelBox track = panelBox(sidebar->panel.left + sidebar->panel.width - SCROLL_MARK_WIDTH - 1.0F,
                              area.top, SCROLL_MARK_WIDTH, area.height);
    float share = (float)sidebar->visibleRows / (float)sidebar->rowCount;
    float offset = (float)sidebar->scrollRow / (float)sidebar->rowCount;
    panelAddBox(panel, track, TAB_CLOSED);
    panelAddBox(
        panel,
        panelBox(track.left, track.top + offset * track.height, track.width, share * track.height),
        TAB_OPEN);
}

void sidebarDescribe(const Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                     PanelList* panel) {
    panelAddBox(panel, sidebar->panel, PANEL_BACK);
    panelAddBox(panel, panelBox(sidebar->panel.left, 0.0F, 2.0F, sidebar->panel.height),
                PANEL_EDGE);
    if (view->snapshot->minimapAvailable[player]) {
        panelAddItem(panel, (PanelItem){.kind = PANEL_MINIMAP,
                                        .left = sidebar->minimap.left,
                                        .top = sidebar->minimap.top,
                                        .width = sidebar->minimap.width,
                                        .height = sidebar->minimap.height});
    } else {
        /* Without its provider the minimap stays dark, and the map shows nothing there. */
        panelAddBox(panel, sidebar->minimap, MINIMAP_DARK);
    }
    describeStock(sidebar, view, player, panel);
    describePower(sidebar, view, &view->snapshot->players[player], panel);
    describeTabs(sidebar, view->fonts, panel);
    for (uint32_t number = 0; number < sidebar->buttonCount; number++) {
        describeButton(sidebar, view, player, number, panel);
    }
    describeScroll(sidebar, panel);
    panelAddBox(panel, sidebar->sell, TAB_CLOSED);
    panelAddFittedText(panel, view->fonts, FONT_ROLE_TEXT, "Sell", sidebar->sell, TEXT);
    panelAddBox(panel, sidebar->repair, TAB_CLOSED);
    panelAddFittedText(panel, view->fonts, FONT_ROLE_TEXT, "Repair", sidebar->repair, TEXT);
    panelAddBox(panel, sidebar->primary, TAB_CLOSED);
    panelAddFittedText(panel, view->fonts, FONT_ROLE_TEXT, "Primary", sidebar->primary, TEXT);
}

/* Appends the formatted text to the text, as far as it fits. */
static void append(char* text, size_t capacity, const char* addition) {
    size_t used = strlen(text);
    if (used + 1 < capacity) {
        snprintf(text + used, capacity - used, "%s", addition);
    }
}

/* Writes a type's cost, as "800 Ore", the resources joined by commas, or "free". */
static void describeCost(const InterfaceView* view, const BuildDefinition* build, char* text,
                         size_t capacity) {
    bool any = false;
    for (uint32_t resource = 0; resource < view->definitions->resourceCount; resource++) {
        if (build->cost[resource] == 0) {
            continue;
        }
        char part[64];
        snprintf(part, sizeof part, "%s%u %s", any ? ", " : "", build->cost[resource],
                 view->definitions->resources[resource].label);
        append(text, capacity, part);
        any = true;
    }
    if (!any) {
        append(text, capacity, "free");
    }
}

/* Writes the prerequisites that the player still lacks, as " Needs: Barracks.", or nothing. */
static void describeMissing(const InterfaceView* view, uint8_t player, const BuildDefinition* build,
                            char* text, size_t capacity) {
    EntityTypeSet missing = build->prerequisites & ~view->snapshot->players[player].buildings;
    bool any = false;
    for (uint32_t type = 0; type < view->definitions->entityTypeCount; type++) {
        if (!(missing & ((EntityTypeSet)1 << type))) {
            continue;
        }
        append(text, capacity, any ? ", " : " Needs: ");
        append(text, capacity, view->definitions->entityTypes[type].label);
        any = true;
    }
    if (any) {
        append(text, capacity, ".");
    }
}

static void buttonTooltip(const InterfaceView* view, uint8_t player, uint16_t entityType,
                          char* text, size_t capacity) {
    const EntityDefinition* type = &view->definitions->entityTypes[entityType];
    snprintf(text, capacity, "%s", type->label);
    if (type->hotkey[0] != '\0') {
        append(text, capacity, " (");
        append(text, capacity, type->hotkey);
        append(text, capacity, ")");
    }
    append(text, capacity, ": ");
    describeCost(view, &type->build, text, capacity);
    char time[32];
    float seconds = (float)type->build.ticks / (float)view->definitions->ticksPerSecond;
    snprintf(time, sizeof time, ", %.0f s.", seconds);
    append(text, capacity, time);
    describeMissing(view, player, &type->build, text, capacity);
    if (type->description[0] != '\0') {
        append(text, capacity, " ");
        append(text, capacity, type->description);
    }
}

bool sidebarTooltip(const Sidebar* sidebar, const InterfaceView* view, uint8_t player,
                    SidebarHit hit, char* text, size_t capacity) {
    (void)sidebar;
    text[0] = '\0';
    switch (hit.target) {
    case SIDEBAR_BUTTON:
        buttonTooltip(view, player, (uint16_t)hit.value, text, capacity);
        return true;
    case SIDEBAR_TAB:
        /* The key may be bound to another, so the tooltip names the one that opens the tab. */
        snprintf(text, capacity, "%s. %s opens the other tab.", TAB_NAMES[hit.value],
                 platformKeyName(interfaceKey(view->keys, INTERFACE_ACTION_NEXT_TAB)));
        return true;
    case SIDEBAR_SELL: {
        int percent = (int)((int64_t)view->definitions->rules.sellShare * 100 / FIXED_ONE);
        snprintf(text, capacity, "Sell the selected buildings for %d%% of their cost.", percent);
        return true;
    }
    case SIDEBAR_REPAIR:
        snprintf(text, capacity, "Repair the selected buildings, or stop repairing them.");
        return true;
    case SIDEBAR_PRIMARY:
        snprintf(text, capacity,
                 "Make the selected factories primary: orders of their kind go to them first.");
        return true;
    default:
        return false;
    }
}

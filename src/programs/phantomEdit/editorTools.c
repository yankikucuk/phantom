#include "programs/phantomEdit/editorTools.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const Color PANEL_BACK = {26, 28, 33, 255};
static const Color HEADING = {150, 154, 162, 255};

static const float MARGIN = 10.0F;
static const float ROW_HEIGHT = 26.0F;
static const float GAP = 6.0F;
static const float LIST_ROW_HEIGHT = 22.0F;

enum {
    /* A list shows at most this many labels; definitions hold fewer. */
    MAX_LABELS = 256,
    /* The numbers of the widgets, which must be unique and not zero. */
    WIDGET_NEW = 1,
    WIDGET_OPEN,
    WIDGET_SAVE,
    WIDGET_SAVE_AS,
    WIDGET_UNDO,
    WIDGET_REDO,
    WIDGET_FIRST_TOOL,
    /* The four lists of the panel take the numbers from WIDGET_LIST on. */
    WIDGET_LIST = WIDGET_FIRST_TOOL + EDITOR_TOOL_COUNT,
    WIDGET_RADIUS = WIDGET_LIST + 4,
    WIDGET_STRENGTH,
    WIDGET_AMOUNT,
    WIDGET_FACING,
    WIDGET_FOLLOW,
    WIDGET_ERASE,
    WIDGET_AREA_NAME,
    WIDGET_REMOVE_AREA,
    WIDGET_TITLE,
    WIDGET_PLAYER_NAME,
    WIDGET_ADD_PLAYER,
    WIDGET_REMOVE_PLAYER,
    WIDGET_NEW_WIDTH,
    WIDGET_NEW_HEIGHT,
    WIDGET_SHOW_CLASSES,
    WIDGET_DECAL_ANGLE,
    WIDGET_DECAL_SCALE,
    WIDGET_DECAL_ROAD,
    WIDGET_PROP_FACING,
    WIDGET_PROP_SCALE,
};

static const char* const TOOL_NAMES[EDITOR_TOOL_COUNT] = {
    "Paint", "Class", "Resource", "Height", "Decals", "Props", "Units", "Areas", "Map",
};

static const char* const HEIGHT_MODE_NAMES[EDITOR_HEIGHT_MODE_COUNT] = {
    "Raise",
    "Lower",
    "Smooth",
    "Flatten",
};

/* The tool buttons stand in rows of this many. */
static const uint32_t TOOLS_PER_ROW = 4;

/* The colours of players added in the editor, one after another. */
static const uint8_t ADDED_COLOURS[][3] = {
    {80, 200, 96}, {236, 200, 60}, {170, 90, 220}, {60, 200, 210}, {240, 140, 50}, {220, 220, 220},
};

void editorToolsCreate(EditorTools* tools) {
    *tools = (EditorTools){
        .tool = EDITOR_TOOL_MATERIAL,
        .radius = 3.0F,
        .strength = 0.5F,
        .amount = 500.0F,
        .facingDegrees = 0.0F,
        .decalScale = 1.0F,
        .propScale = 1.0F,
    };
    snprintf(tools->newWidth, sizeof tools->newWidth, "64");
    snprintf(tools->newHeight, sizeof tools->newHeight, "64");
    snprintf(tools->areaName, sizeof tools->areaName, "area");
}

void editorToolsTakeMap(EditorTools* tools, const EditorDocument* document) {
    tools->player = 0;
    tools->material = tools->material < document->set.materialCount ? tools->material : 0;
    tools->decal = tools->decal < document->set.decalCount ? tools->decal : 0;
    editorToolsFollowMap(tools, document);
}

void editorToolsFollowMap(EditorTools* tools, const EditorDocument* document) {
    const GameMap* map = &document->map;
    snprintf(tools->title, sizeof tools->title, "%s", map->title);
    if (tools->player >= map->playerCount && map->playerCount > 0) {
        tools->player = (uint8_t)(map->playerCount - 1);
    }
    snprintf(tools->playerName, sizeof tools->playerName, "%s", map->players[tools->player].name);
}

void editorToolsSay(EditorTools* tools, const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(tools->status, sizeof tools->status, format, arguments);
    va_end(arguments);
}

/* Lays out the panel from top to bottom, one row after another. */
typedef struct Layout {
    float left;
    float top;
    float width;
} Layout;

static PanelBox takeRow(Layout* layout, float height) {
    PanelBox box = panelBox(layout->left, layout->top, layout->width, height);
    layout->top += height + GAP;
    return box;
}

/* Returns one of several equal boxes side by side in a row. */
static PanelBox cellOfRow(PanelBox row, uint32_t index, uint32_t count) {
    float width = (row.width - GAP * (float)(count - 1)) / (float)count;
    return panelBox(row.left + (width + GAP) * (float)index, row.top, width, row.height);
}

static void addHeading(WidgetContext* widgets, Layout* layout, const char* text) {
    PanelBox box = takeRow(layout, ROW_HEIGHT * 0.8F);
    panelAddFittedText(widgets->list, widgets->fonts, FONT_ROLE_HEADING, text, box, HEADING);
}

static EditorCommand fileCommands(WidgetContext* widgets, Layout* layout) {
    static const char* const labels[] = {"New", "Open", "Save", "Save as"};
    static const EditorCommand commands[] = {EDITOR_COMMAND_NEW, EDITOR_COMMAND_OPEN,
                                             EDITOR_COMMAND_SAVE, EDITOR_COMMAND_SAVE_AS};
    EditorCommand command = EDITOR_COMMAND_NONE;
    PanelBox row = takeRow(layout, ROW_HEIGHT);
    for (uint32_t index = 0; index < 4; index++) {
        if (widgetButton(widgets, WIDGET_NEW + index, cellOfRow(row, index, 4), labels[index],
                         false)) {
            command = commands[index];
        }
    }
    row = takeRow(layout, ROW_HEIGHT);
    if (widgetButton(widgets, WIDGET_UNDO, cellOfRow(row, 0, 2), "Undo", false)) {
        command = EDITOR_COMMAND_UNDO;
    }
    if (widgetButton(widgets, WIDGET_REDO, cellOfRow(row, 1, 2), "Redo", false)) {
        command = EDITOR_COMMAND_REDO;
    }
    return command;
}

static void toolChoice(EditorTools* tools, WidgetContext* widgets, Layout* layout) {
    for (uint32_t first = 0; first < EDITOR_TOOL_COUNT; first += TOOLS_PER_ROW) {
        PanelBox row = takeRow(layout, ROW_HEIGHT);
        for (uint32_t index = 0; index < TOOLS_PER_ROW && first + index < EDITOR_TOOL_COUNT;
             index++) {
            uint32_t tool = first + index;
            if (widgetButton(widgets, WIDGET_FIRST_TOOL + tool,
                             cellOfRow(row, index, TOOLS_PER_ROW), TOOL_NAMES[tool],
                             tools->tool == (EditorTool)tool)) {
                tools->tool = (EditorTool)tool;
            }
        }
    }
}

/* Draws a list of the given rows high and returns the row chosen in it. */
static int32_t chooseFrom(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                          uint32_t listNumber, const char* const* labels, uint32_t count,
                          int32_t selected, uint32_t rows) {
    PanelBox box = takeRow(layout, LIST_ROW_HEIGHT * (float)rows);
    return widgetList(widgets, WIDGET_LIST + listNumber, box, LIST_ROW_HEIGHT, labels, count,
                      selected, &tools->listScrolls[listNumber]);
}

static void slider(WidgetContext* widgets, Layout* layout, uint32_t id, const char* label,
                   float* value, float minimum, float maximum) {
    widgetSlider(widgets, id, takeRow(layout, ROW_HEIGHT), label, value, minimum, maximum);
}

static void materialTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                         EditorDocument* document) {
    const char* labels[MAX_LABELS];
    uint32_t count = document->set.materialCount;
    for (uint32_t index = 0; index < count; index++) {
        labels[index] = document->set.materials[index].name;
    }
    addHeading(widgets, layout, "Material");
    tools->material =
        (uint32_t)chooseFrom(tools, widgets, layout, 0, labels, count, (int32_t)tools->material, 6);
    slider(widgets, layout, WIDGET_RADIUS, "Radius", &tools->radius, 0.5F, 16.0F);
    slider(widgets, layout, WIDGET_STRENGTH, "Strength", &tools->strength, 0.05F, 1.0F);
    if (widgetButton(widgets, WIDGET_FOLLOW, takeRow(layout, ROW_HEIGHT), "Class follows paint",
                     document->classFollowsPaint)) {
        document->classFollowsPaint = !document->classFollowsPaint;
    }
}

static void classTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                      const EditorDocument* document) {
    const char* labels[MAX_LABELS];
    uint32_t count = document->definitions->terrainClassCount;
    for (uint32_t index = 0; index < count; index++) {
        labels[index] = document->definitions->terrainClasses[index].name;
    }
    addHeading(widgets, layout, "Terrain class");
    tools->terrainClass =
        (uint8_t)chooseFrom(tools, widgets, layout, 1, labels, count, tools->terrainClass, 6);
    slider(widgets, layout, WIDGET_RADIUS, "Radius", &tools->radius, 0.5F, 16.0F);
    if (widgetButton(widgets, WIDGET_SHOW_CLASSES, takeRow(layout, ROW_HEIGHT), "Show classes (C)",
                     tools->showClasses)) {
        tools->showClasses = !tools->showClasses;
    }
}

static void resourceTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                         const EditorDocument* document) {
    const char* labels[MAX_LABELS];
    uint32_t count = document->definitions->resourceCount;
    for (uint32_t index = 0; index < count; index++) {
        labels[index] = document->definitions->resources[index].name;
    }
    addHeading(widgets, layout, "Resource");
    tools->resource =
        (uint8_t)chooseFrom(tools, widgets, layout, 2, labels, count, tools->resource, 4);
    slider(widgets, layout, WIDGET_AMOUNT, "Amount", &tools->amount, 50.0F, 2000.0F);
    slider(widgets, layout, WIDGET_RADIUS, "Radius", &tools->radius, 0.5F, 16.0F);
    if (widgetButton(widgets, WIDGET_ERASE, takeRow(layout, ROW_HEIGHT), "Erase resources",
                     tools->erasing)) {
        tools->erasing = !tools->erasing;
    }
}

static void heightTool(EditorTools* tools, WidgetContext* widgets, Layout* layout) {
    addHeading(widgets, layout, "Ground height");
    tools->heightMode =
        (EditorHeightMode)chooseFrom(tools, widgets, layout, 2, HEIGHT_MODE_NAMES,
                                     EDITOR_HEIGHT_MODE_COUNT, (int32_t)tools->heightMode, 4);
    slider(widgets, layout, WIDGET_RADIUS, "Radius", &tools->radius, 0.5F, 16.0F);
    slider(widgets, layout, WIDGET_STRENGTH, "Strength", &tools->strength, 0.05F, 1.0F);
}

static void decalTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                      const EditorDocument* document) {
    const char* labels[TERRAIN_SET_MAX_DECALS];
    uint32_t count = document->set.decalCount;
    for (uint32_t index = 0; index < count; index++) {
        labels[index] = document->set.decals[index].name;
    }
    addHeading(widgets, layout, count > 0 ? "Decal" : "The terrain set has no decals");
    tools->decal =
        (uint32_t)chooseFrom(tools, widgets, layout, 3, labels, count, (int32_t)tools->decal, 5);
    slider(widgets, layout, WIDGET_DECAL_ANGLE, "Angle", &tools->decalDegrees, 0.0F, 359.0F);
    slider(widgets, layout, WIDGET_DECAL_SCALE, "Scale", &tools->decalScale, 0.25F, 4.0F);
    if (widgetButton(widgets, WIDGET_DECAL_ROAD, takeRow(layout, ROW_HEIGHT),
                     "Lay a road by dragging", tools->decalRoad)) {
        tools->decalRoad = !tools->decalRoad;
    }
}

static void propTool(EditorTools* tools, WidgetContext* widgets, Layout* layout) {
    const char* labels[PROP_SET_MAX_PROPS];
    uint32_t count = tools->props != NULL ? tools->props->count : 0;
    for (uint32_t index = 0; index < count; index++) {
        labels[index] = tools->props->props[index].name;
    }
    addHeading(widgets, layout, count > 0 ? "Prop" : "The game has no props");
    tools->prop =
        (uint32_t)chooseFrom(tools, widgets, layout, 3, labels, count, (int32_t)tools->prop, 6);
    slider(widgets, layout, WIDGET_PROP_FACING, "Facing", &tools->propDegrees, 0.0F, 359.0F);
    slider(widgets, layout, WIDGET_PROP_SCALE, "Scale", &tools->propScale, 0.25F, 4.0F);
}

static void unitTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                     const EditorDocument* document) {
    const char* labels[MAX_LABELS];
    const GameMap* map = &document->map;
    for (uint32_t index = 0; index < map->playerCount; index++) {
        labels[index] = map->players[index].name;
    }
    addHeading(widgets, layout, "Player");
    tools->player =
        (uint8_t)chooseFrom(tools, widgets, layout, 0, labels, map->playerCount, tools->player, 4);
    uint32_t count = document->definitions->entityTypeCount;
    count = count < MAX_LABELS ? count : MAX_LABELS;
    for (uint32_t index = 0; index < count; index++) {
        labels[index] = document->definitions->entityTypes[index].name;
    }
    addHeading(widgets, layout, "Unit or building");
    tools->entityType =
        (uint16_t)chooseFrom(tools, widgets, layout, 3, labels, count, tools->entityType, 8);
    slider(widgets, layout, WIDGET_FACING, "Facing", &tools->facingDegrees, 0.0F, 359.0F);
}

static void areaTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                     EditorDocument* document) {
    const char* labels[MAP_MAX_AREAS];
    const GameMap* map = &document->map;
    int32_t selected = -1;
    for (uint32_t index = 0; index < map->areaCount; index++) {
        labels[index] = map->areas[index].name;
        selected = strcmp(map->areas[index].name, tools->areaName) == 0 ? (int32_t)index : selected;
    }
    addHeading(widgets, layout, "Areas");
    int32_t chosen = chooseFrom(tools, widgets, layout, 1, labels, map->areaCount, selected, 6);
    if (chosen != selected && chosen >= 0) {
        snprintf(tools->areaName, sizeof tools->areaName, "%s", map->areas[chosen].name);
    }
    addHeading(widgets, layout, "Name of the area to draw");
    widgetTextField(widgets, WIDGET_AREA_NAME, takeRow(layout, ROW_HEIGHT), tools->areaName,
                    sizeof tools->areaName);
    if (widgetButton(widgets, WIDGET_REMOVE_AREA, takeRow(layout, ROW_HEIGHT), "Remove the area",
                     false) &&
        !editorRemoveArea(document, tools->areaName)) {
        editorToolsSay(tools, "There is no area named %s", tools->areaName);
    }
}

/* Applies a text field's text to the map once the field lets go of the keyboard. */
static bool finishedTyping(const WidgetContext* widgets, uint32_t id, bool wasFocused) {
    return wasFocused && widgets->focused != id;
}

static void playerSettings(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                           EditorDocument* document) {
    const GameMap* map = &document->map;
    const char* labels[MAP_MAX_PLAYERS];
    for (uint32_t index = 0; index < map->playerCount; index++) {
        labels[index] = map->players[index].name;
    }
    addHeading(widgets, layout, "Players");
    uint8_t chosen =
        (uint8_t)chooseFrom(tools, widgets, layout, 2, labels, map->playerCount, tools->player, 4);
    if (chosen != tools->player) {
        tools->player = chosen;
        snprintf(tools->playerName, sizeof tools->playerName, "%s", map->players[chosen].name);
    }
    bool wasFocused = widgets->focused == WIDGET_PLAYER_NAME;
    widgetTextField(widgets, WIDGET_PLAYER_NAME, takeRow(layout, ROW_HEIGHT), tools->playerName,
                    sizeof tools->playerName);
    const MapPlayer* player = &map->players[tools->player];
    if (finishedTyping(widgets, WIDGET_PLAYER_NAME, wasFocused) &&
        strcmp(player->name, tools->playerName) != 0) {
        editorSetPlayer(document, tools->player, tools->playerName, player->red, player->green,
                        player->blue);
    }
    PanelBox row = takeRow(layout, ROW_HEIGHT);
    if (widgetButton(widgets, WIDGET_ADD_PLAYER, cellOfRow(row, 0, 2), "Add player", false)) {
        const uint8_t* colour = ADDED_COLOURS[map->playerCount % 6];
        char name[MAP_NAME_CAPACITY];
        snprintf(name, sizeof name, "Player %u", map->playerCount + 1);
        if (!editorAddPlayer(document, name, colour[0], colour[1], colour[2])) {
            editorToolsSay(tools, "A map has at most %d players", MAP_MAX_PLAYERS);
        }
    }
    if (widgetButton(widgets, WIDGET_REMOVE_PLAYER, cellOfRow(row, 1, 2), "Remove last", false) &&
        editorRemoveLastPlayer(document) && tools->player >= map->playerCount) {
        tools->player = (uint8_t)(map->playerCount - 1);
        snprintf(tools->playerName, sizeof tools->playerName, "%s",
                 map->players[tools->player].name);
    }
}

static void mapTool(EditorTools* tools, WidgetContext* widgets, Layout* layout,
                    EditorDocument* document) {
    addHeading(widgets, layout, "Title");
    bool wasFocused = widgets->focused == WIDGET_TITLE;
    widgetTextField(widgets, WIDGET_TITLE, takeRow(layout, ROW_HEIGHT), tools->title,
                    sizeof tools->title);
    if (finishedTyping(widgets, WIDGET_TITLE, wasFocused) &&
        strcmp(document->map.title, tools->title) != 0) {
        editorSetTitle(document, tools->title);
    }
    playerSettings(tools, widgets, layout, document);
    addHeading(widgets, layout, "Size of a new map, in cells");
    PanelBox row = takeRow(layout, ROW_HEIGHT);
    widgetTextField(widgets, WIDGET_NEW_WIDTH, cellOfRow(row, 0, 2), tools->newWidth,
                    sizeof tools->newWidth);
    widgetTextField(widgets, WIDGET_NEW_HEIGHT, cellOfRow(row, 1, 2), tools->newHeight,
                    sizeof tools->newHeight);
}

static void statusLine(EditorTools* tools, WidgetContext* widgets, const EditorDocument* document,
                       const char* fileName, Layout* layout, float windowHeight) {
    char line[EDITOR_TOOLS_STATUS_CAPACITY];
    snprintf(line, sizeof line, "%s%s  history %.1f MB", fileName, document->modified ? " *" : "",
             (double)editorHistoryBytes(document) / (1024.0 * 1024.0));
    PanelBox fileBox =
        panelBox(layout->left, windowHeight - 2.0F * ROW_HEIGHT, layout->width, ROW_HEIGHT);
    panelAddFittedText(widgets->list, widgets->fonts, FONT_ROLE_TEXT, line, fileBox, HEADING);
    PanelBox statusBox =
        panelBox(layout->left, windowHeight - ROW_HEIGHT, layout->width, ROW_HEIGHT);
    panelAddFittedText(widgets->list, widgets->fonts, FONT_ROLE_TEXT, tools->status, statusBox,
                       HEADING);
}

EditorCommand editorToolsUpdate(EditorTools* tools, WidgetContext* widgets,
                                EditorDocument* document, const char* fileName, float windowWidth,
                                float windowHeight) {
    float left = windowWidth - EDITOR_TOOLS_WIDTH;
    panelAddBox(widgets->list, panelBox(left, 0, EDITOR_TOOLS_WIDTH, windowHeight), PANEL_BACK);
    /* The panel takes the mouse wherever it lies, so the map behind it is never painted. */
    const PlatformInput* input = widgets->input;
    widgets->mouseUsed |= input->mouseInWindow && input->mouseX >= left;
    Layout layout = {left + MARGIN, MARGIN, EDITOR_TOOLS_WIDTH - 2.0F * MARGIN};
    EditorCommand command = fileCommands(widgets, &layout);
    layout.top += GAP;
    toolChoice(tools, widgets, &layout);
    layout.top += GAP;
    switch (tools->tool) {
    case EDITOR_TOOL_MATERIAL:
        materialTool(tools, widgets, &layout, document);
        break;
    case EDITOR_TOOL_CLASS:
        classTool(tools, widgets, &layout, document);
        break;
    case EDITOR_TOOL_RESOURCE:
        resourceTool(tools, widgets, &layout, document);
        break;
    case EDITOR_TOOL_HEIGHT:
        heightTool(tools, widgets, &layout);
        break;
    case EDITOR_TOOL_DECAL:
        decalTool(tools, widgets, &layout, document);
        break;
    case EDITOR_TOOL_PROP:
        propTool(tools, widgets, &layout);
        break;
    case EDITOR_TOOL_UNIT:
        unitTool(tools, widgets, &layout, document);
        break;
    case EDITOR_TOOL_AREA:
        areaTool(tools, widgets, &layout, document);
        break;
    case EDITOR_TOOL_MAP:
    case EDITOR_TOOL_COUNT:
        mapTool(tools, widgets, &layout, document);
        break;
    }
    statusLine(tools, widgets, document, fileName, &layout, windowHeight);
    return command;
}

#pragma once

#include "engine/terrain/propSet.h"
#include "engine/ui/widgets.h"
#include "strategy/editor/editorDocument.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The tool panel of phantomEdit, along the right edge of the window. It
 * holds the commands for the file and the history, the choice of tool and
 * each tool's settings, and a status line. It changes the map only where
 * a setting is the map's own, such as the title and the players; brushes,
 * placing and areas are applied by the program where the mouse meets the
 * map, with the settings kept here.
 */

enum {
    EDITOR_TOOLS_WIDTH = 300,
    EDITOR_TOOLS_STATUS_CAPACITY = 160,
};

typedef enum EditorTool {
    /* Paints a material of the terrain set, and the class it stands for. */
    EDITOR_TOOL_MATERIAL,
    /* Paints terrain classes alone, without changing how the ground looks. */
    EDITOR_TOOL_CLASS,
    EDITOR_TOOL_RESOURCE,
    /* Raises, lowers, smooths or flattens the ground. */
    EDITOR_TOOL_HEIGHT,
    /*
     * Lays a decal with a left click, or a road along a smooth curve while
     * the mouse is dragged, and removes the latest near road or decal with
     * a right click.
     */
    EDITOR_TOOL_DECAL,
    /* Places a prop with a left click, and removes the nearest with a right click. */
    EDITOR_TOOL_PROP,
    /* Places a unit or building with a left click, and removes the nearest with a right click. */
    EDITOR_TOOL_UNIT,
    /* Draws the rectangle of the named area by dragging. */
    EDITOR_TOOL_AREA,
    /* The map's title, its players and the size of a new map. */
    EDITOR_TOOL_MAP,
    EDITOR_TOOL_COUNT,
} EditorTool;

/* What the program must do after the panel's frame. */
typedef enum EditorCommand {
    EDITOR_COMMAND_NONE,
    EDITOR_COMMAND_NEW,
    EDITOR_COMMAND_OPEN,
    EDITOR_COMMAND_SAVE,
    EDITOR_COMMAND_SAVE_AS,
    EDITOR_COMMAND_UNDO,
    EDITOR_COMMAND_REDO,
} EditorCommand;

typedef enum EditorHeightMode {
    EDITOR_HEIGHT_RAISE,
    EDITOR_HEIGHT_LOWER,
    EDITOR_HEIGHT_SMOOTH,
    /* Brings the ground to the height where the stroke began. */
    EDITOR_HEIGHT_FLATTEN,
    EDITOR_HEIGHT_MODE_COUNT,
} EditorHeightMode;

typedef struct EditorTools {
    EditorTool tool;
    uint32_t material;
    uint8_t terrainClass;
    uint8_t resource;
    float radius;
    float strength;
    float amount;
    bool erasing;
    EditorHeightMode heightMode;
    uint32_t decal;
    float decalDegrees;
    float decalScale;
    /* Dragging lays a road of the decal along a smooth curve through the way of the mouse. */
    bool decalRoad;
    /* The game's props, which the program loads; the panel only lists them. */
    const PropSet* props;
    uint32_t prop;
    float propDegrees;
    float propScale;
    uint8_t player;
    uint16_t entityType;
    float facingDegrees;
    /* The terrain classes are tinted over the ground while this is true. */
    bool showClasses;
    char areaName[MAP_NAME_CAPACITY];
    /* The size of the next new map, as the user types it. */
    char newWidth[8];
    char newHeight[8];
    /* The title and the chosen player's name while they are being typed. */
    char title[MAP_NAME_CAPACITY];
    char playerName[MAP_NAME_CAPACITY];
    uint32_t listScrolls[4];
    char status[EDITOR_TOOLS_STATUS_CAPACITY];
} EditorTools;

/* Sets the tools to their first settings. */
void editorToolsCreate(EditorTools* tools);

/*
 * Takes the title and names of a map that was just opened into the panel's
 * fields, with the first player chosen, and keeps the chosen material and
 * decal only when the map's terrain set has them.
 */
void editorToolsTakeMap(EditorTools* tools, const EditorDocument* document);

/*
 * Takes the title and the chosen player's name back from the map after an
 * undo or a redo changed them, and chooses the last player when the chosen
 * one is gone. Otherwise the fields would keep the old texts and write
 * them back into the map, as a new step, when they lose the keyboard.
 */
void editorToolsFollowMap(EditorTools* tools, const EditorDocument* document);

/* Writes the status line, as printf does. */
void editorToolsSay(EditorTools* tools, const char* format, ...);

/*
 * Draws the panel at the right edge of a window of the given size and
 * answers its widgets. The file name is shown in the status line, with a
 * mark when the map has unsaved changes.
 */
EditorCommand editorToolsUpdate(EditorTools* tools, WidgetContext* widgets,
                                EditorDocument* document, const char* fileName, float windowWidth,
                                float windowHeight);

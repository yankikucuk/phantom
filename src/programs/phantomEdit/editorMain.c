/*
 * The entry point of phantomEdit, the map editor. It opens a map of a game,
 * from its .phx package or its folder, or starts a new one, and shows it
 * through the game's own renderer in the game's view, with the tool panel
 * at the right. The left button paints, places or draws with the chosen
 * tool, the arrows and the middle button move the view, the wheel zooms
 * toward the mouse, Shift with the wheel sizes the brush, C shows the
 * terrain classes over the ground, and the shortcut key (Command on macOS, Control elsewhere)
 * with Z, Shift Z or Y, S, O and N undoes, redoes, saves, opens and starts
 * a new map. Closing the window or starting anew with unsaved changes asks
 * for a second try first.
 *
 * Run with --convert, it writes the folder of a map into a .phx package
 * without opening a window, as the test game's packages are made:
 *
 *   phantomEdit [--game <folder>] [--mod <folder>] [--terrain <set>] [<map name> | <path.phx>]
 *   phantomEdit [--game <folder>] [--mod <folder>] --convert <map name> <path.phx>
 *
 * The game folder defaults to the current folder. A new map needs the
 * terrain set that --terrain names, unless a map is open, whose set it keeps.
 * With --mod the editor works in a mod's folder: the mod's definitions,
 * terrain sets, textures and props join the game's, and its maps are
 * opened, converted and saved in the mod's maps folder.
 */

#include "engine/platform/fileDialog.h"
#include "engine/platform/platform.h"
#include "engine/render/camera.h"
#include "engine/terrain/terrainSet.h"
#include "engine/ui/widgets.h"
#include "phantom/game.h"
#include "programs/phantomEdit/editorScene.h"
#include "programs/phantomEdit/editorTools.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapPackage.h"
#include "strategy/data/mods.h"
#include "strategy/editor/editorDocument.h"
#include "strategy/render/renderer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PATH_CAPACITY = 1024,
    ERROR_CAPACITY = 512,
};

/* The view moves this many screen pixels a second while an arrow is held. */
static const float SCROLL_SPEED = 700.0F;
/* A brush is applied again once the mouse has moved this share of its radius. */
static const float BRUSH_SPACING = 0.25F;
/* A height brush held still is applied again this often, twenty times a second. */
static const uint64_t HEIGHT_DAB_NANOSECONDS = 50000000;
static const float REMOVE_REACH = 1.5F;
static const float MINIMUM_RADIUS = 0.5F;
static const float MAXIMUM_RADIUS = 16.0F;
/* One notch of the wheel zooms by this factor, between a quarter and twice the game's scale. */
static const float ZOOM_STEP = 1.15F;
static const float SMALLEST_ZOOM = 0.25F;
static const float LARGEST_ZOOM = 2.0F;

static const Color AREA_COLOUR = {120, 200, 255, 230};
static const Color CHOSEN_AREA_COLOUR = {250, 228, 120, 255};
static const Color BRUSH_COLOUR = {255, 255, 255, 200};
static const Color AREA_LABEL = {200, 230, 255, 255};

typedef struct Options {
    const char* gameFolder;
    /*
     * The folder of a mod to work in, or NULL: its definitions, terrain
     * sets, textures and props join the game's, and its maps are opened,
     * converted and saved in its maps folder.
     */
    const char* mod;
    /* The folders that assets are found in, and the mods they come from. */
    ContentFolders content;
    const ModSet* mods;
    /* The terrain set of a new map, or NULL when the command line names none. */
    const char* terrainSet;
    /* A map name of the game, or the path of a package when it ends in .phx. */
    const char* map;
    bool converting;
    const char* convertName;
    const char* convertPath;
} Options;

/* The file dialog the editor waits on, if any. */
typedef enum PendingDialog {
    PENDING_NONE,
    PENDING_OPEN,
    PENDING_SAVE,
} PendingDialog;

typedef struct Editor {
    const Options* options;
    GameDefinitions* definitions;
    Platform* platform;
    Renderer* renderer;
    Camera camera;
    EditorDocument document;
    bool documentOpen;
    /* The package the map was opened from or saved to, empty for a map not saved yet. */
    char path[PATH_CAPACITY];
    /* The mission's script of the map, which saving keeps; NULL for a map without one. */
    char* missionText;
    EditorTools tools;
    /* The game's props, which the Props tool offers. */
    PropSet props;
    WidgetContext widgets;
    PanelList* panel;
    WorldSnapshot* snapshot;
    PlatformInput input;
    PendingDialog dialog;
    /* A command that would drop unsaved changes runs on its second try. */
    bool discardArmed;
    bool stroking;
    /* Flattening brings the ground to the height where the stroke began. */
    float flattenHeight;
    uint64_t lastDab;
    /* A road is being dragged; its curve is finished when the stroke ends. */
    bool layingRoad;
    float lastDabX;
    float lastDabY;
    bool drawingArea;
    int32_t areaStartX;
    int32_t areaStartY;
    float lastMouseX;
    float lastMouseY;
    uint64_t lastFrame;
} Editor;

static bool endsWith(const char* text, const char* ending) {
    size_t length = strlen(text);
    size_t endingLength = strlen(ending);
    return length >= endingLength && strcmp(text + length - endingLength, ending) == 0;
}

static void printUsage(void) {
    fprintf(stderr,
            "usage: phantomEdit [--game <folder>] [--mod <folder>] [--terrain <set>]\n"
            "                   [<map> | <file.phx>]\n"
            "       phantomEdit [--game <folder>] [--mod <folder>] --convert <map> <file.phx>\n");
}

static bool readOptions(int argumentCount, char** arguments, Options* options) {
    *options = (Options){.gameFolder = "."};
    for (int index = 1; index < argumentCount; index++) {
        const char* argument = arguments[index];
        bool hasValue = index + 1 < argumentCount;
        if (strcmp(argument, "--game") == 0 && hasValue) {
            options->gameFolder = arguments[++index];
        } else if (strcmp(argument, "--mod") == 0 && hasValue) {
            options->mod = arguments[++index];
        } else if (strcmp(argument, "--terrain") == 0 && hasValue) {
            options->terrainSet = arguments[++index];
        } else if (strcmp(argument, "--convert") == 0 && index + 2 < argumentCount) {
            options->converting = true;
            options->convertName = arguments[++index];
            options->convertPath = arguments[++index];
        } else if (argument[0] != '-' && options->map == NULL) {
            options->map = argument;
        } else {
            printUsage();
            return false;
        }
    }
    return true;
}

/* Returns the folder that maps are opened from and saved to: the mod's, or else the game's. */
static const char* workFolder(const Options* options) {
    return options->mod != NULL ? options->mod : options->gameFolder;
}

/*
 * Loads the mod to work in, if one is given, with every part open, since
 * the editor makes mods rather than playing a game, and lists the content
 * folders of the game and the mod.
 */
static bool loadMod(Options* options) {
    static ModSet mods;
    char error[ERROR_CAPACITY];
    const char* paths[] = {options->mod};
    uint32_t allParts = PHANTOM_MOD_DEFINITIONS | PHANTOM_MOD_MAPS | PHANTOM_MOD_MISSIONS |
                        PHANTOM_MOD_OPPONENTS | PHANTOM_MOD_BEHAVIOURS;
    if (options->mod != NULL &&
        !modsLoad(&mods, paths, 1, options->mod, allParts, error, sizeof error)) {
        fprintf(stderr, "phantomEdit: %s\n", error);
        return false;
    }
    options->mods = options->mod != NULL ? &mods : NULL;
    options->content = modsContent(options->mods, options->gameFolder);
    return true;
}

static GameDefinitions* loadDefinitions(const Options* options) {
    GameDefinitions* definitions = malloc(sizeof *definitions);
    char error[ERROR_CAPACITY];
    if (definitions == NULL || !definitionsLoadForGame(options->gameFolder, NULL, options->mods,
                                                       definitions, error, sizeof error)) {
        fprintf(stderr, "phantomEdit: %s\n", definitions == NULL ? "out of memory" : error);
        free(definitions);
        return NULL;
    }
    return definitions;
}

/* Writes the folder of a map into a package, with its mission's script when it has one. */
static int convertMap(const Options* options, const GameDefinitions* definitions) {
    char folder[PATH_CAPACITY];
    snprintf(folder, sizeof folder, "%s/maps/%s", workFolder(options), options->convertName);
    GameMap map;
    char error[ERROR_CAPACITY];
    if (!mapLoadFolder(folder, definitions, &map, error, sizeof error)) {
        fprintf(stderr, "phantomEdit: %s\n", error);
        return EXIT_FAILURE;
    }
    char* mission = mapReadFolderFile(folder, "mission.lua");
    bool written =
        mapPackageWrite(options->convertPath, &map, definitions, mission, error, sizeof error);
    free(mission);
    mapRelease(&map);
    if (!written) {
        fprintf(stderr, "phantomEdit: %s\n", error);
        return EXIT_FAILURE;
    }
    printf("phantomEdit: wrote %s\n", options->convertPath);
    return EXIT_SUCCESS;
}

/* Returns the name shown for the map: its package's file name, or that it is not saved yet. */
static const char* fileNameOf(const Editor* editor) {
    if (editor->path[0] == '\0') {
        return "not saved yet";
    }
    const char* name = editor->path;
    for (const char* cursor = editor->path; *cursor != '\0'; cursor++) {
        name = *cursor == '/' || *cursor == '\\' ? cursor + 1 : name;
    }
    return name;
}

/*
 * Puts a document on the screen in place of the current one: a renderer
 * and a camera for its map. The old document is closed only when the new
 * renderer is ready, so a failure keeps the old map open.
 */
static bool showDocument(Editor* editor, EditorDocument* document, const char* path,
                         char* missionText) {
    ViewDefinition view = editor->definitions->view;
    Renderer* renderer = rendererCreate(editor->platform, editor->definitions, &view,
                                        &document->map, &document->set, &editor->options->content);
    if (renderer == NULL) {
        editorClose(document);
        free(missionText);
        return false;
    }
    if (editor->renderer != NULL) {
        rendererDestroy(editor->renderer);
    }
    if (editor->documentOpen) {
        editorClose(&editor->document);
    }
    free(editor->missionText);
    editor->renderer = renderer;
    editor->document = *document;
    editor->documentOpen = true;
    editor->missionText = missionText;
    snprintf(editor->path, sizeof editor->path, "%s", path != NULL ? path : "");
    cameraCreate(&editor->camera, &view, (float)document->map.width, (float)document->map.height);
    /* The renderer drew the whole map already, so the change of opening is taken. */
    EditorRegion region;
    (void)editorTakeTerrainChange(&editor->document, &region);
    editorToolsTakeMap(&editor->tools, &editor->document);
    editor->stroking = false;
    editor->layingRoad = false;
    editor->drawingArea = false;
    return true;
}

/* Loads a map, from a package path or a map name of the game, into a document. */
static bool loadDocument(Editor* editor, const char* source, EditorDocument* document,
                         char** missionText, char* error, size_t errorCapacity) {
    GameMap map;
    bool isPackage = endsWith(source, ".phx");
    bool loaded = isPackage
                      ? mapPackageLoad(source, editor->definitions, &map, error, errorCapacity)
                      : mapLoad(editor->options->gameFolder, source, editor->definitions, &map,
                                error, errorCapacity);
    if (!loaded) {
        return false;
    }
    TerrainSet set;
    if (!definitionsLoadTerrainSet(&editor->options->content, map.terrainSet, editor->definitions,
                                   &set, error, errorCapacity)) {
        mapRelease(&map);
        return false;
    }
    if (!editorAdopt(document, editor->definitions, &set, &map, error, errorCapacity)) {
        return false;
    }
    *missionText =
        isPackage
            ? mapPackageReadFile(source, "mission.lua")
            : mapReadFile(modsMapSource(editor->options->mods, editor->options->gameFolder, source),
                          source, "mission.lua");
    return true;
}

static void openMap(Editor* editor, const char* source) {
    EditorDocument document;
    char* missionText = NULL;
    char error[ERROR_CAPACITY];
    if (!loadDocument(editor, source, &document, &missionText, error, sizeof error)) {
        editorToolsSay(&editor->tools, "%s", error);
        return;
    }
    char path[PATH_CAPACITY] = "";
    if (endsWith(source, ".phx")) {
        snprintf(path, sizeof path, "%s", source);
    }
    if (showDocument(editor, &document, path, missionText)) {
        editorToolsSay(&editor->tools, "Opened %s", source);
    } else {
        editorToolsSay(&editor->tools, "The map could not be shown");
    }
}

/* Reads a size typed into the panel, or returns zero when it is not a whole number. */
static uint32_t typedSize(const char* text) {
    char* end = NULL;
    unsigned long value = strtoul(text, &end, 10);
    return end != text && *end == '\0' && value <= MAP_MAX_EDGE ? (uint32_t)value : 0;
}

/* Starts a new map of the panel's size, with the terrain set of the open map or the options'. */
static void newMap(Editor* editor) {
    TerrainSet set;
    char error[ERROR_CAPACITY];
    if (editor->documentOpen) {
        set = editor->document.set;
    } else if (editor->options->terrainSet == NULL) {
        editorToolsSay(&editor->tools, "start the editor with --terrain <set> to make a new map");
        return;
    } else if (!definitionsLoadTerrainSet(&editor->options->content, editor->options->terrainSet,
                                          editor->definitions, &set, error, sizeof error)) {
        editorToolsSay(&editor->tools, "%s", error);
        return;
    }
    EditorDocument document;
    uint32_t width = typedSize(editor->tools.newWidth);
    uint32_t height = typedSize(editor->tools.newHeight);
    if (!editorCreate(&document, editor->definitions, &set, width, height, error, sizeof error)) {
        editorToolsSay(&editor->tools, "%s", error);
        return;
    }
    if (showDocument(editor, &document, NULL, NULL)) {
        editorToolsSay(&editor->tools, "A new map of %u by %u cells", width, height);
    }
}

static void saveMap(Editor* editor, const char* path) {
    char chosen[PATH_CAPACITY];
    snprintf(chosen, sizeof chosen, "%s%s", path, endsWith(path, ".phx") ? "" : ".phx");
    char error[ERROR_CAPACITY];
    if (!editorSave(&editor->document, chosen, editor->missionText, error, sizeof error)) {
        editorToolsSay(&editor->tools, "%s", error);
        return;
    }
    snprintf(editor->path, sizeof editor->path, "%s", chosen);
    editorToolsSay(&editor->tools, "Saved %s", fileNameOf(editor));
}

static void askForFile(Editor* editor, PendingDialog dialog) {
    char start[PATH_CAPACITY];
    snprintf(start, sizeof start, "%s/maps/", workFolder(editor->options));
    if (dialog == PENDING_SAVE && editor->path[0] != '\0') {
        snprintf(start, sizeof start, "%s", editor->path);
    }
    PlatformDialogKind kind = dialog == PENDING_OPEN ? PLATFORM_DIALOG_OPEN : PLATFORM_DIALOG_SAVE;
    if (platformAskForFile(editor->platform, kind, "Phantom maps", "phx", start)) {
        editor->dialog = dialog;
    }
}

/* Takes the answer of an open file dialog, once the user has given one. */
static void takeDialogAnswer(Editor* editor) {
    if (editor->dialog == PENDING_NONE) {
        return;
    }
    char path[PATH_CAPACITY];
    PlatformDialogAnswer answer = platformTakeFileAnswer(editor->platform, path, sizeof path);
    if (answer == PLATFORM_DIALOG_WAITING) {
        return;
    }
    if (answer == PLATFORM_DIALOG_CHOSEN) {
        if (editor->dialog == PENDING_OPEN) {
            openMap(editor, path);
        } else {
            saveMap(editor, path);
        }
    }
    editor->dialog = PENDING_NONE;
}

/*
 * Tells whether a command that drops the open map may run: at once when
 * nothing is unsaved, and otherwise on the second try in a row.
 */
static bool mayDiscard(Editor* editor) {
    if (!editor->document.modified || editor->discardArmed) {
        editor->discardArmed = false;
        return true;
    }
    editor->discardArmed = true;
    editorToolsSay(&editor->tools, "The map has unsaved changes; try again to drop them");
    return false;
}

/*
 * Ends the stroke of the brush or the road being laid, if one is open, as
 * one step of the history. An undo or a redo while the button is held ends
 * it first; the history would otherwise record no more of the stroke, and
 * the road being laid would go on from the end of an earlier one.
 */
static void endStroke(Editor* editor) {
    if (!editor->stroking) {
        return;
    }
    if (editor->layingRoad) {
        editorFinishRoad(&editor->document);
        editor->layingRoad = false;
    }
    editorEndStroke(&editor->document);
    editor->stroking = false;
}

static void runCommand(Editor* editor, EditorCommand command) {
    if (editor->dialog != PENDING_NONE || command == EDITOR_COMMAND_NONE) {
        return;
    }
    switch (command) {
    case EDITOR_COMMAND_NEW:
        if (mayDiscard(editor)) {
            newMap(editor);
        }
        break;
    case EDITOR_COMMAND_OPEN:
        if (mayDiscard(editor)) {
            askForFile(editor, PENDING_OPEN);
        }
        break;
    case EDITOR_COMMAND_SAVE:
        if (editor->path[0] != '\0') {
            saveMap(editor, editor->path);
            break;
        }
        askForFile(editor, PENDING_SAVE);
        break;
    case EDITOR_COMMAND_SAVE_AS:
        askForFile(editor, PENDING_SAVE);
        break;
    case EDITOR_COMMAND_UNDO:
        endStroke(editor);
        editorToolsSay(&editor->tools,
                       editorUndo(&editor->document) ? "Undone" : "Nothing to undo");
        editorToolsFollowMap(&editor->tools, &editor->document);
        break;
    case EDITOR_COMMAND_REDO:
        endStroke(editor);
        editorToolsSay(&editor->tools,
                       editorRedo(&editor->document) ? "Redone" : "Nothing to redo");
        editorToolsFollowMap(&editor->tools, &editor->document);
        break;
    case EDITOR_COMMAND_NONE:
        break;
    }
}

/* Turns the shortcut keys into commands, unless a text field has the keyboard. */
static EditorCommand shortcutCommand(const Editor* editor) {
    const PlatformInput* input = &editor->input;
    if (editor->widgets.keyboardUsed || !input->keys[PLATFORM_KEY_SHORTCUT]) {
        return EDITOR_COMMAND_NONE;
    }
    const bool* pressed = input->keysPressed;
    bool shift = input->keys[PLATFORM_KEY_SHIFT];
    if (pressed[PLATFORM_KEY_Z]) {
        return shift ? EDITOR_COMMAND_REDO : EDITOR_COMMAND_UNDO;
    }
    if (pressed[PLATFORM_KEY_Y]) {
        return EDITOR_COMMAND_REDO;
    }
    if (pressed[PLATFORM_KEY_S]) {
        return shift ? EDITOR_COMMAND_SAVE_AS : EDITOR_COMMAND_SAVE;
    }
    if (pressed[PLATFORM_KEY_O]) {
        return EDITOR_COMMAND_OPEN;
    }
    return pressed[PLATFORM_KEY_N] ? EDITOR_COMMAND_NEW : EDITOR_COMMAND_NONE;
}

static bool isBrush(EditorTool tool) {
    return tool == EDITOR_TOOL_MATERIAL || tool == EDITOR_TOOL_CLASS ||
           tool == EDITOR_TOOL_RESOURCE || tool == EDITOR_TOOL_HEIGHT;
}

/* Applies the height brush; one dab at full strength raises or lowers the middle this much. */
static void applyHeightBrush(Editor* editor, float x, float y) {
    const float heightStep = 0.5F;
    const EditorTools* tools = &editor->tools;
    EditorDocument* document = &editor->document;
    switch (tools->heightMode) {
    case EDITOR_HEIGHT_RAISE:
    case EDITOR_HEIGHT_LOWER: {
        float sign = tools->heightMode == EDITOR_HEIGHT_RAISE ? 1.0F : -1.0F;
        editorRaiseHeights(document, x, y, tools->radius, sign * heightStep * tools->strength);
        break;
    }
    case EDITOR_HEIGHT_SMOOTH:
        editorSmoothHeights(document, x, y, tools->radius, tools->strength);
        break;
    case EDITOR_HEIGHT_FLATTEN:
    case EDITOR_HEIGHT_MODE_COUNT:
        editorFlattenHeights(document, x, y, tools->radius, editor->flattenHeight, tools->strength);
        break;
    }
}

static void applyBrush(Editor* editor, float x, float y) {
    const EditorTools* tools = &editor->tools;
    EditorDocument* document = &editor->document;
    switch (tools->tool) {
    case EDITOR_TOOL_MATERIAL:
        editorPaintMaterial(document, tools->material, x, y, tools->radius, tools->strength);
        break;
    case EDITOR_TOOL_CLASS:
        editorPaintClass(document, tools->terrainClass, x, y, tools->radius);
        break;
    case EDITOR_TOOL_HEIGHT:
        applyHeightBrush(editor, x, y);
        break;
    case EDITOR_TOOL_RESOURCE:
        editorPaintResource(document, tools->resource,
                            tools->erasing ? 0 : (uint16_t)lroundf(tools->amount), x, y,
                            tools->radius);
        break;
    default:
        break;
    }
    editor->lastDabX = x;
    editor->lastDabY = y;
    editor->lastDab = editor->lastFrame;
}

/* Paints while the left button is held, one dab each time the mouse has moved far enough. */
static void useBrush(Editor* editor, bool overMap, float x, float y) {
    const PlatformInput* input = &editor->input;
    if (overMap && input->leftPressed) {
        editorBeginStroke(&editor->document);
        editor->stroking = true;
        editor->flattenHeight = editorHeightAt(&editor->document, x, y);
        applyBrush(editor, x, y);
        return;
    }
    if (!overMap || !editor->stroking || !input->leftDown) {
        return;
    }
    /* The ground keeps rising or sinking while the button is held still, the paints do not. */
    bool moved =
        hypotf(x - editor->lastDabX, y - editor->lastDabY) >= editor->tools.radius * BRUSH_SPACING;
    bool heldLongEnough = editor->tools.tool == EDITOR_TOOL_HEIGHT &&
                          editor->lastFrame - editor->lastDab >= HEIGHT_DAB_NANOSECONDS;
    if (moved || heldLongEnough) {
        applyBrush(editor, x, y);
    }
}

/* Returns a fraction of a whole turn as the steps of an angle. */
static uint16_t angleOfDegrees(float degrees) {
    return (uint16_t)((uint32_t)lroundf(degrees / 360.0F * 65536.0F) & 0xFFFFU);
}

/* Lays one decal of the chosen kind, saying so when it cannot be laid. */
static void layDecal(Editor* editor, float x, float y, uint16_t angle) {
    const EditorTools* tools = &editor->tools;
    const char* kind = editor->document.set.decals[tools->decal].name;
    if (!editorPlaceDecal(&editor->document, kind, x, y, angle, tools->decalScale)) {
        editorToolsSay(&editor->tools, "The decal cannot be laid there");
    }
}

/*
 * Lays a road along the way of the dragged mouse: the road's end follows
 * the mouse, and every time it is a decal's length from the point before
 * it, it stays as a point of the road, so the road's curve runs smoothly
 * through points about a decal's length apart.
 */
static void layRoad(Editor* editor, float x, float y) {
    const TerrainDecal* kind = &editor->document.set.decals[editor->tools.decal];
    float spacing = (float)kind->length / (float)FIXED_ONE * editor->tools.decalScale;
    (void)editorExtendRoad(&editor->document, x, y, spacing);
}

/* Starts a road where the mouse was pressed, as one stroke that undoes at once. */
static void beginRoad(Editor* editor, float x, float y) {
    const char* kind = editor->document.set.decals[editor->tools.decal].name;
    editorBeginStroke(&editor->document);
    editor->stroking = true;
    editor->layingRoad = editorBeginRoad(&editor->document, kind, x, y, editor->tools.decalScale);
    if (!editor->layingRoad) {
        editorToolsSay(&editor->tools, "The road cannot be laid there");
    }
}

static void useDecalTool(Editor* editor, bool overMap, float x, float y) {
    const PlatformInput* input = &editor->input;
    if (editor->document.set.decalCount == 0) {
        return;
    }
    float reach = REMOVE_REACH * editor->tools.decalScale;
    if (overMap && input->rightPressed && !editorRemoveRoadNear(&editor->document, x, y, reach) &&
        !editorRemoveDecalNear(&editor->document, x, y, reach)) {
        editorToolsSay(&editor->tools, "There is no decal or road to remove there");
    }
    if (!editor->tools.decalRoad) {
        if (overMap && input->leftPressed) {
            layDecal(editor, x, y, angleOfDegrees(editor->tools.decalDegrees));
        }
        return;
    }
    if (overMap && input->leftPressed) {
        beginRoad(editor, x, y);
    } else if (overMap && editor->layingRoad && input->leftDown) {
        layRoad(editor, x, y);
    }
}

static void usePropTool(Editor* editor, float x, float y) {
    const EditorTools* tools = &editor->tools;
    if (editor->props.count == 0) {
        return;
    }
    const PropDefinition* prop = &editor->props.props[tools->prop];
    if (editor->input.leftPressed &&
        !editorPlaceProp(&editor->document, prop->name, x, y, angleOfDegrees(tools->propDegrees),
                         tools->propScale)) {
        editorToolsSay(&editor->tools, "The prop cannot be placed there");
    }
    float reach = (float)prop->radius / (float)FIXED_ONE * tools->propScale + 0.5F;
    if (editor->input.rightPressed && !editorRemovePropNear(&editor->document, x, y, reach)) {
        editorToolsSay(&editor->tools, "There is no prop to remove there");
    }
}

static void useUnitTool(Editor* editor, float x, float y) {
    const EditorTools* tools = &editor->tools;
    if (editor->input.leftPressed) {
        uint16_t facing = (uint16_t)lroundf(tools->facingDegrees / 360.0F * 65536.0F);
        if (!editorPlaceUnit(&editor->document, tools->player, tools->entityType, x, y, facing)) {
            editorToolsSay(&editor->tools, "It does not fit there");
        }
    }
    if (editor->input.rightPressed &&
        !editorRemoveUnitNear(&editor->document, x, y, REMOVE_REACH)) {
        editorToolsSay(&editor->tools, "There is nothing to remove there");
    }
}

/* Returns the cell under a place, kept inside the map. */
static int32_t cellOf(float place, uint32_t edge) {
    int32_t cell = (int32_t)floorf(place);
    return cell < 0 ? 0 : (cell >= (int32_t)edge ? (int32_t)edge - 1 : cell);
}

/* The area being drawn runs from the cell where the drag began to the cell under the mouse. */
static RenderGroundFrame areaBeingDrawn(const Editor* editor, float x, float y) {
    const GameMap* map = &editor->document.map;
    int32_t endX = cellOf(x, map->width);
    int32_t endY = cellOf(y, map->height);
    int32_t left = endX < editor->areaStartX ? endX : editor->areaStartX;
    int32_t bottom = endY < editor->areaStartY ? endY : editor->areaStartY;
    int32_t right = endX > editor->areaStartX ? endX : editor->areaStartX;
    int32_t top = endY > editor->areaStartY ? endY : editor->areaStartY;
    return (RenderGroundFrame){
        (float)left, (float)bottom,     (float)(right - left + 1), (float)(top - bottom + 1),
        false,       CHOSEN_AREA_COLOUR};
}

static void useAreaTool(Editor* editor, bool overMap, float x, float y) {
    const GameMap* map = &editor->document.map;
    if (overMap && editor->input.leftPressed) {
        editor->drawingArea = true;
        editor->areaStartX = cellOf(x, map->width);
        editor->areaStartY = cellOf(y, map->height);
    }
    if (editor->drawingArea && editor->input.leftReleased) {
        RenderGroundFrame frame = areaBeingDrawn(editor, x, y);
        editor->drawingArea = false;
        if (!editorSetArea(&editor->document, editor->tools.areaName, (int32_t)frame.x,
                           (int32_t)frame.y, (int32_t)frame.width, (int32_t)frame.height)) {
            editorToolsSay(&editor->tools, "The area needs a name, and a map holds %d areas",
                           MAP_MAX_AREAS);
        }
    }
}

/* Tells whether the tool removes things with the right button, which then does not move the view.
 */
static bool removesWithRightButton(EditorTool tool) {
    return tool == EDITOR_TOOL_UNIT || tool == EDITOR_TOOL_DECAL || tool == EDITOR_TOOL_PROP;
}

/* Moves the view with the arrows and the middle button, and the right one where it removes nothing.
 */
static void moveView(Editor* editor, float seconds) {
    const PlatformInput* input = &editor->input;
    float stepX = 0.0F;
    float stepY = 0.0F;
    if (!editor->widgets.keyboardUsed) {
        stepX = (float)(input->keys[PLATFORM_KEY_RIGHT] - input->keys[PLATFORM_KEY_LEFT]);
        stepY = (float)(input->keys[PLATFORM_KEY_DOWN] - input->keys[PLATFORM_KEY_UP]);
    }
    cameraScroll(&editor->camera, stepX * SCROLL_SPEED * seconds, stepY * SCROLL_SPEED * seconds);
    bool dragging =
        input->middleDown || (input->rightDown && !removesWithRightButton(editor->tools.tool));
    if (dragging) {
        cameraScroll(&editor->camera, editor->lastMouseX - input->mouseX,
                     editor->lastMouseY - input->mouseY);
    }
    editor->lastMouseX = input->mouseX;
    editor->lastMouseY = input->mouseY;
}

/* The wheel zooms toward the mouse, or sizes the brush while Shift is held. */
static void turnWheel(Editor* editor, ScreenPoint mouse) {
    const PlatformInput* input = &editor->input;
    if (input->keys[PLATFORM_KEY_SHIFT]) {
        float radius = editor->tools.radius + input->wheel * 0.5F;
        editor->tools.radius = fminf(MAXIMUM_RADIUS, fmaxf(MINIMUM_RADIUS, radius));
        return;
    }
    float gameScale = (float)editor->definitions->view.pixelsPerCell;
    float scale = editor->camera.pixelsPerCell * powf(ZOOM_STEP, input->wheel);
    scale = fminf(gameScale * LARGEST_ZOOM, fmaxf(gameScale * SMALLEST_ZOOM, scale));
    cameraZoom(&editor->camera, scale, mouse);
}

/* Answers the mouse over the map and collects the frames on the ground. */
static uint32_t useMap(Editor* editor, RenderGroundFrame* frames, uint32_t frameCount) {
    const PlatformInput* input = &editor->input;
    float x = 0.0F;
    float y = 0.0F;
    ScreenPoint mouse = {input->mouseX, input->mouseY};
    bool onGround = cameraPickTerrain(&editor->camera, mouse, renderGroundHeight,
                                      &editor->document.map, &x, &y);
    bool overMap = onGround && input->mouseInWindow && !editor->widgets.mouseUsed;
    EditorTool tool = editor->tools.tool;
    if (overMap && input->wheel != 0.0F) {
        turnWheel(editor, mouse);
        onGround = cameraPickTerrain(&editor->camera, mouse, renderGroundHeight,
                                     &editor->document.map, &x, &y);
        overMap = onGround;
    }
    if (isBrush(tool)) {
        useBrush(editor, overMap, x, y);
    } else if (tool == EDITOR_TOOL_UNIT && overMap) {
        useUnitTool(editor, x, y);
    } else if (tool == EDITOR_TOOL_AREA) {
        useAreaTool(editor, overMap, x, y);
    } else if (tool == EDITOR_TOOL_DECAL) {
        useDecalTool(editor, overMap, x, y);
    } else if (tool == EDITOR_TOOL_PROP && overMap) {
        usePropTool(editor, x, y);
    }
    if (input->leftReleased || !input->leftDown) {
        endStroke(editor);
    }
    if (overMap && isBrush(tool)) {
        float diameter = editor->tools.radius * 2.0F;
        frames[frameCount++] = (RenderGroundFrame){x - editor->tools.radius,
                                                   y - editor->tools.radius,
                                                   diameter,
                                                   diameter,
                                                   true,
                                                   BRUSH_COLOUR};
    }
    if (editor->drawingArea) {
        frames[frameCount++] = areaBeingDrawn(editor, x, y);
    }
    return frameCount;
}

/* Writes the name of each area at its north-western corner. */
static void labelAreas(Editor* editor) {
    const GameMap* map = &editor->document.map;
    for (uint32_t number = 0; number < map->areaCount; number++) {
        const MapArea* area = &map->areas[number];
        ScreenPoint corner =
            cameraToScreen(&editor->camera, (float)area->x, (float)(area->y + area->height), 0.0F);
        uint32_t size =
            editor->widgets.fonts != NULL ? fontsSize(editor->widgets.fonts, FONT_ROLE_TEXT) : 0;
        panelAddText(editor->panel, FONT_ROLE_TEXT, size, area->name, corner.x + 4.0F,
                     corner.y + 2.0F, AREA_LABEL);
    }
}

static void drawFrame(Editor* editor, float seconds) {
    int width = 0;
    int height = 0;
    platformWindowSize(editor->platform, &width, &height);
    float mapWidth = fmaxf((float)width - EDITOR_TOOLS_WIDTH, 1.0F);
    cameraSetViewSize(&editor->camera, mapWidth, (float)height);
    panelClear(editor->panel);
    widgetsBegin(&editor->widgets, editor->panel, rendererFonts(editor->renderer), &editor->input,
                 (WidgetFrame){seconds, (float)width, (float)height});
    labelAreas(editor);
    bool areaTool = editor->tools.tool == EDITOR_TOOL_AREA;
    EditorCommand command = editorToolsUpdate(&editor->tools, &editor->widgets, &editor->document,
                                              fileNameOf(editor), (float)width, (float)height);
    RenderGroundFrame frames[EDITOR_SCENE_MAX_FRAMES];
    uint32_t frameCount =
        editorSceneAreaFrames(&editor->document.map, areaTool ? editor->tools.areaName : NULL,
                              AREA_COLOUR, CHOSEN_AREA_COLOUR, frames);
    frameCount = useMap(editor, frames, frameCount);
    moveView(editor, seconds);
    runCommand(editor, command != EDITOR_COMMAND_NONE ? command : shortcutCommand(editor));
    if (command != EDITOR_COMMAND_NONE && command != EDITOR_COMMAND_NEW &&
        command != EDITOR_COMMAND_OPEN) {
        editor->discardArmed = false;
    }
    if (widgetsEnd(&editor->widgets)) {
        if (widgetsWantText(&editor->widgets)) {
            platformStartTextInput(editor->platform);
        } else {
            platformStopTextInput(editor->platform);
        }
    }
    EditorRegion region;
    if (editorTakeTerrainChange(&editor->document, &region)) {
        GraphicsCellRegion cells = {region.left, region.bottom, region.width, region.height};
        rendererRefreshTerrain(editor->renderer, &editor->document.map, cells);
    }
    editorSceneSnapshot(&editor->document, editor->snapshot);
    if (!editor->widgets.keyboardUsed && !editor->input.keys[PLATFORM_KEY_SHORTCUT] &&
        editor->input.keysPressed[PLATFORM_KEY_C]) {
        editor->tools.showClasses = !editor->tools.showClasses;
    }
    RenderOverlay overlay = {
        .frames = frames, .frameCount = frameCount, .showClasses = editor->tools.showClasses};
    RenderPanel panel = {editor->panel->items, editor->panel->count};
    RenderScene scene = {editor->definitions,
                         &editor->document.map,
                         editor->snapshot,
                         editor->snapshot,
                         1.0F,
                         &overlay,
                         &panel,
                         NULL,
                         NULL,
                         -1};
    renderFrame(editor->renderer, &editor->camera, &scene);
}

static void runLoop(Editor* editor) {
    editor->lastFrame = platformNanoseconds();
    while (true) {
        bool open = platformPollEvents(editor->platform, &editor->input);
        /* A dialog writes its answer into the platform, so the editor waits for it before closing.
         */
        if (!open && editor->dialog == PENDING_NONE && mayDiscard(editor)) {
            break;
        }
        uint64_t now = platformNanoseconds();
        float seconds = (float)(now - editor->lastFrame) / 1e9F;
        editor->lastFrame = now;
        takeDialogAnswer(editor);
        drawFrame(editor, fminf(seconds, 0.1F));
    }
}

/* Opens the map of the options, or a new one when they name none. */
static bool openFirstMap(Editor* editor) {
    if (editor->options->map != NULL) {
        openMap(editor, editor->options->map);
    } else {
        newMap(editor);
    }
    if (!editor->documentOpen) {
        fprintf(stderr, "phantomEdit: %s\n", editor->tools.status);
    }
    return editor->documentOpen;
}

static int runEditor(const Options* options, GameDefinitions* definitions) {
    Editor* editor = calloc(1, sizeof *editor);
    if (editor == NULL) {
        return EXIT_FAILURE;
    }
    editor->options = options;
    editor->definitions = definitions;
    editor->panel = malloc(sizeof *editor->panel);
    editor->snapshot = malloc(sizeof *editor->snapshot);
    editorToolsCreate(&editor->tools);
    char error[ERROR_CAPACITY];
    if (!propSetLoad(&options->content, &editor->props, error, sizeof error)) {
        fprintf(stderr, "phantomEdit: %s; no props are offered\n", error);
        editor->props = (PropSet){0};
    }
    editor->tools.props = &editor->props;
    editor->platform = platformCreate("Phantom map editor", 1440, 900);
    bool ready = editor->panel != NULL && editor->snapshot != NULL && editor->platform != NULL &&
                 openFirstMap(editor);
    if (ready) {
        runLoop(editor);
    }
    if (editor->renderer != NULL) {
        rendererDestroy(editor->renderer);
    }
    if (editor->documentOpen) {
        editorClose(&editor->document);
    }
    if (editor->platform != NULL) {
        platformDestroy(editor->platform);
    }
    free(editor->missionText);
    free(editor->panel);
    free(editor->snapshot);
    free(editor);
    return ready ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argumentCount, char** arguments) {
    Options options;
    if (!readOptions(argumentCount, arguments, &options)) {
        return EXIT_FAILURE;
    }
    if (!loadMod(&options)) {
        return EXIT_FAILURE;
    }
    GameDefinitions* definitions = loadDefinitions(&options);
    if (definitions == NULL) {
        return EXIT_FAILURE;
    }
    int result =
        options.converting ? convertMap(&options, definitions) : runEditor(&options, definitions);
    free(definitions);
    return result;
}

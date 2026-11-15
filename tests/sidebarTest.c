/*
 * Plays the scripted game on the crossing until the first player's power
 * plant waits to be placed, then drives the interface in this process: a
 * click on the plant's button of the sidebar starts placing it, and the
 * mouse over the map shows its footprint. The frames are drawn offscreen
 * in both views and saved as PNG files in build/<preset>/tests. The
 * sidebar must show its panel and the stock, the footprint must be green
 * beside the yard and red far from it, and the ore fields must show their
 * colour. On the minimap at the top of the sidebar, a left press centres
 * the camera on the place under the mouse, dragging keeps it following
 * until the button comes up, and a right press orders the selection there.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/terrain/terrainSet.h"
#include "scriptedGame.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/interface/interface.h"
#include "strategy/interface/placement.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SKIPPED = 77,
    MARGIN = 32,
    /* The plant is finished on tick 309 and placed by the script on tick 330. */
    PLANT_WAITS_TICK = 320,
};

typedef struct Pixel {
    int red;
    int green;
    int blue;
} Pixel;

static Pixel pixelAt(const GraphicsImage* image, float x, float y) {
    const uint8_t* bytes =
        image->pixels + ((size_t)(int)y * (size_t)image->width + (size_t)(int)x) * 4;
    return (Pixel){bytes[0], bytes[1], bytes[2]};
}

/* The drawing state of one view: the camera over the map area, the platform and the renderer. */
typedef struct Stage {
    Camera camera;
    Platform* platform;
    Renderer* renderer;
    InterfaceView view;
} Stage;

static bool openStage(Stage* stage, const Match* match, ViewProjection projection,
                      const WorldSnapshot* snapshot) {
    ViewDefinition view = match->definitions.view;
    view.projection = projection;
    cameraCreate(&stage->camera, &view, (float)match->map.width, (float)match->map.height);
    float mapWidth = 0.0F;
    float mapHeight = 0.0F;
    cameraMapExtent(&stage->camera, &mapWidth, &mapHeight);
    int width = (int)mapWidth + 2 * MARGIN;
    int height = (int)mapHeight + 2 * MARGIN;
    cameraSetViewSize(&stage->camera, (float)width, (float)height);
    stage->platform = platformCreateOffscreen(width + SIDEBAR_WIDTH, height);
    if (stage->platform == NULL) {
        return false;
    }
    TerrainSet set;
    char error[256];
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), match->map.terrainSet,
                                    &match->definitions, &set, error, sizeof error));
    stage->renderer = rendererCreate(stage->platform, &match->definitions, &view, &match->map, &set,
                                     testContent(PHANTOM_GAME_FOLDER));
    CHECK(stage->renderer != NULL);
    stage->view = (InterfaceView){
        .definitions = &match->definitions,
        .map = &match->map,
        .snapshot = snapshot,
        .windowWidth = (float)(width + SIDEBAR_WIDTH),
        .windowHeight = (float)height,
        .fonts = rendererFonts(stage->renderer),
    };
    return true;
}

static void closeStage(Stage* stage) {
    rendererDestroy(stage->renderer);
    platformDestroy(stage->platform);
}

/* Lets the interface handle one frame of input, with the mouse at the screen point. */
static void handleInput(Interface* interface, Stage* stage, ScreenPoint mouse, bool click) {
    PlatformInput input = {.mouseX = mouse.x, .mouseY = mouse.y, .leftPressed = click};
    interfaceUpdate(interface, &input, &stage->camera, &stage->view, 0.0F);
}

static void drawStage(Stage* stage, const Match* match, const Interface* interface,
                      GraphicsImage* image) {
    RenderOverlay overlay;
    interfaceOverlay(interface, &overlay);
    RenderPanel panel;
    interfacePanel(interface, &panel);
    RenderScene scene = {&match->definitions,
                         &match->map,
                         stage->view.snapshot,
                         stage->view.snapshot,
                         1.0F,
                         &overlay,
                         &panel,
                         NULL,
                         NULL,
                         -1};
    renderFrame(stage->renderer, &stage->camera, &scene);
    CHECK(graphicsReadFrame(stage->platform, image));
}

/* Clicks the sidebar's button of the entity type. */
static void clickButton(Interface* interface, Stage* stage, uint16_t entityType) {
    const Sidebar* sidebar = &interface->sidebar;
    for (uint32_t number = 0; number < sidebar->buttonCount; number++) {
        if (sidebar->buttonTypes[number] == entityType) {
            PanelBox button = sidebar->buttons[number];
            ScreenPoint centre = {button.left + button.width / 2.0F,
                                  button.top + button.height / 2.0F};
            handleInput(interface, stage, centre, true);
            return;
        }
    }
    CHECK(false);
}

/* Tells whether the middle of the cell shows the preview's green or its red. */
static bool showsPreview(const GraphicsImage* image, const Camera* camera, float x, float y,
                         bool green) {
    ScreenPoint point = cameraToScreen(camera, x + 0.5F, y + 0.5F, 0.0F);
    Pixel pixel = pixelAt(image, point.x, point.y);
    return green ? pixel.green > pixel.red + 40 && pixel.green > pixel.blue + 40
                 : pixel.red > pixel.green + 40 && pixel.red > pixel.blue + 40;
}

/* Tells whether a pixel of the cell shows the ore's colour, a bright orange. */
static bool showsOre(const GraphicsImage* image, const Camera* camera, int32_t x, int32_t y) {
    for (int stepY = 1; stepY < 10; stepY++) {
        for (int stepX = 1; stepX < 10; stepX++) {
            float offsetX = (float)stepX / 10.0F;
            float offsetY = (float)stepY / 10.0F;
            ScreenPoint point =
                cameraToScreen(camera, (float)x + offsetX, (float)y + offsetY, 0.0F);
            Pixel pixel = pixelAt(image, point.x, point.y);
            if (pixel.red > 190 && pixel.green > 140 && pixel.blue < 110) {
                return true;
            }
        }
    }
    return false;
}

/* Returns the screen point of the minimap that stands for the world place. */
static ScreenPoint minimapPoint(const Interface* interface, const GameMap* map, float x, float y) {
    PanelBox box = interface->sidebar.minimap;
    return (ScreenPoint){box.left + x / (float)map->width * box.width,
                         box.top + (1.0F - y / (float)map->height) * box.height};
}

/* Lets the interface handle one frame with the mouse at the point and the buttons as given. */
static void pressMouse(Interface* interface, Stage* stage, ScreenPoint mouse, PlatformInput input) {
    input.mouseX = mouse.x;
    input.mouseY = mouse.y;
    interfaceUpdate(interface, &input, &stage->camera, &stage->view, 0.0F);
}

static float toFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static bool centredNear(const Camera* camera, float x, float y) {
    return fabsf(camera->centreX - x) < 0.1F && fabsf(camera->centreY - y) < 0.1F;
}

/* Returns a unit of the first player that can move, which the snapshot must hold. */
static Handle firstMovingUnit(const Match* match, const WorldSnapshot* snapshot) {
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        const EntityView* view = &snapshot->entities[number];
        const EntityDefinition* type = &match->definitions.entityTypes[view->entityType];
        if (view->owner == 0 && (type->components & COMPONENT_MOVEMENT)) {
            return view->entity;
        }
    }
    CHECK(false);
    return (Handle){0};
}

/* Tells whether the interface's panel draws the minimap. */
static bool hasMinimapItem(const Interface* interface) {
    RenderPanel panel;
    interfacePanel(interface, &panel);
    for (uint32_t number = 0; number < panel.count; number++) {
        if (panel.items[number].kind == PANEL_MINIMAP) {
            return true;
        }
    }
    return false;
}

/*
 * Clicks and drags on the minimap with a view much smaller than the map, so
 * the camera can follow, and orders a unit there with a right press.
 */
static void checkMinimap(Match* match, Stage* stage) {
    Interface interface;
    interfaceCreate(&interface, 0);
    stage->view.queue = &match->queue;
    handleInput(&interface, stage, (ScreenPoint){0.0F, 0.0F}, false);
    cameraSetViewSize(&stage->camera, 320.0F, 240.0F);
    const GameMap* map = &match->map;

    PlatformInput press = {.leftPressed = true, .leftDown = true};
    pressMouse(&interface, stage, minimapPoint(&interface, map, 20.0F, 12.0F), press);
    CHECK(interface.minimapDragging && centredNear(&stage->camera, 20.0F, 12.0F));

    /* Dragging follows the mouse, and past the minimap's edge the camera stays on the map. */
    PlatformInput held = {.leftDown = true};
    pressMouse(&interface, stage, minimapPoint(&interface, map, 26.0F, 18.0F), held);
    CHECK(centredNear(&stage->camera, 26.0F, 18.0F));
    pressMouse(&interface, stage, (ScreenPoint){40.0F, 40.0F}, held);
    CHECK(interface.minimapDragging && !interface.dragging);
    CHECK(stage->camera.centreX >= 0.0F && stage->camera.centreX <= (float)map->width);

    /* Once the button is up, the mouse moves over the minimap without moving the camera. */
    pressMouse(&interface, stage, minimapPoint(&interface, map, 26.0F, 18.0F), (PlatformInput){0});
    CHECK(!interface.minimapDragging);
    float centreX = stage->camera.centreX;
    pressMouse(&interface, stage, minimapPoint(&interface, map, 8.0F, 8.0F), (PlatformInput){0});
    CHECK(stage->camera.centreX == centreX);

    /* A right press orders the selected unit to the place, without moving the camera. */
    interface.selection[0] = firstMovingUnit(match, stage->view.snapshot);
    interface.selectionCount = 1;
    uint32_t queued = match->queue.count;
    pressMouse(&interface, stage, minimapPoint(&interface, map, 10.0F, 6.0F),
               (PlatformInput){.rightPressed = true, .rightDown = true});
    CHECK(match->queue.count == queued + 1);
    const Command* move = &match->queue.commands[queued];
    CHECK(move->type == COMMAND_MOVE);
    CHECK(fabsf(toFloat(move->targetPosition.x) - 10.0F) < 0.1F);
    CHECK(fabsf(toFloat(move->targetPosition.y) - 6.0F) < 0.1F);
    CHECK(stage->camera.centreX == centreX);
    match->queue.count = queued;

    /*
     * The A key arms an attack move, which the next left press on the
     * minimap gives instead of moving the camera; with Alt held, a right
     * press moves in formation.
     */
    PlatformInput armKey = {0};
    armKey.keysPressed[PLATFORM_KEY_A] = true;
    pressMouse(&interface, stage, (ScreenPoint){40.0F, 40.0F}, armKey);
    CHECK(interface.attackMoveArmed);
    pressMouse(&interface, stage, minimapPoint(&interface, map, 10.0F, 6.0F), press);
    CHECK(!interface.attackMoveArmed && !interface.minimapDragging);
    CHECK(match->queue.count == queued + 1);
    CHECK(match->queue.commands[queued].type == COMMAND_MOVE);
    CHECK(match->queue.commands[queued].flags == COMMAND_FLAG_ATTACK_MOVE);
    CHECK(stage->camera.centreX == centreX);
    pressMouse(&interface, stage, minimapPoint(&interface, map, 10.0F, 6.0F), (PlatformInput){0});
    PlatformInput formation = {.rightPressed = true, .rightDown = true};
    formation.keys[PLATFORM_KEY_ALT] = true;
    pressMouse(&interface, stage, minimapPoint(&interface, map, 10.0F, 6.0F), formation);
    CHECK(match->queue.count == queued + 2);
    CHECK(match->queue.commands[queued + 1].flags == COMMAND_FLAG_FORMATION);
    match->queue.count = queued;

    /*
     * A player without the building that provides the minimap sees it dark:
     * the panel holds no minimap, and presses on it neither move the camera
     * nor give orders.
     */
    WorldSnapshot* snapshot = (WorldSnapshot*)stage->view.snapshot;
    CHECK(hasMinimapItem(&interface));
    snapshot->minimapAvailable[0] = false;
    pressMouse(&interface, stage, minimapPoint(&interface, map, 20.0F, 12.0F), press);
    CHECK(!interface.minimapDragging && stage->camera.centreX == centreX);
    CHECK(!hasMinimapItem(&interface));
    pressMouse(&interface, stage, minimapPoint(&interface, map, 20.0F, 12.0F), (PlatformInput){0});
    snapshot->minimapAvailable[0] = true;
}

/* Lets the interface handle a frame of the given length with the input, the mouse at the point. */
static void timedInput(Interface* interface, Stage* stage, ScreenPoint mouse, PlatformInput input,
                       float seconds) {
    input.mouseX = mouse.x;
    input.mouseY = mouse.y;
    input.mouseInWindow = true;
    interfaceUpdate(interface, &input, &stage->camera, &stage->view, seconds);
}

/* Returns the middle of the sidebar's button of the type, which must be shown. */
static ScreenPoint buttonCentre(const Interface* interface, uint16_t entityType) {
    const Sidebar* sidebar = &interface->sidebar;
    for (uint32_t number = 0; number < sidebar->buttonCount; number++) {
        if (sidebar->buttonTypes[number] == entityType) {
            PanelBox button = sidebar->buttons[number];
            return (ScreenPoint){button.left + button.width / 2.0F,
                                 button.top + button.height / 2.0F};
        }
    }
    CHECK(false);
    return (ScreenPoint){0.0F, 0.0F};
}

/*
 * The sidebar's keys and tooltips: the plant's button shows its tooltip
 * once the mouse has rested on it, its hotkey P clicks it, which starts
 * placing the finished plant, Tab opens the units' tab, and in a window too
 * low for every button the wheel scrolls them.
 */
static void checkSidebarKeys(Match* match, Stage* stage) {
    Interface interface;
    interfaceCreate(&interface, 0);
    stage->view.queue = &match->queue;
    uint16_t plant = (uint16_t)definitionsFindEntityType(&match->definitions, "powerPlant");
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    ScreenPoint onPlant = buttonCentre(&interface, plant);
    for (int frame = 0; frame < 6; frame++) {
        timedInput(&interface, stage, onPlant, (PlatformInput){0}, 0.1F);
    }
    CHECK(tooltipShows(&interface.tooltip));
    CHECK(strstr(interface.tooltip.text, "Power (P): 300 Ore, 10 s.") == interface.tooltip.text);
    CHECK(strstr(interface.tooltip.text, "Powers the base") != NULL);
    GraphicsImage image;
    drawStage(stage, match, &interface, &image);
    char path[512];
    snprintf(path, sizeof path, "%s/sidebarTooltip.png", PHANTOM_TEST_OUTPUT);
    CHECK(graphicsSaveImage(path, &image));
    graphicsFreeImage(&image);
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    CHECK(!tooltipShows(&interface.tooltip));

    PlatformInput hotkey = {0};
    hotkey.keysPressed[PLATFORM_KEY_P] = true;
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, hotkey, 0.1F);
    CHECK(interface.placing && interface.placingType == plant);
    PlatformInput escape = {0};
    escape.keys[PLATFORM_KEY_ESCAPE] = true;
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, escape, 0.1F);
    CHECK(!interface.placing);

    PlatformInput tab = {0};
    tab.keysPressed[PLATFORM_KEY_TAB] = true;
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, tab, 0.1F);
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    CHECK(interface.sidebar.tab == SIDEBAR_TAB_UNITS);
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, tab, 0.1F);
    CHECK(interface.sidebar.tab == SIDEBAR_TAB_BUILDINGS);

    float height = stage->view.windowHeight;
    stage->view.windowHeight = 480.0F;
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    const Sidebar* sidebar = &interface.sidebar;
    CHECK(sidebar->rowCount > sidebar->visibleRows && sidebar->scrollRow == 0);
    uint16_t first = sidebar->buttonTypes[0];
    PlatformInput wheel = {.wheel = -1.0F};
    ScreenPoint onButtons = {sidebar->buttonArea.left + 10.0F, sidebar->buttonArea.top + 10.0F};
    timedInput(&interface, stage, onButtons, wheel, 0.1F);
    timedInput(&interface, stage, onButtons, (PlatformInput){0}, 0.1F);
    CHECK(sidebar->scrollRow == 1 && sidebar->buttonTypes[0] != first);
    stage->view.windowHeight = height;
    timedInput(&interface, stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    CHECK(sidebar->scrollRow == 0);
}

/* Steps the match until its snapshot reports an event of the kind, and publishes it. */
static void stepUntilEvent(Match* match, WorldSnapshot* snapshot, WorldEventKind kind) {
    for (int tick = 0; tick < 60; tick++) {
        matchStep(match);
        worldPublish(&match->world, snapshot);
        for (uint32_t number = 0; number < snapshot->eventCount; number++) {
            if (snapshot->events[number].kind == kind) {
                return;
            }
        }
    }
    CHECK(false);
}

static void stepAndPublish(Match* match, WorldSnapshot* snapshot, int ticks) {
    for (int tick = 0; tick < ticks; tick++) {
        matchStep(match);
    }
    worldPublish(&match->world, snapshot);
}

/* Sums how much two pictures differ over a square of the given half size around the point. */
static long differenceAround(const GraphicsImage* first, const GraphicsImage* second,
                             ScreenPoint point, int half) {
    long sum = 0;
    for (int y = (int)point.y - half; y < (int)point.y + half; y++) {
        for (int x = (int)point.x - half; x < (int)point.x + half; x++) {
            Pixel a = pixelAt(first, (float)x, (float)y);
            Pixel b = pixelAt(second, (float)x, (float)y);
            sum += abs(a.red - b.red) + abs(a.green - b.green) + abs(a.blue - b.blue);
        }
    }
    return sum;
}

static void saveFrame(Stage* stage, const Match* match, const Interface* interface,
                      const char* name, GraphicsImage* image) {
    drawStage(stage, match, interface, image);
    char path[512];
    snprintf(path, sizeof path, "%s/%s.png", PHANTOM_TEST_OUTPUT, name);
    CHECK(graphicsSaveImage(path, image));
}

/*
 * The waiting power plant, once placed, rises from the ground: the frame
 * of its placement shows less of it than a frame a second later. Sold, it
 * sinks: the frame of its sale still shows it, and a second later it is
 * gone.
 */
static void checkRisingAndSinking(Match* match, WorldSnapshot* snapshot) {
    Stage stage;
    CHECK(openStage(&stage, match, VIEW_FRONT, snapshot));
    Interface interface;
    interfaceCreate(&interface, 0);
    handleInput(&interface, &stage, (ScreenPoint){0.0F, 0.0F}, false);
    uint16_t plant = (uint16_t)definitionsFindEntityType(&match->definitions, "powerPlant");
    Handle yard = HANDLE_NONE;
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        const FactoryView* factory = &snapshot->factories[number];
        const EntityView* owner = interfaceFindEntity(snapshot, factory->entity);
        if (factory->ready && factory->queueCount > 0 && factory->queue[0] == plant &&
            owner != NULL && owner->owner == 0) {
            yard = factory->entity;
        }
    }
    CHECK(!handleIsNone(yard));
    Command place = {.tick = match->world.tick + 1,
                     .type = COMMAND_PLACE,
                     .parameter = plant,
                     .targetPosition = {fixedFromInt(2), fixedFromInt(26), 0},
                     .entityCount = 1};
    place.entities[0] = yard;
    CHECK(commandQueuePush(&match->queue, &place));
    stepUntilEvent(match, snapshot, WORLD_EVENT_BUILDING_FINISHED);
    ScreenPoint site = cameraToScreen(&stage.camera, 2.0F, 26.0F, 0.0F);
    GraphicsImage rising;
    GraphicsImage risen;
    saveFrame(&stage, match, &interface, "buildingRising", &rising);
    stepAndPublish(match, snapshot, 40);
    saveFrame(&stage, match, &interface, "buildingRisen", &risen);
    CHECK(differenceAround(&rising, &risen, site, 20) > 20000);

    Handle built = HANDLE_NONE;
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        if (snapshot->entities[number].entityType == plant &&
            snapshot->entities[number].owner == 0) {
            built = snapshot->entities[number].entity;
        }
    }
    Command sell = {.tick = match->world.tick + 1, .type = COMMAND_SELL, .entityCount = 1};
    sell.entities[0] = built;
    CHECK(commandQueuePush(&match->queue, &sell));
    stepUntilEvent(match, snapshot, WORLD_EVENT_REMOVED);
    GraphicsImage sinking;
    GraphicsImage gone;
    saveFrame(&stage, match, &interface, "buildingSinking", &sinking);
    stepAndPublish(match, snapshot, 40);
    saveFrame(&stage, match, &interface, "buildingGone", &gone);
    CHECK(differenceAround(&risen, &sinking, site, 20) < differenceAround(&risen, &gone, site, 20));
    graphicsFreeImage(&rising);
    graphicsFreeImage(&risen);
    graphicsFreeImage(&sinking);
    graphicsFreeImage(&gone);
    closeStage(&stage);
}

/*
 * A unit of the local player that loses health from one tick to the next
 * raises a signal where it stands, with the alarm's cue and a notice;
 * another hit nearby soon after raises none, and the minimap draws the
 * ring.
 */
static void checkAttackSignals(Match* match, const WorldSnapshot* snapshot) {
    WorldSnapshot* hit = malloc(sizeof *hit);
    CHECK(hit != NULL);
    *hit = *snapshot;
    Stage stage;
    CHECK(openStage(&stage, match, VIEW_FRONT, hit));
    Interface interface;
    interfaceCreate(&interface, 0);
    timedInput(&interface, &stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    CHECK(interface.signalCount == 0);
    uint32_t victim = 0;
    while (hit->entities[victim].owner != 0) {
        victim++;
    }
    hit->tick++;
    hit->entities[victim].health -= FIXED_ONE;
    timedInput(&interface, &stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    CHECK(interface.signalCount == 1);
    CHECK(interface.cueCount > 0 && interface.cues[0].kind == INTERFACE_CUE_UNDER_ATTACK);
    CHECK(strcmp(interface.notice, "Under attack") == 0);
    hit->tick++;
    hit->entities[victim].health -= FIXED_ONE;
    timedInput(&interface, &stage, (ScreenPoint){40.0F, 40.0F}, (PlatformInput){0}, 0.1F);
    CHECK(interface.signalCount == 1 && interface.signals[0].fade > 0.0F);
    GraphicsImage image;
    saveFrame(&stage, match, &interface, "minimapSignal", &image);
    graphicsFreeImage(&image);
    closeStage(&stage);
    free(hit);
}

/*
 * With a unit selected, a box dragged with Shift around one of the
 * player's buildings alone adds the building, as a plain box selects it.
 */
static void checkBoxAdding(const Match* match, Stage* stage) {
    const WorldSnapshot* snapshot = stage->view.snapshot;
    const EntityView* building = NULL;
    for (uint32_t number = 0; number < snapshot->entityCount && building == NULL; number++) {
        const EntityView* view = &snapshot->entities[number];
        const EntityDefinition* type = &match->definitions.entityTypes[view->entityType];
        building = view->owner == 0 && (type->components & COMPONENT_BUILDING) ? view : NULL;
    }
    CHECK(building != NULL);
    ScreenPoint centre =
        cameraToScreen(&stage->camera, toFloat(building->position.x), toFloat(building->position.y),
                       toFloat(building->position.z));
    Interface interface;
    interfaceCreate(&interface, 0);
    interface.selection[0] = firstMovingUnit(match, snapshot);
    interface.selectionCount = 1;
    PlatformInput press = {.leftPressed = true, .leftDown = true};
    press.keys[PLATFORM_KEY_SHIFT] = true;
    pressMouse(&interface, stage, (ScreenPoint){centre.x - 8.0F, centre.y - 8.0F}, press);
    PlatformInput release = {.leftReleased = true};
    release.keys[PLATFORM_KEY_SHIFT] = true;
    pressMouse(&interface, stage, (ScreenPoint){centre.x + 8.0F, centre.y + 8.0F}, release);
    CHECK(interface.selectionCount == 2);
    CHECK(handleEquals(interface.selection[1], building->entity));
}

static void checkView(Match* match, ViewProjection projection, const char* name,
                      const WorldSnapshot* snapshot) {
    Stage stage;
    CHECK(openStage(&stage, match, projection, snapshot));
    Interface interface;
    interfaceCreate(&interface, 0);
    stage.view.queue = &match->queue;
    handleInput(&interface, &stage, (ScreenPoint){0.0F, 0.0F}, false);
    int32_t plant = definitionsFindEntityType(&match->definitions, "powerPlant");
    clickButton(&interface, &stage, (uint16_t)plant);
    CHECK(interface.placing);

    /* The mouse over the cell (2, 26) puts the plant's footprint at x 1 to 2, beside the yard. */
    handleInput(&interface, &stage, cameraToScreen(&stage.camera, 2.0F, 26.0F, 0.0F), false);
    CHECK(interface.preview.visible && placementFits(&interface.preview));
    GraphicsImage image;
    drawStage(&stage, match, &interface, &image);
    CHECK(showsPreview(&image, &stage.camera, 1.0F, 25.0F, true));
    CHECK(showsOre(&image, &stage.camera, 23, 16));
    Pixel panel =
        pixelAt(&image, (float)image.width - SIDEBAR_WIDTH / 2.0F, (float)image.height - 60.0F);
    CHECK(abs(panel.red - 26) <= 3 && abs(panel.green - 28) <= 3 && abs(panel.blue - 33) <= 3);
    char path[512];
    snprintf(path, sizeof path, "%s/sidebar%s.png", PHANTOM_TEST_OUTPUT, name);
    CHECK(graphicsSaveImage(path, &image));
    graphicsFreeImage(&image);

    /* Far from every building of the player the footprint is red. */
    handleInput(&interface, &stage, cameraToScreen(&stage.camera, 20.0F, 16.0F, 0.0F), false);
    CHECK(interface.preview.visible && !placementFits(&interface.preview));
    drawStage(&stage, match, &interface, &image);
    CHECK(showsPreview(&image, &stage.camera, 19.0F, 15.0F, false));
    graphicsFreeImage(&image);
    checkMinimap(match, &stage);
    checkSidebarKeys(match, &stage);
    checkBoxAdding(match, &stage);
    closeStage(&stage);
}

int main(void) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER, .mapName = "crossing", .seed = 3};
    CHECK(matchStart(match, &settings));
    uint32_t sequence = 0;
    while (match->world.tick < PLANT_WAITS_TICK) {
        queueScriptedOrders(match, &sequence);
        matchStep(match);
    }
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    CHECK(snapshot != NULL);
    worldPublish(&match->world, snapshot);
    Platform* probe = platformCreateOffscreen(16, 16);
    if (probe == NULL) {
        fprintf(stderr, "sidebarTest: no graphics card is available, so the test is skipped\n");
        free(snapshot);
        matchEnd(match);
        free(match);
        return SKIPPED;
    }
    platformDestroy(probe);
    checkView(match, VIEW_FRONT, "Front", snapshot);
    checkView(match, VIEW_ISOMETRIC, "Isometric", snapshot);
    checkAttackSignals(match, snapshot);
    checkRisingAndSinking(match, snapshot);
    free(snapshot);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

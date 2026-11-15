/*
 * Tests a game's own panels through the public interface, without fonts or
 * a window: a panel reads the local player's stock and counts its own
 * entities from the snapshot, adds its boxes, and its button answers a
 * click with a press and a release, which takes the mouse from the map.
 */

#include "check.h"
#include "economyDefinitions.h"
#include "phantom/panel.h"
#include "strategy/application/gamePanels.h"

#include <stdlib.h>

/* What the test's panel saw and did in its last call. */
typedef struct PanelRecord {
    int64_t stock;
    int64_t unknownStock;
    uint32_t dummies;
    int localPlayer;
    float width;
    uint32_t clicks;
} PanelRecord;

static void describeTestPanel(PhantomPanel* panel, void* userData) {
    PanelRecord* record = userData;
    record->stock = phantomPanelStock(panel, "ore");
    record->unknownStock = phantomPanelStock(panel, "gold");
    record->dummies = phantomPanelCountOwn(panel, "dummy");
    record->localPlayer = phantomPanelLocalPlayer(panel);
    float height = 0.0F;
    phantomPanelArea(panel, &record->width, &height);
    phantomPanelBox(panel, 8.0F, 8.0F, 200.0F, 40.0F, (PhantomColor){0, 0, 0, 160});
    phantomPanelText(panel, 16.0F, 14.0F, "Ore", (PhantomColor){255, 255, 255, 255}, false);
    if (phantomPanelButton(panel, 1, 8.0F, 60.0F, 120.0F, 30.0F, "Details")) {
        record->clicks++;
    }
    phantomPanelTooltip(panel, 1, 8.0F, 60.0F, 120.0F, 30.0F, "Shows the details");
    /* An id out of the panel's range draws nothing. */
    CHECK(!phantomPanelButton(panel, 1000, 8.0F, 100.0F, 120.0F, 30.0F, "Never"));
}

static PanelList list;

static void frame(const GameCode* code, WidgetContext* widgets, const GameDefinitions* definitions,
                  const WorldSnapshot* snapshot, PlatformInput input) {
    panelClear(&list);
    widgetsBegin(widgets, &list, NULL, &input, (WidgetFrame){0.1F, 1280.0F, 720.0F});
    gamePanelsDescribe(code, widgets, NULL, definitions, snapshot, 1, 1040.0F, 720.0F);
    widgetsEnd(widgets);
}

int main(void) {
    GameDefinitions definitions = testEconomyDefinitions();
    World* world = malloc(sizeof *world);
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    static uint8_t terrain[16 * 16];
    CHECK(world != NULL && snapshot != NULL);
    CHECK(worldCreate(world, &definitions, 16, 16, terrain, 2, 5));
    worldSpawn(world, TEST_DUMMY, 1, testPosition(4, 4), 0);
    worldSpawn(world, TEST_DUMMY, 1, testPosition(6, 4), 0);
    worldSpawn(world, TEST_DUMMY, 0, testPosition(8, 4), 0);
    worldTick(world, NULL, 0);
    worldPublish(world, snapshot);

    PanelRecord record = {0};
    PhantomPanelDefinition panels[] = {
        {.name = "score", .onDescribe = describeTestPanel, .userData = &record}};
    GameCode code = {.name = "Panel test", .version = "1.0.0", .panels = panels, .panelCount = 1};
    WidgetContext widgets = {0};
    frame(&code, &widgets, &definitions, snapshot, (PlatformInput){0});
    CHECK(record.stock == TEST_STARTING_ORE && record.unknownStock == -1);
    CHECK(record.dummies == 2 && record.localPlayer == 2 && record.width == 1040.0F);
    CHECK(list.count >= 3);

    PlatformInput press = {.mouseX = 20.0F,
                           .mouseY = 70.0F,
                           .mouseInWindow = true,
                           .leftDown = true,
                           .leftPressed = true};
    frame(&code, &widgets, &definitions, snapshot, press);
    CHECK(widgets.mouseUsed && record.clicks == 0);
    PlatformInput release = {
        .mouseX = 20.0F, .mouseY = 70.0F, .mouseInWindow = true, .leftReleased = true};
    frame(&code, &widgets, &definitions, snapshot, release);
    CHECK(record.clicks == 1);
    for (int rest = 0; rest < 6; rest++) {
        frame(&code, &widgets, &definitions, snapshot,
              (PlatformInput){.mouseX = 20.0F, .mouseY = 70.0F, .mouseInWindow = true});
    }
    CHECK(tooltipShows(&widgets.tooltip));
    frame(&code, &widgets, &definitions, snapshot,
          (PlatformInput){.mouseX = 600.0F, .mouseY = 600.0F, .mouseInWindow = true});
    CHECK(!widgets.mouseUsed);

    worldDestroy(world);
    free(world);
    free(snapshot);
    return EXIT_SUCCESS;
}

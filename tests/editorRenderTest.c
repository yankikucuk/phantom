/*
 * Draws a map open in the editor offscreen, as phantomEdit shows it. After
 * painting and raising a hill, the renderer refreshed by the changed region alone must draw
 * exactly the frame that a renderer made afresh from the painted map
 * draws, the painted place must look different from before, and the
 * units of the map's description must appear through the editor's
 * snapshot. With the class overlay on, the cliff painted with dark rock
 * must take the cliff's red tint and open ground the ground's green. The
 * hill's flank toward the light from the north-west must be brighter than
 * the same ground was flat, and the far flank darker. A crater laid as a
 * decal must darken its middle, the soft edge of a road must blend into
 * the ground rather than glow, and a decal of a kind that the terrain set
 * lacks must be skipped. A road laid around a bend must cover the ground
 * along its whole curve without a gap and leave the inside of the bend
 * alone. A rock placed as a prop must show its grey
 * stone where the grass was, and a prop the game lacks must be skipped. A
 * projectile in flight must show as a bright dot over the ground. Under the
 * fog of war, cells never seen must be black and cells seen before dimmed;
 * an enemy building seen once must stay drawn where it was after it is out
 * of sight, and an enemy unit out of sight must not be drawn.
 *
 * The test needs a graphics card. Without one it reports itself as
 * skipped, which CTest reads from the exit status 77.
 */

#include "check.h"
#include "engine/platform/graphics.h"
#include "engine/render/camera.h"
#include "engine/terrain/roadCurve.h"
#include "programs/phantomEdit/editorScene.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/editor/editorDocument.h"
#include "strategy/render/renderer.h"
#include "testContent.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SKIPPED = 77,
    MAP_EDGE = 40,
};

static WorldSnapshot snapshot;

static void drawInto(Platform* platform, Renderer* renderer, const Camera* camera,
                     const EditorDocument* document, bool showClasses, GraphicsImage* image) {
    editorSceneSnapshot(document, &snapshot);
    RenderOverlay overlay = {.showClasses = showClasses};
    RenderScene scene = {document->definitions,
                         &document->map,
                         &snapshot,
                         &snapshot,
                         1.0F,
                         &overlay,
                         NULL,
                         NULL,
                         NULL,
                         -1};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, image));
}

static const uint8_t* pixelAt(const GraphicsImage* image, ScreenPoint point) {
    return image->pixels + ((size_t)(int)point.y * (size_t)image->width + (size_t)(int)point.x) * 4;
}

static int brightnessAt(const GraphicsImage* image, ScreenPoint point) {
    const uint8_t* bytes =
        image->pixels + ((size_t)(int)point.y * (size_t)image->width + (size_t)(int)point.x) * 4;
    return bytes[0] + bytes[1] + bytes[2];
}

/* Draws the document's map with one enemy building and one enemy unit, through a view. */
static void drawFogged(Platform* platform, Renderer* renderer, const Camera* camera,
                       const EditorDocument* document, const VisibilityView* view,
                       GraphicsImage* image) {
    editorSceneSnapshot(document, &snapshot);
    RenderOverlay overlay = {.localPlayer = 0};
    RenderScene scene = {document->definitions,
                         &document->map,
                         &snapshot,
                         &snapshot,
                         1.0F,
                         &overlay,
                         NULL,
                         view,
                         NULL,
                         -1};
    renderFrame(renderer, camera, &scene);
    CHECK(graphicsReadFrame(platform, image));
}

static void testFog(Platform* platform, Renderer* renderer, const Camera* camera,
                    EditorDocument* document, const GraphicsImage* open) {
    uint16_t yard = (uint16_t)definitionsFindEntityType(document->definitions, "constructionYard");
    uint16_t tank = (uint16_t)definitionsFindEntityType(document->definitions, "tank");
    CHECK(editorPlaceUnit(document, 1, yard, 30.5F, 30.5F, 0));
    CHECK(editorPlaceUnit(document, 1, tank, 34.5F, 20.5F, 0));
    static uint8_t cells[MAP_EDGE * MAP_EDGE];
    VisibilityView view = {cells, MAP_EDGE, MAP_EDGE};
    /* First everything is seen, so the yard is remembered. */
    memset(cells, VISIBILITY_SEEN | VISIBILITY_EXPLORED, sizeof cells);
    GraphicsImage seen;
    drawFogged(platform, renderer, camera, document, &view, &seen);
    /* Then the east is out of sight but explored, and the south-west never seen. */
    for (uint32_t y = 0; y < MAP_EDGE; y++) {
        for (uint32_t x = 0; x < MAP_EDGE; x++) {
            cells[y * MAP_EDGE + x] = x >= 20              ? VISIBILITY_EXPLORED
                                      : (x < 10 && y < 10) ? 0
                                                           : VISIBILITY_SEEN | VISIBILITY_EXPLORED;
        }
    }
    GraphicsImage fogged;
    drawFogged(platform, renderer, camera, document, &view, &fogged);
    ScreenPoint never = cameraToScreen(camera, 4.5F, 4.5F, 0.0F);
    CHECK(brightnessAt(&fogged, never) == 0);
    ScreenPoint dimmed = cameraToScreen(camera, 25.5F, 5.5F, 0.0F);
    CHECK(brightnessAt(&fogged, dimmed) > 0 &&
          brightnessAt(&fogged, dimmed) * 3 < brightnessAt(open, dimmed) * 2);
    /* The yard is drawn where it was seen, dimmed; the tank is not drawn. */
    ScreenPoint yardMiddle = cameraToScreen(camera, 30.5F, 30.5F, 0.3F);
    const uint8_t* yardSeen = pixelAt(&seen, yardMiddle);
    const uint8_t* yardRemembered = pixelAt(&fogged, yardMiddle);
    CHECK(yardSeen[0] > yardSeen[2] + 40 && yardRemembered[0] > yardRemembered[2] + 20);
    /* Without the tank the fogged picture is the same where it stands. */
    ScreenPoint tankPlace = cameraToScreen(camera, 34.5F, 20.5F, 0.3F);
    CHECK(brightnessAt(&seen, tankPlace) != brightnessAt(open, tankPlace));
    CHECK(editorRemoveUnitNear(document, 34.5F, 20.5F, 0.5F));
    GraphicsImage withoutTank;
    drawFogged(platform, renderer, camera, document, &view, &withoutTank);
    CHECK(brightnessAt(&fogged, tankPlace) == brightnessAt(&withoutTank, tankPlace));
    graphicsFreeImage(&withoutTank);
    graphicsFreeImage(&seen);
    graphicsFreeImage(&fogged);
}

/* Returns how far the colours of two pictures differ at a point, over the three channels. */
static int colourDifference(const GraphicsImage* first, const GraphicsImage* second,
                            ScreenPoint point) {
    const uint8_t* one = pixelAt(first, point);
    const uint8_t* other = pixelAt(second, point);
    return abs(one[0] - other[0]) + abs(one[1] - other[1]) + abs(one[2] - other[2]);
}

/*
 * A road laid through three points with a bend between them covers the
 * ground all along its curve, without gaps, through the bend and between
 * the points, and leaves the ground inside the bend alone.
 */
static void testRoad(Platform* platform, Renderer* renderer, const Camera* camera,
                     EditorDocument* document, const GraphicsImage* ground) {
    editorBeginStroke(document);
    CHECK(editorBeginRoad(document, "road", 22.0F, 4.0F, 1.0F));
    CHECK(editorExtendRoad(document, 28.0F, 10.0F, 2.0F));
    (void)editorExtendRoad(document, 34.0F, 4.0F, 2.0F);
    editorFinishRoad(document);
    editorEndStroke(document);
    CHECK(document->map.roadCount == 1 && document->map.roads[0].pointCount >= 3);
    GraphicsImage road;
    drawInto(platform, renderer, camera, document, false, &road);
    CurvePoint points[3] = {{22.0F, 4.0F}, {28.0F, 10.0F}, {34.0F, 4.0F}};
    CurvePoint samples[256];
    uint32_t count = roadCurveSample(points, 3, 0.25F, samples, 256);
    /*
     * A gap would leave a pixel exactly as the ground was. Where the earth
     * of the grass resembles the road's the change is small, so most of the
     * curve, not all of it, must change clearly.
     */
    uint32_t changed = 0;
    uint32_t clearly = 0;
    for (uint32_t number = 2; number + 2 < count; number++) {
        ScreenPoint place = cameraToScreen(camera, samples[number].x, samples[number].y, 0.0F);
        int difference = colourDifference(&road, ground, place);
        changed += difference > 0 ? 1 : 0;
        clearly += difference > 30 ? 1 : 0;
    }
    CHECK(count > 60 && changed == count - 4 && clearly * 4 >= (count - 4) * 3);
    ScreenPoint inside = cameraToScreen(camera, 28.0F, 5.0F, 0.0F);
    CHECK(colourDifference(&road, ground, inside) == 0);
    graphicsFreeImage(&road);
    CHECK(editorUndo(document) && document->map.roadCount == 0);
}

int main(void) {
    GameDefinitions* definitions = malloc(sizeof *definitions);
    char error[512];
    CHECK(definitions != NULL &&
          definitionsLoad(PHANTOM_GAME_FOLDER, definitions, error, sizeof error));
    TerrainSet set;
    CHECK(definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), "highland", definitions, &set,
                                    error, sizeof error));
    EditorDocument document;
    CHECK(editorCreate(&document, definitions, &set, MAP_EDGE, MAP_EDGE, error, sizeof error));

    Camera camera;
    cameraCreate(&camera, &definitions->view, MAP_EDGE, MAP_EDGE);
    float width = 0.0F;
    float height = 0.0F;
    cameraMapExtent(&camera, &width, &height);
    cameraSetViewSize(&camera, width, height);
    Platform* platform = platformCreateOffscreen((int)width, (int)height);
    if (platform == NULL) {
        puts("editorRenderTest skipped: no graphics card");
        return SKIPPED;
    }
    Renderer* refreshed = rendererCreate(platform, definitions, &definitions->view, &document.map,
                                         &set, testContent(PHANTOM_GAME_FOLDER));
    CHECK(refreshed != NULL);
    EditorRegion region;
    (void)editorTakeTerrainChange(&document, &region);
    GraphicsImage before;
    drawInto(platform, refreshed, &camera, &document, false, &before);

    /* Dark rock goes into the middle, ore beside it, and a tank onto the open ground. */
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 2, 20.0F, 20.0F, 4.0F, 1.0F);
    editorPaintResource(&document, 0, 800, 30.0F, 30.0F, 2.0F);
    editorRaiseHeights(&document, 10.0F, 30.0F, 5.0F, 3.0F);
    editorEndStroke(&document);
    uint16_t tank = (uint16_t)definitionsFindEntityType(definitions, "tank");
    CHECK(editorPlaceUnit(&document, 0, tank, 8.5F, 8.5F, 0));
    CHECK(editorTakeTerrainChange(&document, &region));
    GraphicsCellRegion cells = {region.left, region.bottom, region.width, region.height};
    CHECK(rendererRefreshTerrain(refreshed, &document.map, cells));
    GraphicsImage after;
    drawInto(platform, refreshed, &camera, &document, false, &after);

    Renderer* fresh = rendererCreate(platform, definitions, &definitions->view, &document.map, &set,
                                     testContent(PHANTOM_GAME_FOLDER));
    CHECK(fresh != NULL);
    GraphicsImage expected;
    drawInto(platform, fresh, &camera, &document, false, &expected);
    CHECK(after.width == expected.width && after.height == expected.height);
    CHECK(memcmp(after.pixels, expected.pixels, (size_t)after.width * after.height * 4) == 0);

    ScreenPoint painted = cameraToScreen(&camera, 20.0F, 20.0F, 0.0F);
    CHECK(brightnessAt(&after, painted) < brightnessAt(&before, painted) / 2);
    ScreenPoint tankPlace = cameraToScreen(&camera, 8.5F, 8.5F, 0.0F);
    CHECK(brightnessAt(&after, tankPlace) != brightnessAt(&before, tankPlace));

    /* The same ground, flat before and on the hill after, differs only by its shading. */
    float litX = 8.0F;
    float litY = 32.0F;
    float shadedX = 12.0F;
    float shadedY = 28.0F;
    ScreenPoint litFlat = cameraToScreen(&camera, litX, litY, 0.0F);
    ScreenPoint litHill =
        cameraToScreen(&camera, litX, litY, editorHeightAt(&document, litX, litY));
    ScreenPoint shadedFlat = cameraToScreen(&camera, shadedX, shadedY, 0.0F);
    ScreenPoint shadedHill =
        cameraToScreen(&camera, shadedX, shadedY, editorHeightAt(&document, shadedX, shadedY));
    CHECK(brightnessAt(&after, litHill) > brightnessAt(&before, litFlat) + 15);
    CHECK(brightnessAt(&after, shadedHill) + 15 < brightnessAt(&before, shadedFlat));
    /* A crater and a decal of an unknown kind, laid straight into the map. */
    GameMap* map = &document.map;
    int32_t crater = mapKindOf(map->decalKinds, &map->decalKindCount, "crater");
    int32_t unknown = mapKindOf(map->decalKinds, &map->decalKindCount, "lava");
    map->decals[0] = (MapLook){
        .kind = (uint8_t)crater, .x = 30 * FIXED_ONE, .y = 18 * FIXED_ONE, .scale = FIXED_ONE};
    map->decals[1] = (MapLook){
        .kind = (uint8_t)unknown, .x = 5 * FIXED_ONE, .y = 5 * FIXED_ONE, .scale = FIXED_ONE};
    int32_t road = mapKindOf(map->decalKinds, &map->decalKindCount, "road");
    map->decals[2] = (MapLook){
        .kind = (uint8_t)road, .x = 30 * FIXED_ONE, .y = 8 * FIXED_ONE, .scale = 2 * FIXED_ONE};
    map->decalCount = 3;
    GraphicsImage decals;
    drawInto(platform, fresh, &camera, &document, false, &decals);
    /* The road's edge, where its alpha fades, is no brighter than the road or the ground. */
    for (int step = 0; step < 16; step++) {
        float across = 8.0F + 1.4F + 0.04F * (float)step;
        ScreenPoint place = cameraToScreen(&camera, 30.0F, across, 0.0F);
        int ground = brightnessAt(&after, place);
        int middle = brightnessAt(&decals, cameraToScreen(&camera, 30.0F, 8.0F, 0.0F));
        CHECK(brightnessAt(&decals, place) <= (ground > middle ? ground : middle) + 12);
    }
    ScreenPoint craterMiddle = cameraToScreen(&camera, 30.0F, 18.0F, 0.0F);
    CHECK(brightnessAt(&decals, craterMiddle) * 2 < brightnessAt(&after, craterMiddle));
    ScreenPoint unknownPlace = cameraToScreen(&camera, 5.0F, 5.0F, 0.0F);
    CHECK(brightnessAt(&decals, unknownPlace) == brightnessAt(&after, unknownPlace));
    graphicsFreeImage(&decals);
    map->decalCount = 0;
    testRoad(platform, fresh, &camera, &document, &after);

    CHECK(editorPlaceProp(&document, "rock", 24.0F, 8.0F, 0, 1.0F));
    CHECK(editorPlaceProp(&document, "statue", 14.0F, 8.0F, 0, 1.0F));
    GraphicsImage props;
    drawInto(platform, fresh, &camera, &document, false, &props);
    const uint8_t* rock = pixelAt(&props, cameraToScreen(&camera, 24.0F, 8.0F, 0.4F));
    const uint8_t* grass = pixelAt(&after, cameraToScreen(&camera, 24.0F, 8.0F, 0.4F));
    /* The olive grass is far from grey, while the stone is nearly grey. */
    CHECK(grass[0] > grass[2] + 40 && abs(rock[0] - rock[2]) < 20);
    ScreenPoint statuePlace = cameraToScreen(&camera, 14.0F, 8.0F, 0.0F);
    CHECK(brightnessAt(&props, statuePlace) == brightnessAt(&after, statuePlace));
    graphicsFreeImage(&props);
    map->propCount = 0;

    editorSceneSnapshot(&document, &snapshot);
    snapshot.projectileCount = 1;
    snapshot.projectiles[0] =
        (ProjectileView){.serial = 1, .position = {32 * FIXED_ONE, 12 * FIXED_ONE, FIXED_ONE}};
    RenderOverlay noOverlay = {0};
    RenderScene flying = {definitions, &document.map, &snapshot, &snapshot, 1.0F,
                          &noOverlay,  NULL,          NULL,      NULL,      -1};
    renderFrame(fresh, &camera, &flying);
    GraphicsImage shell;
    CHECK(graphicsReadFrame(platform, &shell));
    ScreenPoint shellPlace = cameraToScreen(&camera, 32.0F, 12.0F, 1.0F);
    CHECK(brightnessAt(&shell, shellPlace) > brightnessAt(&after, shellPlace) + 150);
    graphicsFreeImage(&shell);
    testFog(platform, fresh, &camera, &document, &after);
    GraphicsImage classes;
    drawInto(platform, fresh, &camera, &document, true, &classes);
    const uint8_t* cliffTint = pixelAt(&classes, painted);
    const uint8_t* cliffPlain = pixelAt(&after, painted);
    CHECK(cliffTint[0] > cliffPlain[0] + 30 && cliffTint[0] > cliffTint[1] + 40);
    const uint8_t* groundTint = pixelAt(&classes, cameraToScreen(&camera, 32.5F, 12.5F, 0.0F));
    CHECK(groundTint[1] > groundTint[0] && groundTint[1] > groundTint[2]);
    graphicsFreeImage(&classes);
    graphicsFreeImage(&before);
    graphicsFreeImage(&after);
    graphicsFreeImage(&expected);
    rendererDestroy(fresh);
    rendererDestroy(refreshed);
    platformDestroy(platform);
    editorClose(&document);
    free(definitions);
    puts("editorRenderTest passed");
    return 0;
}

/*
 * Drives the map editor's library without a window. Painting a material
 * must keep every sample's weights adding up to full and give the cells
 * the class of their strongest material; painting classes and resources
 * must change only the cells inside the brush. A stroke across several
 * tiles must undo and redo as one step, back to the same bytes; units,
 * areas and players must undo too; decals and props must be laid and
 * removed, a road laid in pieces during a stroke must undo as one step; the history must forget its
 * oldest steps past its limit; and a saved map must load back as it was edited.
 */

#include "check.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapPackage.h"
#include "strategy/editor/editorDocument.h"
#include "testContent.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* const PACKAGE = PHANTOM_TEST_OUTPUT "/edited.phx";

enum {
    MAP_EDGE = 70,
    FULL_WEIGHT = 255,
};

/* The definitions and terrain set every test shares, loaded once. */
typedef struct TestGame {
    GameDefinitions* definitions;
    TerrainSet set;
} TestGame;

static TestGame loadGame(void) {
    TestGame game = {.definitions = malloc(sizeof(GameDefinitions))};
    char error[512];
    CHECK(game.definitions != NULL &&
          definitionsLoad(PHANTOM_GAME_FOLDER, game.definitions, error, sizeof error));
    bool loaded = definitionsLoadTerrainSet(testContent(PHANTOM_GAME_FOLDER), "highland",
                                            game.definitions, &game.set, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    return game;
}

static void createDocument(const TestGame* game, EditorDocument* document) {
    char error[512];
    CHECK(editorCreate(document, game->definitions, &game->set, MAP_EDGE, MAP_EDGE, error,
                       sizeof error));
}

static uint8_t classAt(const EditorDocument* document, uint32_t x, uint32_t y) {
    return document->map.terrain[(size_t)y * document->map.width + x];
}

/* Copies the cells and weights of the map, to compare them after undo and redo. */
typedef struct Snapshot {
    Fixed* heights;
    size_t cornerCount;
    uint8_t* terrain;
    uint16_t* amounts;
    uint8_t* weights;
    size_t cellCount;
    size_t weightBytes;
} Snapshot;

static Snapshot takeSnapshot(const EditorDocument* document) {
    const GameMap* map = &document->map;
    size_t perCell = map->weightsPerCell;
    Snapshot snapshot = {
        .cellCount = (size_t)map->width * map->height,
        .weightBytes = (size_t)map->width * map->height * perCell * perCell * 4 * map->weightLayers,
    };
    CHECK(snapshot.cellCount > 0 && snapshot.weightBytes > 0);
    snapshot.cornerCount = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    snapshot.heights = malloc(snapshot.cornerCount * sizeof(Fixed));
    CHECK(snapshot.heights != NULL);
    memcpy(snapshot.heights, map->cornerHeights, snapshot.cornerCount * sizeof(Fixed));
    snapshot.terrain = malloc(snapshot.cellCount);
    snapshot.amounts = malloc(snapshot.cellCount * sizeof(uint16_t));
    snapshot.weights = malloc(snapshot.weightBytes);
    CHECK(snapshot.terrain != NULL && snapshot.amounts != NULL && snapshot.weights != NULL);
    memcpy(snapshot.terrain, map->terrain, snapshot.cellCount);
    memcpy(snapshot.amounts, map->resourceAmounts, snapshot.cellCount * sizeof(uint16_t));
    memcpy(snapshot.weights, map->weights, snapshot.weightBytes);
    return snapshot;
}

static bool sameAsSnapshot(const EditorDocument* document, const Snapshot* snapshot) {
    const GameMap* map = &document->map;
    return memcmp(snapshot->heights, map->cornerHeights, snapshot->cornerCount * sizeof(Fixed)) ==
               0 &&
           memcmp(snapshot->terrain, map->terrain, snapshot->cellCount) == 0 &&
           memcmp(snapshot->amounts, map->resourceAmounts,
                  snapshot->cellCount * sizeof(uint16_t)) == 0 &&
           memcmp(snapshot->weights, map->weights, snapshot->weightBytes) == 0;
}

static void releaseSnapshot(Snapshot* snapshot) {
    free(snapshot->heights);
    free(snapshot->terrain);
    free(snapshot->amounts);
    free(snapshot->weights);
}

/* Every sample's weights over every layer must add up to full. */
static void checkWeightsAddUp(const EditorDocument* document) {
    const GameMap* map = &document->map;
    size_t samples = (size_t)map->width * map->height * map->weightsPerCell * map->weightsPerCell;
    size_t layerBytes = samples * 4;
    for (size_t sample = 0; sample < samples; sample++) {
        uint32_t total = 0;
        for (uint32_t layer = 0; layer < map->weightLayers; layer++) {
            for (uint32_t part = 0; part < 4; part++) {
                total += map->weights[layer * layerBytes + sample * 4 + part];
            }
        }
        CHECK(total == FULL_WEIGHT);
    }
}

static void testPaintMaterial(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    CHECK(classAt(&document, 30, 30) == game->set.materials[0].terrainClass);
    EditorRegion region;
    CHECK(editorTakeTerrainChange(&document, &region) && region.width == MAP_EDGE &&
          region.height == MAP_EDGE);
    CHECK(!editorTakeTerrainChange(&document, &region));

    /* The stones stand for rock: a full stroke turns the middle into rock, the far cells stay. */
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 1, 30.0F, 30.0F, 5.0F, 1.0F);
    editorEndStroke(&document);
    checkWeightsAddUp(&document);
    CHECK(classAt(&document, 30, 30) == game->set.materials[1].terrainClass);
    CHECK(classAt(&document, 40, 30) == game->set.materials[0].terrainClass);
    CHECK(document.modified && editorTakeTerrainChange(&document, &region));
    CHECK(region.left == 25 && region.bottom == 25 && region.width == 11 && region.height == 11);

    /* A brush hanging over the edge paints what lies inside, and one outside changes nothing. */
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 2, 0.0F, 0.0F, 4.0F, 1.0F);
    editorEndStroke(&document);
    checkWeightsAddUp(&document);
    CHECK(classAt(&document, 0, 0) == game->set.materials[2].terrainClass);
    Snapshot before = takeSnapshot(&document);
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 2, -20.0F, 30.0F, 4.0F, 1.0F);
    editorEndStroke(&document);
    CHECK(sameAsSnapshot(&document, &before));
    releaseSnapshot(&before);

    /* Without the class following, the weights change and the classes stay. */
    document.classFollowsPaint = false;
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 1, 50.0F, 50.0F, 4.0F, 1.0F);
    editorEndStroke(&document);
    CHECK(classAt(&document, 50, 50) == game->set.materials[0].terrainClass);
    editorClose(&document);
}

static void testPaintClassAndResource(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    uint8_t cliff = (uint8_t)definitionsFindTerrainClass(game->definitions, "cliff");
    Snapshot before = takeSnapshot(&document);
    editorBeginStroke(&document);
    editorPaintClass(&document, cliff, 20.5F, 20.5F, 2.0F);
    editorEndStroke(&document);
    CHECK(classAt(&document, 20, 20) == cliff && classAt(&document, 22, 20) == cliff);
    CHECK(classAt(&document, 23, 20) != cliff && classAt(&document, 22, 22) != cliff);
    /* Painting a class leaves the look of the cells alone. */
    CHECK(memcmp(before.weights, document.map.weights, before.weightBytes) == 0);
    releaseSnapshot(&before);

    editorBeginStroke(&document);
    editorPaintResource(&document, 0, 400, 40.5F, 40.5F, 1.0F);
    editorEndStroke(&document);
    CHECK(document.map.fieldCount == 5);
    CHECK(document.map.resourceAmounts[(size_t)40 * MAP_EDGE + 41] == 400);
    editorBeginStroke(&document);
    editorPaintResource(&document, 0, 0, 40.5F, 40.5F, 0.5F);
    editorEndStroke(&document);
    CHECK(document.map.fieldCount == 4);
    CHECK(mapFieldOfCell(&document.map, (uint32_t)40 * MAP_EDGE + 41) >= 0);
    CHECK(editorUndo(&document) && document.map.fieldCount == 5);
    editorClose(&document);
}

static Fixed cornerHeight(const EditorDocument* document, uint32_t x, uint32_t y) {
    return document->map.cornerHeights[(size_t)y * (document->map.width + 1) + x];
}

/*
 * Raising lifts the middle by the amount and leaves the ground beyond the
 * radius; smoothing lowers a peak, flattening brings ground to a height,
 * heights stay within the limit, and undo gives back every corner, those
 * on the map's far edges included.
 */
static void testHeights(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    Snapshot start = takeSnapshot(&document);
    editorBeginStroke(&document);
    editorRaiseHeights(&document, 20.0F, 20.0F, 4.0F, 2.0F);
    editorEndStroke(&document);
    CHECK(cornerHeight(&document, 20, 20) == 2 * FIXED_ONE);
    CHECK(cornerHeight(&document, 22, 20) > 0 && cornerHeight(&document, 22, 20) < FIXED_ONE * 2);
    CHECK(cornerHeight(&document, 24, 20) == 0 && cornerHeight(&document, 30, 30) == 0);
    CHECK(fabsf(editorHeightAt(&document, 20.0F, 20.0F) - 2.0F) < 0.001F);
    EditorRegion region;
    CHECK(editorTakeTerrainChange(&document, &region));
    CHECK(region.left <= 16 && region.left + region.width >= 24);

    editorBeginStroke(&document);
    editorSmoothHeights(&document, 20.0F, 20.0F, 2.0F, 1.0F);
    editorEndStroke(&document);
    Fixed smoothed = cornerHeight(&document, 20, 20);
    CHECK(smoothed < 2 * FIXED_ONE && smoothed > FIXED_ONE);

    editorBeginStroke(&document);
    editorFlattenHeights(&document, 20.0F, 20.0F, 3.0F, -1.0F, 1.0F);
    editorEndStroke(&document);
    CHECK(cornerHeight(&document, 20, 20) == -FIXED_ONE);

    /* The far corner of the map belongs to the last tile, and undo restores it. */
    editorBeginStroke(&document);
    for (int dab = 0; dab < 40; dab++) {
        editorRaiseHeights(&document, (float)MAP_EDGE, (float)MAP_EDGE, 3.0F, 4.0F);
    }
    editorEndStroke(&document);
    CHECK(cornerHeight(&document, MAP_EDGE, MAP_EDGE) == EDITOR_HEIGHT_LIMIT * FIXED_ONE);
    while (editorUndo(&document)) {
    }
    CHECK(sameAsSnapshot(&document, &start));
    releaseSnapshot(&start);
    editorClose(&document);
}

static void testLooks(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    GameMap* map = &document.map;
    CHECK(editorPlaceDecal(&document, "crater", 10.0F, 12.0F, 0, 1.0F));
    CHECK(!editorPlaceDecal(&document, "lava", 10.0F, 12.0F, 0, 1.0F));
    CHECK(!editorPlaceDecal(&document, "crater", -3.0F, 12.0F, 0, 1.0F));
    CHECK(!editorPlaceDecal(&document, "crater", 3.0F, 12.0F, 0, 0.0F));
    CHECK(map->decalCount == 1 && strcmp(map->decalKinds[map->decals[0].kind], "crater") == 0);
    CHECK(map->decals[0].x == 10 * FIXED_ONE && map->decals[0].scale == FIXED_ONE);

    /* A road dragged as a stroke lays several pieces and undoes as one step. */
    editorBeginStroke(&document);
    for (int piece = 0; piece < 5; piece++) {
        CHECK(editorPlaceDecal(&document, "road", 20.0F + 2.0F * (float)piece, 30.0F, 0, 1.0F));
    }
    editorPaintMaterial(&document, 1, 24.0F, 30.0F, 2.0F, 1.0F);
    editorEndStroke(&document);
    CHECK(map->decalCount == 6 && map->decalKindCount == 2);
    CHECK(editorUndo(&document) && map->decalCount == 1 && map->decalKindCount == 1);
    CHECK(editorRedo(&document) && map->decalCount == 6);

    /* The latest decal near the place is removed, which is the one drawn on top. */
    CHECK(editorPlaceDecal(&document, "tracks", 10.5F, 12.0F, 100, 2.0F));
    CHECK(editorRemoveDecalNear(&document, 10.2F, 12.0F, 1.0F));
    CHECK(map->decalCount == 6 && strcmp(map->decalKinds[map->decals[0].kind], "crater") == 0);
    CHECK(!editorRemoveDecalNear(&document, 60.0F, 60.0F, 1.0F));

    CHECK(editorPlaceProp(&document, "rock", 5.0F, 5.0F, 16384, 1.5F));
    CHECK(editorPlaceProp(&document, "wreck", 40.0F, 40.0F, 0, 1.0F));
    CHECK(!editorPlaceProp(&document, "", 5.0F, 5.0F, 0, 1.0F));
    CHECK(map->propCount == 2 && map->props[0].angle == 16384);
    CHECK(editorRemovePropNear(&document, 5.5F, 5.0F, 1.0F) && map->propCount == 1);
    CHECK(editorUndo(&document) && map->propCount == 2);

    char error[512];
    CHECK(editorSave(&document, PACKAGE, NULL, error, sizeof error));
    GameMap loaded;
    CHECK(mapPackageLoad(PACKAGE, game->definitions, &loaded, error, sizeof error));
    CHECK(loaded.decalCount == map->decalCount && loaded.propCount == map->propCount);
    CHECK(strcmp(loaded.propKinds[loaded.props[1].kind], "wreck") == 0);
    mapRelease(&loaded);
    editorClose(&document);
}

/*
 * A road dragged as a stroke keeps a point every spacing along the way of
 * the mouse, with its end where the mouse let go; it undoes as one step,
 * goes into the package, and is removed by a click near its curve. A
 * click without a drag leaves no road, and a kind that the terrain set
 * lacks lays none.
 */
static void testRoads(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    GameMap* map = &document.map;
    CHECK(!editorBeginRoad(&document, "lava", 5.0F, 5.0F, 1.0F));
    CHECK(!editorBeginRoad(&document, "road", -1.0F, 5.0F, 1.0F));

    editorBeginStroke(&document);
    CHECK(editorBeginRoad(&document, "road", 5.0F, 10.0F, 1.0F));
    int grown = 0;
    for (int step = 1; step <= 20; step++) {
        float x = 5.0F + (float)step * 0.5F;
        grown += editorExtendRoad(&document, x, 10.0F + sinf(x / 3.0F) * 4.0F, 2.0F) ? 1 : 0;
    }
    editorFinishRoad(&document);
    editorEndStroke(&document);
    CHECK(map->roadCount == 1 && strcmp(map->roadKinds[map->roads[0].kind], "road") == 0);
    CHECK(grown >= 3 && map->roads[0].pointCount == (uint32_t)grown + 2);
    const MapPoint* end = &map->roadPoints[map->roads[0].pointCount - 1];
    CHECK(end->x == 15 * FIXED_ONE);
    CHECK(editorUndo(&document) && map->roadCount == 0 && map->roadPointCount == 0);
    CHECK(editorRedo(&document) && map->roadCount == 1);

    /* A click alone lays nothing. */
    editorBeginStroke(&document);
    CHECK(editorBeginRoad(&document, "tracks", 30.0F, 30.0F, 1.0F));
    editorFinishRoad(&document);
    editorEndStroke(&document);
    CHECK(map->roadCount == 1);

    char error[512];
    CHECK(editorSave(&document, PACKAGE, NULL, error, sizeof error));
    GameMap loaded;
    CHECK(mapPackageLoad(PACKAGE, game->definitions, &loaded, error, sizeof error));
    CHECK(loaded.roadCount == 1 && loaded.roadPointCount == map->roadPointCount);
    mapRelease(&loaded);

    /* A click far from the road removes nothing; one on the way it was dragged removes it. */
    CHECK(!editorRemoveRoadNear(&document, 10.0F, 25.0F, 1.0F));
    CHECK(editorRemoveRoadNear(&document, 10.0F, 10.0F + sinf(10.0F / 3.0F) * 4.0F, 0.6F));
    CHECK(map->roadCount == 0 && map->roadPointCount == 0);
    CHECK(editorUndo(&document) && map->roadCount == 1);
    editorClose(&document);
}

/*
 * A road of about 1500 cells, back and forth across a map of the largest
 * width, is found near its far end too, where the search once stopped
 * after the first thousand cells.
 */
static void testLongRoad(const TestGame* game) {
    EditorDocument document;
    char error[512];
    CHECK(editorCreate(&document, game->definitions, &game->set, 512, 64, error, sizeof error));
    editorBeginStroke(&document);
    CHECK(editorBeginRoad(&document, "road", 5.0F, 10.0F, 1.0F));
    /* Right along row 10, up to row 20, back left, up to row 30 and right again. */
    static const int corners[][2] = {{500, 10}, {500, 20}, {5, 20}, {5, 30}, {500, 30}};
    int x = 5;
    int y = 10;
    for (size_t corner = 0; corner < sizeof corners / sizeof corners[0]; corner++) {
        while (x != corners[corner][0] || y != corners[corner][1]) {
            x += x < corners[corner][0] ? 1 : (x > corners[corner][0] ? -1 : 0);
            y += y < corners[corner][1] ? 1 : (y > corners[corner][1] ? -1 : 0);
            (void)editorExtendRoad(&document, (float)x, (float)y, 2.0F);
        }
    }
    editorFinishRoad(&document);
    editorEndStroke(&document);
    CHECK(document.map.roadCount == 1);
    CHECK(!editorRemoveRoadNear(&document, 400.0F, 45.0F, 1.0F));
    CHECK(editorRemoveRoadNear(&document, 400.0F, 30.0F, 1.0F));
    CHECK(document.map.roadCount == 0);
    editorClose(&document);
}

/* A stroke whose brushes cross several tiles is one step, and undo gives back the same bytes. */
static void testUndoRedo(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    Snapshot start = takeSnapshot(&document);
    editorBeginStroke(&document);
    for (int step = 0; step < 40; step++) {
        float x = 5.0F + 1.5F * (float)step;
        editorPaintMaterial(&document, 1, x, 0.5F * x + 8.0F, 3.0F, 0.4F);
        editorPaintResource(&document, 0, 300, x, 0.5F * x + 8.0F, 1.0F);
    }
    editorEndStroke(&document);
    checkWeightsAddUp(&document);
    Snapshot painted = takeSnapshot(&document);
    uint32_t fieldsPainted = document.map.fieldCount;
    CHECK(!sameAsSnapshot(&document, &start) && fieldsPainted > 0);
    size_t oneStroke = editorHistoryBytes(&document);
    CHECK(oneStroke > 0);

    EditorRegion region;
    (void)editorTakeTerrainChange(&document, &region);
    CHECK(editorUndo(&document) && sameAsSnapshot(&document, &start));
    CHECK(editorTakeTerrainChange(&document, &region) && region.left % EDITOR_TILE_EDGE == 0 &&
          region.bottom % EDITOR_TILE_EDGE == 0);
    CHECK(document.map.fieldCount == 0 && !editorUndo(&document));
    CHECK(editorRedo(&document) && sameAsSnapshot(&document, &painted));
    CHECK(document.map.fieldCount == fieldsPainted && !editorRedo(&document));

    /* A new step after an undo drops the step that could have been redone. */
    CHECK(editorUndo(&document));
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 2, 10.0F, 10.0F, 2.0F, 1.0F);
    editorEndStroke(&document);
    CHECK(!editorRedo(&document) && editorHistoryBytes(&document) < oneStroke);

    /* A stroke that changes nothing leaves no step, even when its brush touched cells. */
    size_t bytes = editorHistoryBytes(&document);
    editorBeginStroke(&document);
    editorEndStroke(&document);
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 2, 10.0F, 10.0F, 0.3F, 1.0F);
    editorEndStroke(&document);
    CHECK(editorHistoryBytes(&document) == bytes);
    CHECK(editorUndo(&document) && !editorUndo(&document));
    releaseSnapshot(&start);
    releaseSnapshot(&painted);
    editorClose(&document);
}

static void testDescription(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    uint16_t tank = (uint16_t)definitionsFindEntityType(game->definitions, "tank");
    uint16_t yard = (uint16_t)definitionsFindEntityType(game->definitions, "constructionYard");
    CHECK(editorPlaceUnit(&document, 0, tank, 10.3F, 12.7F, 16384));
    CHECK(document.map.units[0].facing == 16384);
    CHECK(editorPlaceUnit(&document, 1, yard, 30.2F, 30.9F, 0));
    const MapUnit* building = &document.map.units[1];
    /* The construction yard's footprint lands on whole cells. */
    const EntityDefinition* yardType = &game->definitions->entityTypes[yard];
    Fixed halfWidth = (Fixed)yardType->building.width * FIXED_ONE / 2;
    CHECK((building->x - halfWidth) % FIXED_ONE == 0);
    CHECK(!editorPlaceUnit(&document, 5, tank, 10.0F, 10.0F, 0));
    CHECK(!editorPlaceUnit(&document, 0, yard, 0.2F, 0.2F, 0));
    CHECK(document.map.unitCount == 2);

    CHECK(editorSetArea(&document, "pass", 5, 6, 10, 4));
    CHECK(editorSetArea(&document, "pass", 7, 6, 10, 4) && document.map.areaCount == 1);
    CHECK(!editorSetArea(&document, "wide", 60, 0, 20, 4) &&
          !editorSetArea(&document, "", 0, 0, 1, 1));
    CHECK(editorUndo(&document) && document.map.areas[0].x == 5);
    CHECK(editorRedo(&document) && document.map.areas[0].x == 7);

    editorSetTitle(&document, "Edited");
    CHECK(editorAddPlayer(&document, "Green", 60, 200, 80) && document.map.playerCount == 3);
    CHECK(editorPlaceUnit(&document, 2, tank, 50.0F, 50.0F, 0));
    CHECK(editorRemoveLastPlayer(&document));
    CHECK(document.map.playerCount == 2 && document.map.unitCount == 2);
    CHECK(editorUndo(&document) && document.map.playerCount == 3 && document.map.unitCount == 3);
    CHECK(editorUndo(&document) && editorUndo(&document) && document.map.playerCount == 2);
    CHECK(editorUndo(&document) && strcmp(document.map.title, "New map") == 0);

    CHECK(editorRemoveUnitNear(&document, 10.0F, 13.0F, 1.0F) && document.map.unitCount == 1);
    CHECK(!editorRemoveUnitNear(&document, 60.0F, 60.0F, 1.0F));
    CHECK(editorSetPlayer(&document, 1, "Crimson", 200, 20, 40));
    CHECK(strcmp(document.map.players[1].name, "Crimson") == 0);
    CHECK(!editorSetPlayer(&document, 4, "Nobody", 0, 0, 0));
    editorClose(&document);
}

/* Past its limit the history forgets its oldest steps, but always keeps the newest. */
static void testHistoryLimit(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 1, 8.0F, 8.0F, 2.0F, 1.0F);
    editorEndStroke(&document);
    size_t oneStroke = editorHistoryBytes(&document);
    editorSetHistoryLimit(&document, oneStroke * 3);
    for (int stroke = 0; stroke < 10; stroke++) {
        editorBeginStroke(&document);
        editorPaintMaterial(&document, (uint32_t)stroke % 3, 8.0F, 8.0F, 2.0F, 1.0F);
        editorEndStroke(&document);
    }
    CHECK(editorHistoryBytes(&document) <= oneStroke * 3);
    int undone = 0;
    while (editorUndo(&document)) {
        undone++;
    }
    CHECK(undone == 3);

    /* A limit below a single step still keeps that step. */
    editorSetHistoryLimit(&document, 1);
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 2, 40.0F, 40.0F, 2.0F, 1.0F);
    editorEndStroke(&document);
    CHECK(editorUndo(&document) && !editorUndo(&document));
    editorClose(&document);
}

static void testSave(const TestGame* game) {
    EditorDocument document;
    createDocument(game, &document);
    uint16_t tank = (uint16_t)definitionsFindEntityType(game->definitions, "tank");
    editorBeginStroke(&document);
    editorPaintMaterial(&document, 1, 20.0F, 20.0F, 6.0F, 0.7F);
    editorPaintResource(&document, 0, 900, 50.0F, 20.0F, 3.0F);
    editorRaiseHeights(&document, 40.0F, 40.0F, 5.0F, 1.75F);
    editorEndStroke(&document);
    CHECK(editorPlaceUnit(&document, 1, tank, 33.25F, 41.5F, 8192));
    CHECK(editorSetArea(&document, "landing", 2, 3, 8, 9));
    editorSetTitle(&document, "Saved from the editor");
    char error[512];
    bool saved = editorSave(&document, PACKAGE, "-- no mission yet\n", error, sizeof error);
    if (!saved) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(saved && !document.modified);

    GameMap loaded;
    CHECK(mapPackageLoad(PACKAGE, game->definitions, &loaded, error, sizeof error));
    const GameMap* edited = &document.map;
    size_t cellCount = (size_t)edited->width * edited->height;
    CHECK(strcmp(loaded.title, "Saved from the editor") == 0);
    CHECK(strcmp(loaded.terrainSet, "highland") == 0);
    CHECK(loaded.unitCount == 1 && loaded.units[0].x == edited->units[0].x &&
          loaded.units[0].y == edited->units[0].y && loaded.units[0].facing == 8192);
    CHECK(loaded.areaCount == 1 && strcmp(loaded.areas[0].name, "landing") == 0);
    CHECK(memcmp(loaded.terrain, edited->terrain, cellCount) == 0);
    CHECK(memcmp(loaded.resourceAmounts, edited->resourceAmounts, cellCount * 2) == 0);
    CHECK(loaded.weights != NULL && loaded.weightLayers == edited->weightLayers);
    CHECK(memcmp(loaded.weights, edited->weights,
                 cellCount * edited->weightsPerCell * edited->weightsPerCell * 4 *
                     edited->weightLayers) == 0);
    CHECK(memcmp(loaded.cornerHeights, edited->cornerHeights,
                 ((size_t)edited->width + 1) * ((size_t)edited->height + 1) * sizeof(Fixed)) == 0);
    CHECK(mapHash(&loaded) == mapHash(edited));
    char* mission = mapPackageReadFile(PACKAGE, "mission.lua");
    CHECK(mission != NULL && strcmp(mission, "-- no mission yet\n") == 0);
    free(mission);

    /* A loaded map can be adopted into a document and edited again. */
    EditorDocument reopened;
    CHECK(editorAdopt(&reopened, game->definitions, &game->set, &loaded, error, sizeof error));
    CHECK(!reopened.modified && reopened.map.unitCount == 1);
    editorClose(&reopened);
    editorClose(&document);
}

int main(void) {
    TestGame game = loadGame();
    testPaintMaterial(&game);
    testPaintClassAndResource(&game);
    testUndoRedo(&game);
    testDescription(&game);
    testHistoryLimit(&game);
    testHeights(&game);
    testLooks(&game);
    testRoads(&game);
    testLongRoad(&game);
    testSave(&game);
    free(game.definitions);
    puts("editorTest passed");
    return 0;
}

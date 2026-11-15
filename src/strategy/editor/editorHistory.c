#include "strategy/editor/editorInternal.h"

#include <stdlib.h>
#include <string.h>

/* The parts of a map that units, areas, players, decals, props and roads change, kept whole for
 * undo. */
typedef struct EditorDescription {
    char title[MAP_NAME_CAPACITY];
    uint32_t playerCount;
    MapPlayer players[MAP_MAX_PLAYERS];
    uint32_t unitCount;
    MapUnit units[MAP_MAX_START_UNITS];
    uint32_t areaCount;
    MapArea areas[MAP_MAX_AREAS];
    uint32_t decalKindCount;
    char decalKinds[MAP_MAX_LOOK_KINDS][DEFINITIONS_NAME_CAPACITY];
    uint32_t decalCount;
    MapLook decals[MAP_MAX_DECALS];
    uint32_t propKindCount;
    char propKinds[MAP_MAX_LOOK_KINDS][DEFINITIONS_NAME_CAPACITY];
    uint32_t propCount;
    MapLook props[MAP_MAX_PROPS];
    uint32_t roadKindCount;
    char roadKinds[MAP_MAX_LOOK_KINDS][DEFINITIONS_NAME_CAPACITY];
    uint32_t roadCount;
    MapRoad roads[MAP_MAX_ROADS];
    uint32_t roadPointCount;
    MapPoint roadPoints[MAP_MAX_ROAD_POINTS];
} EditorDescription;

/* The state of one tile before and after a stroke, packed as tilePack lays it out. */
typedef struct TileState {
    uint32_t tile;
    uint8_t* before;
    uint8_t* after;
} TileState;

typedef struct HistoryStep {
    uint32_t tileCount;
    uint32_t tileCapacity;
    TileState* tiles;
    EditorDescription* before;
    EditorDescription* after;
    size_t bytes;
} HistoryStep;

struct EditorHistory {
    HistoryStep* steps;
    uint32_t stepCount;
    uint32_t stepCapacity;
    /* The steps below this number are done; the ones from it on can be redone. */
    uint32_t doneCount;
    HistoryStep pending;
    bool stroking;
    /* One mark per tile, set when the pending stroke has kept the tile. */
    uint8_t* touched;
    uint32_t touchedCount;
    size_t bytes;
    /* The most bytes the history keeps before it forgets its oldest steps. */
    size_t limit;
};

uint32_t editorWeightWidth(const GameMap* map) {
    return map->width * map->weightsPerCell;
}

uint32_t editorWeightHeight(const GameMap* map) {
    return map->height * map->weightsPerCell;
}

size_t editorLayerBytes(const GameMap* map) {
    return (size_t)editorWeightWidth(map) * editorWeightHeight(map) * 4;
}

EditorHistory* editorHistoryCreate(void) {
    EditorHistory* history = calloc(1, sizeof(EditorHistory));
    if (history != NULL) {
        history->limit = EDITOR_HISTORY_BYTES;
    }
    return history;
}

void editorHistorySetLimit(EditorHistory* history, size_t bytes) {
    history->limit = bytes;
}

static void releaseStep(HistoryStep* step) {
    for (uint32_t number = 0; number < step->tileCount; number++) {
        free(step->tiles[number].before);
        free(step->tiles[number].after);
    }
    free(step->tiles);
    free(step->before);
    free(step->after);
    *step = (HistoryStep){0};
}

void editorHistoryDestroy(EditorHistory* history) {
    if (history == NULL) {
        return;
    }
    for (uint32_t number = 0; number < history->stepCount; number++) {
        releaseStep(&history->steps[number]);
    }
    releaseStep(&history->pending);
    free(history->steps);
    free(history->touched);
    free(history);
}

size_t editorHistorySize(const EditorHistory* history) {
    return history->bytes;
}

/* The cells of a tile, which the map's edges may cut short. */
typedef struct TileArea {
    uint32_t left;
    uint32_t bottom;
    uint32_t width;
    uint32_t height;
} TileArea;

static uint32_t tileColumns(const GameMap* map) {
    return (map->width + EDITOR_TILE_EDGE - 1) / EDITOR_TILE_EDGE;
}

static TileArea areaOfTile(const GameMap* map, uint32_t tile) {
    TileArea area = {(tile % tileColumns(map)) * EDITOR_TILE_EDGE,
                     (tile / tileColumns(map)) * EDITOR_TILE_EDGE, EDITOR_TILE_EDGE,
                     EDITOR_TILE_EDGE};
    area.width = area.left + area.width > map->width ? map->width - area.left : area.width;
    area.height = area.bottom + area.height > map->height ? map->height - area.bottom : area.height;
    return area;
}

/*
 * The corners a tile keeps: the south-western corner of each of its cells,
 * and at the map's eastern and northern edges the last column and row as
 * well, so every corner of the map belongs to exactly one tile, the tile
 * of the cell editorHistoryTouchCorner names.
 */
static TileArea cornersOfTile(const GameMap* map, TileArea area) {
    TileArea corners = area;
    corners.width += area.left + area.width == map->width;
    corners.height += area.bottom + area.height == map->height;
    return corners;
}

/*
 * The bytes of a packed tile: classes, resource types and amounts, then
 * the weight samples, then the corner heights that the tile keeps.
 */
static size_t tileBytes(const GameMap* map, TileArea area) {
    size_t cells = (size_t)area.width * area.height;
    size_t samples = cells * map->weightsPerCell * map->weightsPerCell;
    TileArea corners = cornersOfTile(map, area);
    size_t cornerBytes = (size_t)corners.width * corners.height * sizeof(Fixed);
    return cells * 4 + samples * 4 * map->weightLayers + cornerBytes;
}

/* Copies the corner heights that a tile keeps, in the direction asked, from the cursor on. */
static void copyCorners(GameMap* map, TileArea area, uint8_t* cursor, bool intoMap) {
    TileArea corners = cornersOfTile(map, area);
    size_t rowBytes = (size_t)corners.width * sizeof(Fixed);
    for (uint32_t row = corners.bottom; row < corners.bottom + corners.height; row++) {
        uint8_t* heights =
            (uint8_t*)(map->cornerHeights + (size_t)row * (map->width + 1) + corners.left);
        memcpy(intoMap ? heights : cursor, intoMap ? cursor : heights, rowBytes);
        cursor += rowBytes;
    }
}

/* Copies a tile's state between the map and a packed buffer, in the direction asked. */
static void copyTile(GameMap* map, TileArea area, uint8_t* packed, bool intoMap) {
    uint8_t* cursor = packed;
    for (uint32_t row = area.bottom; row < area.bottom + area.height; row++) {
        size_t cell = (size_t)row * map->width + area.left;
        uint8_t* parts[3] = {map->terrain + cell, map->resourceTypes + cell,
                             (uint8_t*)(map->resourceAmounts + cell)};
        size_t sizes[3] = {area.width, area.width, (size_t)area.width * 2};
        for (int part = 0; part < 3; part++) {
            memcpy(intoMap ? parts[part] : cursor, intoMap ? cursor : parts[part], sizes[part]);
            cursor += sizes[part];
        }
    }
    uint32_t perCell = map->weightsPerCell;
    size_t rowBytes = (size_t)area.width * perCell * 4;
    for (uint32_t layer = 0; map->weights != NULL && layer < map->weightLayers; layer++) {
        uint8_t* layerStart = map->weights + layer * editorLayerBytes(map);
        for (uint32_t sampleRow = area.bottom * perCell;
             sampleRow < (area.bottom + area.height) * perCell; sampleRow++) {
            uint8_t* samples =
                layerStart +
                ((size_t)sampleRow * editorWeightWidth(map) + (size_t)area.left * perCell) * 4;
            memcpy(intoMap ? samples : cursor, intoMap ? cursor : samples, rowBytes);
            cursor += rowBytes;
        }
    }
    copyCorners(map, area, cursor, intoMap);
}

static uint8_t* packTile(GameMap* map, uint32_t tile) {
    TileArea area = areaOfTile(map, tile);
    uint8_t* packed = malloc(tileBytes(map, area));
    if (packed != NULL) {
        copyTile(map, area, packed, false);
    }
    return packed;
}

void editorHistoryBeginStroke(EditorDocument* document) {
    EditorHistory* history = document->history;
    uint32_t tileCount = tileColumns(&document->map) *
                         ((document->map.height + EDITOR_TILE_EDGE - 1) / EDITOR_TILE_EDGE);
    if (history->touchedCount != tileCount) {
        free(history->touched);
        history->touched = calloc(tileCount, 1);
        history->touchedCount = history->touched != NULL ? tileCount : 0;
    }
    if (history->touched != NULL) {
        memset(history->touched, 0, tileCount);
    }
    history->stroking = true;
}

void editorHistoryTouchCell(EditorDocument* document, uint32_t x, uint32_t y) {
    EditorHistory* history = document->history;
    uint32_t tile = (y / EDITOR_TILE_EDGE) * tileColumns(&document->map) + x / EDITOR_TILE_EDGE;
    if (!history->stroking || tile >= history->touchedCount || history->touched[tile]) {
        return;
    }
    HistoryStep* step = &history->pending;
    if (step->tileCount == step->tileCapacity) {
        uint32_t capacity = step->tileCapacity > 0 ? step->tileCapacity * 2 : 16;
        TileState* grown = realloc(step->tiles, sizeof(TileState) * capacity);
        if (grown == NULL) {
            return;
        }
        step->tiles = grown;
        step->tileCapacity = capacity;
    }
    uint8_t* before = packTile(&document->map, tile);
    if (before == NULL) {
        return;
    }
    step->tiles[step->tileCount++] = (TileState){tile, before, NULL};
    history->touched[tile] = 1;
}

void editorHistoryTouchCorner(EditorDocument* document, uint32_t x, uint32_t y) {
    const GameMap* map = &document->map;
    editorHistoryTouchCell(document, x < map->width ? x : map->width - 1,
                           y < map->height ? y : map->height - 1);
}

/* Forgets the oldest done steps while the history holds more than its limit. */
static void forgetOldest(EditorHistory* history) {
    uint32_t forgotten = 0;
    while (history->bytes > history->limit && forgotten + 1 < history->doneCount) {
        history->bytes -= history->steps[forgotten].bytes;
        releaseStep(&history->steps[forgotten]);
        forgotten++;
    }
    if (forgotten > 0) {
        memmove(history->steps, history->steps + forgotten,
                sizeof(HistoryStep) * (history->stepCount - forgotten));
        history->stepCount -= forgotten;
        history->doneCount -= forgotten;
    }
}

/* Adds the pending step as the newest done step, dropping the steps that could be redone. */
static void commitPending(EditorHistory* history) {
    for (uint32_t number = history->doneCount; number < history->stepCount; number++) {
        history->bytes -= history->steps[number].bytes;
        releaseStep(&history->steps[number]);
    }
    history->stepCount = history->doneCount;
    if (history->stepCount == history->stepCapacity) {
        uint32_t capacity = history->stepCapacity > 0 ? history->stepCapacity * 2 : 64;
        HistoryStep* grown = realloc(history->steps, sizeof(HistoryStep) * capacity);
        if (grown == NULL) {
            releaseStep(&history->pending);
            return;
        }
        history->steps = grown;
        history->stepCapacity = capacity;
    }
    history->steps[history->stepCount++] = history->pending;
    history->doneCount = history->stepCount;
    history->bytes += history->pending.bytes;
    history->pending = (HistoryStep){0};
    forgetOldest(history);
}

static void readDescription(const GameMap* map, EditorDescription* description);

/* Keeps the description after a stroke that changed it, or forgets the change when memory runs out.
 */
static void finishStrokeDescription(EditorDocument* document, HistoryStep* step) {
    if (step->before == NULL) {
        return;
    }
    step->after = malloc(sizeof(EditorDescription));
    if (step->after == NULL) {
        free(step->before);
        step->before = NULL;
        return;
    }
    readDescription(&document->map, step->after);
    step->bytes += 2 * sizeof(EditorDescription);
}

void editorHistoryEndStroke(EditorDocument* document) {
    EditorHistory* history = document->history;
    HistoryStep* step = &history->pending;
    history->stroking = false;
    finishStrokeDescription(document, step);
    if (step->tileCount == 0 && step->before == NULL) {
        releaseStep(step);
        return;
    }
    /* Tiles the brushes touched but left as they were are not kept. */
    uint32_t kept = 0;
    for (uint32_t number = 0; number < step->tileCount; number++) {
        TileState state = step->tiles[number];
        size_t bytes = tileBytes(&document->map, areaOfTile(&document->map, state.tile));
        state.after = packTile(&document->map, state.tile);
        if (state.after != NULL && memcmp(state.before, state.after, bytes) == 0) {
            free(state.before);
            free(state.after);
            continue;
        }
        step->tiles[kept++] = state;
        step->bytes += 2 * bytes;
    }
    step->tileCount = kept;
    if (kept == 0 && step->before == NULL) {
        releaseStep(step);
        return;
    }
    commitPending(history);
}

static void readDescription(const GameMap* map, EditorDescription* description) {
    memcpy(description->title, map->title, sizeof description->title);
    description->playerCount = map->playerCount;
    memcpy(description->players, map->players, sizeof description->players);
    description->unitCount = map->unitCount;
    memcpy(description->units, map->units, sizeof description->units);
    description->areaCount = map->areaCount;
    memcpy(description->areas, map->areas, sizeof description->areas);
    description->decalKindCount = map->decalKindCount;
    memcpy(description->decalKinds, map->decalKinds, sizeof description->decalKinds);
    description->decalCount = map->decalCount;
    memcpy(description->decals, map->decals, sizeof description->decals);
    description->propKindCount = map->propKindCount;
    memcpy(description->propKinds, map->propKinds, sizeof description->propKinds);
    description->propCount = map->propCount;
    memcpy(description->props, map->props, sizeof description->props);
    description->roadKindCount = map->roadKindCount;
    memcpy(description->roadKinds, map->roadKinds, sizeof description->roadKinds);
    description->roadCount = map->roadCount;
    memcpy(description->roads, map->roads, sizeof description->roads);
    description->roadPointCount = map->roadPointCount;
    memcpy(description->roadPoints, map->roadPoints, sizeof description->roadPoints);
}

static void writeDescription(GameMap* map, const EditorDescription* description) {
    memcpy(map->title, description->title, sizeof map->title);
    map->playerCount = description->playerCount;
    memcpy(map->players, description->players, sizeof map->players);
    map->unitCount = description->unitCount;
    memcpy(map->units, description->units, sizeof map->units);
    map->areaCount = description->areaCount;
    memcpy(map->areas, description->areas, sizeof map->areas);
    map->decalKindCount = description->decalKindCount;
    memcpy(map->decalKinds, description->decalKinds, sizeof map->decalKinds);
    map->decalCount = description->decalCount;
    memcpy(map->decals, description->decals, sizeof map->decals);
    map->propKindCount = description->propKindCount;
    memcpy(map->propKinds, description->propKinds, sizeof map->propKinds);
    map->propCount = description->propCount;
    memcpy(map->props, description->props, sizeof map->props);
    map->roadKindCount = description->roadKindCount;
    memcpy(map->roadKinds, description->roadKinds, sizeof map->roadKinds);
    map->roadCount = description->roadCount;
    memcpy(map->roads, description->roads, sizeof map->roads);
    map->roadPointCount = description->roadPointCount;
    memcpy(map->roadPoints, description->roadPoints, sizeof map->roadPoints);
}

void editorHistoryBeginDescription(EditorDocument* document) {
    HistoryStep* step = &document->history->pending;
    /* A change during a stroke joins the stroke's step, with the description from before it. */
    if (document->history->stroking) {
        if (step->before == NULL) {
            step->before = malloc(sizeof(EditorDescription));
            if (step->before != NULL) {
                readDescription(&document->map, step->before);
            }
        }
        return;
    }
    releaseStep(step);
    step->before = malloc(sizeof(EditorDescription));
    if (step->before != NULL) {
        readDescription(&document->map, step->before);
    }
}

void editorHistoryEndDescription(EditorDocument* document) {
    if (document->history->stroking) {
        return;
    }
    HistoryStep* step = &document->history->pending;
    step->after = malloc(sizeof(EditorDescription));
    if (step->before == NULL || step->after == NULL) {
        releaseStep(step);
        return;
    }
    readDescription(&document->map, step->after);
    step->bytes = 2 * sizeof(EditorDescription);
    commitPending(document->history);
}

/* Puts one side of a step back into the map. */
static void applyStep(EditorDocument* document, const HistoryStep* step, bool after) {
    for (uint32_t number = 0; number < step->tileCount; number++) {
        const TileState* state = &step->tiles[number];
        uint8_t* packed = after ? state->after : state->before;
        if (packed != NULL) {
            TileArea area = areaOfTile(&document->map, state->tile);
            copyTile(&document->map, area, packed, true);
            /* The tile's corners also shape the cells to its west and south. */
            editorMarkChanged(document, area.left > 0 ? area.left - 1 : 0,
                              area.bottom > 0 ? area.bottom - 1 : 0, area.left + area.width - 1,
                              area.bottom + area.height - 1);
        }
    }
    if (step->tileCount > 0) {
        /* When memory runs out the old list stays; saving and loading list the fields again. */
        (void)mapListFields(&document->map);
    }
    const EditorDescription* description = after ? step->after : step->before;
    if (description != NULL) {
        writeDescription(&document->map, description);
    }
    document->modified = true;
}

bool editorHistoryUndo(EditorDocument* document) {
    EditorHistory* history = document->history;
    if (history->stroking) {
        editorHistoryEndStroke(document);
    }
    if (history->doneCount == 0) {
        return false;
    }
    history->doneCount--;
    applyStep(document, &history->steps[history->doneCount], false);
    return true;
}

bool editorHistoryRedo(EditorDocument* document) {
    EditorHistory* history = document->history;
    if (history->stroking) {
        editorHistoryEndStroke(document);
    }
    if (history->doneCount == history->stepCount) {
        return false;
    }
    applyStep(document, &history->steps[history->doneCount], true);
    history->doneCount++;
    return true;
}

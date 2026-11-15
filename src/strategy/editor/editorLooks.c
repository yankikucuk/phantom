#include "strategy/editor/editorInternal.h"

#include "engine/terrain/roadCurve.h"

#include <math.h>
#include <string.h>

/*
 * Decals, props and roads belong to the map's description, so laying or
 * removing one is a step of the history, or part of the stroke that is
 * open.
 */

enum {
    /* A road is looked for along its curve through at most this many points. */
    ROAD_SEARCH_POINTS = 4096,
};

/* The list of looks of one kind of thing, decals or props, inside the map. */
typedef struct LookList {
    char (*kinds)[DEFINITIONS_NAME_CAPACITY];
    uint32_t* kindCount;
    MapLook* looks;
    uint32_t* count;
    uint32_t capacity;
} LookList;

static LookList decalsOf(GameMap* map) {
    return (LookList){map->decalKinds, &map->decalKindCount, map->decals, &map->decalCount,
                      MAP_MAX_DECALS};
}

static LookList propsOf(GameMap* map) {
    return (LookList){map->propKinds, &map->propKindCount, map->props, &map->propCount,
                      MAP_MAX_PROPS};
}

static Fixed toFixed(float value) {
    return (Fixed)lroundf(value * (float)FIXED_ONE);
}

static float toFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

/* Tells whether the list names the kind already or has room for its name. */
static bool kindFits(LookList list, const char* kind) {
    for (uint32_t number = 0; number < *list.kindCount; number++) {
        if (strcmp(list.kinds[number], kind) == 0) {
            return true;
        }
    }
    return *list.kindCount < MAP_MAX_LOOK_KINDS && strlen(kind) < DEFINITIONS_NAME_CAPACITY;
}

static bool addLook(EditorDocument* document, LookList list, const char* kind, float x, float y,
                    uint16_t angle, float scale) {
    const GameMap* map = &document->map;
    bool inside = x >= 0.0F && y >= 0.0F && x <= (float)map->width && y <= (float)map->height;
    if (kind[0] == '\0' || !inside || scale <= 0.0F || *list.count == list.capacity ||
        !kindFits(list, kind)) {
        return false;
    }
    editorHistoryBeginDescription(document);
    int32_t number = mapKindOf(list.kinds, list.kindCount, kind);
    list.looks[(*list.count)++] = (MapLook){
        .kind = (uint8_t)number,
        .angle = angle,
        .x = toFixed(x),
        .y = toFixed(y),
        .scale = toFixed(scale),
    };
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

/*
 * Returns the look whose middle lies within the reach, the latest one laid
 * when several do, as that one is drawn on top, or -1 when none does.
 */
static int32_t lookNear(LookList list, float x, float y, float reach) {
    for (int32_t number = (int32_t)*list.count - 1; number >= 0; number--) {
        const MapLook* look = &list.looks[number];
        if (hypotf(toFloat(look->x) - x, toFloat(look->y) - y) <= reach) {
            return number;
        }
    }
    return -1;
}

static bool removeLookNear(EditorDocument* document, LookList list, float x, float y, float reach) {
    int32_t found = lookNear(list, x, y, reach);
    if (found < 0) {
        return false;
    }
    editorHistoryBeginDescription(document);
    memmove(&list.looks[found], &list.looks[found + 1],
            sizeof(MapLook) * (*list.count - (uint32_t)found - 1));
    (*list.count)--;
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

bool editorPlaceDecal(EditorDocument* document, const char* kind, float x, float y, uint16_t angle,
                      float scale) {
    return terrainSetFindDecal(&document->set, kind) >= 0 &&
           addLook(document, decalsOf(&document->map), kind, x, y, angle, scale);
}

bool editorPlaceProp(EditorDocument* document, const char* kind, float x, float y, uint16_t facing,
                     float scale) {
    return addLook(document, propsOf(&document->map), kind, x, y, facing, scale);
}

bool editorRemoveDecalNear(EditorDocument* document, float x, float y, float reach) {
    return removeLookNear(document, decalsOf(&document->map), x, y, reach);
}

bool editorRemovePropNear(EditorDocument* document, float x, float y, float reach) {
    return removeLookNear(document, propsOf(&document->map), x, y, reach);
}

/* Returns the place clamped to the map, so a road dragged beyond its edge runs along it. */
static MapPoint pointInside(const GameMap* map, float x, float y) {
    float clampedX = x < 0.0F ? 0.0F : (x > (float)map->width ? (float)map->width : x);
    float clampedY = y < 0.0F ? 0.0F : (y > (float)map->height ? (float)map->height : y);
    return (MapPoint){toFixed(clampedX), toFixed(clampedY)};
}

bool editorBeginRoad(EditorDocument* document, const char* kind, float x, float y, float scale) {
    GameMap* map = &document->map;
    bool inside = x >= 0.0F && y >= 0.0F && x <= (float)map->width && y <= (float)map->height;
    LookList kinds = {map->roadKinds, &map->roadKindCount, NULL, NULL, 0};
    if (terrainSetFindDecal(&document->set, kind) < 0 || !inside || scale <= 0.0F ||
        map->roadCount == MAP_MAX_ROADS || map->roadPointCount + 2 > MAP_MAX_ROAD_POINTS ||
        !kindFits(kinds, kind)) {
        return false;
    }
    editorHistoryBeginDescription(document);
    int32_t number = mapKindOf(map->roadKinds, &map->roadKindCount, kind);
    MapPoint start = pointInside(map, x, y);
    map->roads[map->roadCount++] = (MapRoad){
        .kind = (uint8_t)number,
        .scale = toFixed(scale),
        .firstPoint = map->roadPointCount,
        .pointCount = 2,
    };
    map->roadPoints[map->roadPointCount++] = start;
    map->roadPoints[map->roadPointCount++] = start;
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

bool editorExtendRoad(EditorDocument* document, float x, float y, float spacing) {
    GameMap* map = &document->map;
    if (map->roadCount == 0) {
        return false;
    }
    MapRoad* road = &map->roads[map->roadCount - 1];
    editorHistoryBeginDescription(document);
    /* The road laid last owns the last points of the list, so its end can grow there. */
    MapPoint* end = &map->roadPoints[road->firstPoint + road->pointCount - 1];
    *end = pointInside(map, x, y);
    const MapPoint* before = end - 1;
    float apart =
        hypotf(toFloat(end->x) - toFloat(before->x), toFloat(end->y) - toFloat(before->y));
    bool grown = apart >= spacing && map->roadPointCount < MAP_MAX_ROAD_POINTS;
    if (grown) {
        map->roadPoints[map->roadPointCount++] = *end;
        road->pointCount++;
    }
    editorHistoryEndDescription(document);
    document->modified = true;
    return grown;
}

/* Returns the points of a road in world units, at most the capacity of them. */
static uint32_t roadPoints(const GameMap* map, const MapRoad* road, CurvePoint* points,
                           uint32_t capacity) {
    uint32_t count = road->pointCount < capacity ? road->pointCount : capacity;
    for (uint32_t point = 0; point < count; point++) {
        const MapPoint* place = &map->roadPoints[road->firstPoint + point];
        points[point] = (CurvePoint){toFloat(place->x), toFloat(place->y)};
    }
    return count;
}

/* Takes a road and its points out of the map, moving the later roads' points down. */
static void dropRoad(GameMap* map, uint32_t number) {
    MapRoad removed = map->roads[number];
    uint32_t after = removed.firstPoint + removed.pointCount;
    memmove(&map->roadPoints[removed.firstPoint], &map->roadPoints[after],
            sizeof(MapPoint) * (map->roadPointCount - after));
    map->roadPointCount -= removed.pointCount;
    memmove(&map->roads[number], &map->roads[number + 1],
            sizeof(MapRoad) * (map->roadCount - number - 1));
    map->roadCount--;
    for (uint32_t later = number; later < map->roadCount; later++) {
        map->roads[later].firstPoint -= removed.pointCount;
    }
}

void editorFinishRoad(EditorDocument* document) {
    GameMap* map = &document->map;
    if (map->roadCount == 0) {
        return;
    }
    static CurvePoint points[MAP_MAX_ROAD_POINTS];
    const MapRoad* road = &map->roads[map->roadCount - 1];
    uint32_t count = roadPoints(map, road, points, MAP_MAX_ROAD_POINTS);
    /* A click without a drag leaves a road without length, which draws nothing. */
    if (roadCurveLength(points, count) <= 0.0F) {
        editorHistoryBeginDescription(document);
        dropRoad(map, map->roadCount - 1);
        editorHistoryEndDescription(document);
    }
}

/* Returns the distance from the place to the straight piece between two points. */
static float distanceToPiece(CurvePoint from, CurvePoint to, float x, float y) {
    float alongX = to.x - from.x;
    float alongY = to.y - from.y;
    float lengthSquared = alongX * alongX + alongY * alongY;
    float share = lengthSquared > 0.0F
                      ? ((x - from.x) * alongX + (y - from.y) * alongY) / lengthSquared
                      : 0.0F;
    share = fminf(fmaxf(share, 0.0F), 1.0F);
    return hypotf(from.x + alongX * share - x, from.y + alongY * share - y);
}

/*
 * Tells whether the road's curve passes within the reach of the place. The
 * curve is walked a quarter of a cell at a time, or in longer steps when
 * the road is too long for the points the search holds, so its far end is
 * searched too; the pieces between the points stand for the curve.
 */
static bool roadPassesNear(const GameMap* map, const MapRoad* road, float x, float y, float reach) {
    static CurvePoint points[MAP_MAX_ROAD_POINTS];
    static CurvePoint samples[ROAD_SEARCH_POINTS];
    uint32_t count = roadPoints(map, road, points, MAP_MAX_ROAD_POINTS);
    float spacing = fmaxf(0.25F, roadCurveLength(points, count) / (ROAD_SEARCH_POINTS - 2));
    uint32_t sampled = roadCurveSample(points, count, spacing, samples, ROAD_SEARCH_POINTS);
    for (uint32_t number = 1; number < sampled; number++) {
        if (distanceToPiece(samples[number - 1], samples[number], x, y) <= reach) {
            return true;
        }
    }
    return false;
}

bool editorRemoveRoadNear(EditorDocument* document, float x, float y, float reach) {
    GameMap* map = &document->map;
    for (int32_t number = (int32_t)map->roadCount - 1; number >= 0; number--) {
        if (roadPassesNear(map, &map->roads[number], x, y, reach)) {
            editorHistoryBeginDescription(document);
            dropRoad(map, (uint32_t)number);
            editorHistoryEndDescription(document);
            document->modified = true;
            return true;
        }
    }
    return false;
}

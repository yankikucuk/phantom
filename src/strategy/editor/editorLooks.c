#include "strategy/editor/editorInternal.h"

#include <math.h>
#include <string.h>

/*
 * Decals and props belong to the map's description, so laying or removing
 * one is a step of the history, or part of the stroke that is open.
 */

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

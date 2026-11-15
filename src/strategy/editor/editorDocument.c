#include "strategy/editor/editorInternal.h"

#include "engine/terrain/terrainWeights.h"
#include "strategy/data/mapPackage.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A new map starts with these two players, as the test maps do. */
static const MapPlayer FIRST_PLAYERS[2] = {
    {"Blue", 64, 132, 236},
    {"Red", 226, 72, 60},
};

/* Gives the map weights of its own, generated from its cells when it has none. */
static bool ensureWeights(EditorDocument* document) {
    TerrainWeights weights;
    TerrainCells cells = mapTerrainCells(&document->map);
    if (!terrainWeightsOfCells(&cells, &document->set, &weights)) {
        return false;
    }
    free(document->map.weights);
    document->map.weights = weights.bytes;
    document->map.weightLayers = weights.layerCount;
    return true;
}

bool editorAdopt(EditorDocument* document, const GameDefinitions* definitions,
                 const TerrainSet* set, GameMap* map, char* error, size_t errorCapacity) {
    *document = (EditorDocument){.definitions = definitions, .set = *set, .map = *map};
    *map = (GameMap){0};
    document->classFollowsPaint = true;
    document->changed = (EditorRegion){0, 0, document->map.width, document->map.height};
    snprintf(document->map.terrainSet, sizeof document->map.terrainSet, "%s", set->name);
    document->history = editorHistoryCreate();
    if (document->history == NULL || !ensureWeights(document)) {
        snprintf(error, errorCapacity, "there is not enough memory for the map");
        editorClose(document);
        return false;
    }
    return true;
}

bool editorCreate(EditorDocument* document, const GameDefinitions* definitions,
                  const TerrainSet* set, uint32_t width, uint32_t height, char* error,
                  size_t errorCapacity) {
    GameMap map = {0};
    if (!mapCreateEmpty(&map, width, height)) {
        snprintf(error, errorCapacity, "a map must be from 1 to %d cells along each edge",
                 MAP_MAX_EDGE);
        return false;
    }
    snprintf(map.title, sizeof map.title, "New map");
    map.weightsPerCell = width > 512 || height > 512 ? 2 : 4;
    map.playerCount = 2;
    memcpy(map.players, FIRST_PLAYERS, sizeof FIRST_PLAYERS);
    /* Every cell takes the class of the set's first material, which the weights then follow. */
    memset(map.terrain, set->materials[0].terrainClass, (size_t)width * height);
    return editorAdopt(document, definitions, set, &map, error, errorCapacity);
}

void editorClose(EditorDocument* document) {
    editorHistoryDestroy(document->history);
    mapRelease(&document->map);
    *document = (EditorDocument){0};
}

bool editorSave(EditorDocument* document, const char* path, const char* missionText, char* error,
                size_t errorCapacity) {
    if (!mapPackageWrite(path, &document->map, document->definitions, missionText, error,
                         errorCapacity)) {
        return false;
    }
    document->modified = false;
    return true;
}

void editorBeginStroke(EditorDocument* document) {
    editorHistoryBeginStroke(document);
}

void editorEndStroke(EditorDocument* document) {
    editorHistoryEndStroke(document);
}

bool editorUndo(EditorDocument* document) {
    return editorHistoryUndo(document);
}

bool editorRedo(EditorDocument* document) {
    return editorHistoryRedo(document);
}

size_t editorHistoryBytes(const EditorDocument* document) {
    return editorHistorySize(document->history);
}

void editorSetHistoryLimit(EditorDocument* document, size_t bytes) {
    editorHistorySetLimit(document->history, bytes);
}

void editorMarkChanged(EditorDocument* document, uint32_t left, uint32_t bottom, uint32_t right,
                       uint32_t top) {
    EditorRegion* changed = &document->changed;
    if (changed->width > 0) {
        uint32_t oldRight = changed->left + changed->width - 1;
        uint32_t oldTop = changed->bottom + changed->height - 1;
        left = left < changed->left ? left : changed->left;
        bottom = bottom < changed->bottom ? bottom : changed->bottom;
        right = right > oldRight ? right : oldRight;
        top = top > oldTop ? top : oldTop;
    }
    *changed = (EditorRegion){left, bottom, right - left + 1, top - bottom + 1};
}

bool editorTakeTerrainChange(EditorDocument* document, EditorRegion* region) {
    *region = document->changed;
    document->changed = (EditorRegion){0};
    return region->width > 0;
}

/* Tells whether a unit or building of the type fits inside the map at the place. */
static bool fitsInside(const EditorDocument* document, uint16_t entityType, float x, float y) {
    const EntityDefinition* type = &document->definitions->entityTypes[entityType];
    float halfWidth = 0.0F;
    float halfHeight = 0.0F;
    if (type->components & COMPONENT_BUILDING) {
        halfWidth = (float)type->building.width / 2.0F;
        halfHeight = (float)type->building.height / 2.0F;
    }
    return x - halfWidth >= 0.0F && y - halfHeight >= 0.0F &&
           x + halfWidth <= (float)document->map.width &&
           y + halfHeight <= (float)document->map.height;
}

bool editorPlaceUnit(EditorDocument* document, uint8_t player, uint16_t entityType, float x,
                     float y, uint16_t facing) {
    GameMap* map = &document->map;
    if (player >= map->playerCount || entityType >= document->definitions->entityTypeCount ||
        map->unitCount == MAP_MAX_START_UNITS || !fitsInside(document, entityType, x, y)) {
        return false;
    }
    /* A building stands on whole cells, so its middle snaps to the grid of its footprint. */
    const EntityDefinition* type = &document->definitions->entityTypes[entityType];
    if (type->components & COMPONENT_BUILDING) {
        x = floorf(x - (float)type->building.width / 2.0F + 0.5F) +
            (float)type->building.width / 2.0F;
        y = floorf(y - (float)type->building.height / 2.0F + 0.5F) +
            (float)type->building.height / 2.0F;
    }
    editorHistoryBeginDescription(document);
    map->units[map->unitCount++] = (MapUnit){
        .player = player,
        .entityType = entityType,
        .x = (Fixed)lroundf(x * (float)FIXED_ONE),
        .y = (Fixed)lroundf(y * (float)FIXED_ONE),
        .facing = facing,
    };
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

bool editorRemoveUnitNear(EditorDocument* document, float x, float y, float reach) {
    GameMap* map = &document->map;
    int32_t nearest = -1;
    float nearestDistance = reach * reach;
    for (uint32_t number = 0; number < map->unitCount; number++) {
        float apartX = (float)map->units[number].x / (float)FIXED_ONE - x;
        float apartY = (float)map->units[number].y / (float)FIXED_ONE - y;
        float distance = apartX * apartX + apartY * apartY;
        if (distance <= nearestDistance) {
            nearest = (int32_t)number;
            nearestDistance = distance;
        }
    }
    if (nearest < 0) {
        return false;
    }
    editorHistoryBeginDescription(document);
    memmove(&map->units[nearest], &map->units[nearest + 1],
            sizeof(MapUnit) * (map->unitCount - (uint32_t)nearest - 1));
    map->unitCount--;
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

static int32_t findArea(const GameMap* map, const char* name) {
    for (uint32_t number = 0; number < map->areaCount; number++) {
        if (strcmp(map->areas[number].name, name) == 0) {
            return (int32_t)number;
        }
    }
    return -1;
}

bool editorSetArea(EditorDocument* document, const char* name, int32_t x, int32_t y, int32_t width,
                   int32_t height) {
    GameMap* map = &document->map;
    int32_t found = findArea(map, name);
    bool fits = x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= (int32_t)map->width &&
                y + height <= (int32_t)map->height;
    if (name[0] == '\0' || strlen(name) >= MAP_NAME_CAPACITY || !fits ||
        (found < 0 && map->areaCount == MAP_MAX_AREAS)) {
        return false;
    }
    editorHistoryBeginDescription(document);
    uint32_t slot = found >= 0 ? (uint32_t)found : map->areaCount++;
    map->areas[slot] = (MapArea){.x = x, .y = y, .width = width, .height = height};
    snprintf(map->areas[slot].name, sizeof map->areas[slot].name, "%s", name);
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

bool editorRemoveArea(EditorDocument* document, const char* name) {
    GameMap* map = &document->map;
    int32_t found = findArea(map, name);
    if (found < 0) {
        return false;
    }
    editorHistoryBeginDescription(document);
    memmove(&map->areas[found], &map->areas[found + 1],
            sizeof(MapArea) * (map->areaCount - (uint32_t)found - 1));
    map->areaCount--;
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

void editorSetTitle(EditorDocument* document, const char* title) {
    editorHistoryBeginDescription(document);
    snprintf(document->map.title, sizeof document->map.title, "%s", title);
    editorHistoryEndDescription(document);
    document->modified = true;
}

bool editorSetPlayer(EditorDocument* document, uint8_t player, const char* name, uint8_t red,
                     uint8_t green, uint8_t blue) {
    if (player >= document->map.playerCount) {
        return false;
    }
    editorHistoryBeginDescription(document);
    MapPlayer* changed = &document->map.players[player];
    snprintf(changed->name, sizeof changed->name, "%s", name);
    changed->red = red;
    changed->green = green;
    changed->blue = blue;
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

bool editorAddPlayer(EditorDocument* document, const char* name, uint8_t red, uint8_t green,
                     uint8_t blue) {
    GameMap* map = &document->map;
    if (map->playerCount == MAP_MAX_PLAYERS) {
        return false;
    }
    editorHistoryBeginDescription(document);
    MapPlayer* added = &map->players[map->playerCount++];
    *added = (MapPlayer){.red = red, .green = green, .blue = blue};
    snprintf(added->name, sizeof added->name, "%s", name);
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

bool editorRemoveLastPlayer(EditorDocument* document) {
    GameMap* map = &document->map;
    if (map->playerCount <= 1) {
        return false;
    }
    editorHistoryBeginDescription(document);
    map->playerCount--;
    uint32_t kept = 0;
    for (uint32_t number = 0; number < map->unitCount; number++) {
        if (map->units[number].player < map->playerCount) {
            map->units[kept++] = map->units[number];
        }
    }
    map->unitCount = kept;
    editorHistoryEndDescription(document);
    document->modified = true;
    return true;
}

#include "strategy/editor/editorInternal.h"

#include <math.h>

enum {
    MATERIALS_PER_LAYER = 4,
    FULL_WEIGHT = 255,
};

/* The cells that a round brush can reach, clipped to the map. */
typedef struct CellBounds {
    uint32_t left;
    uint32_t bottom;
    uint32_t right;
    uint32_t top;
} CellBounds;

/* The brush must reach the map, as reachesMap tells, so every bound lies inside it. */
static CellBounds boundsOf(const GameMap* map, float x, float y, float radius) {
    float left = fmaxf(0.0F, floorf(x - radius));
    float bottom = fmaxf(0.0F, floorf(y - radius));
    float right = fminf((float)map->width - 1.0F, floorf(x + radius));
    float top = fminf((float)map->height - 1.0F, floorf(y + radius));
    return (CellBounds){(uint32_t)left, (uint32_t)bottom, (uint32_t)right, (uint32_t)top};
}

/* Tells whether the brush reaches any cell of the map at all. */
static bool reachesMap(const GameMap* map, float x, float y, float radius) {
    return radius > 0.0F && x + radius >= 0.0F && y + radius >= 0.0F &&
           x - radius < (float)map->width && y - radius < (float)map->height;
}

static bool cellInside(float cellX, float cellY, float x, float y, float radius) {
    float apartX = cellX + 0.5F - x;
    float apartY = cellY + 0.5F - y;
    return apartX * apartX + apartY * apartY <= radius * radius;
}

/* Returns the number of a weight sample, from the cell and the sample's column and row inside it.
 */
static size_t sampleIndex(const GameMap* map, uint32_t cellX, uint32_t cellY, uint32_t column,
                          uint32_t row) {
    size_t perCell = map->weightsPerCell;
    return (cellY * perCell + row) * editorWeightWidth(map) + cellX * perCell + column;
}

/* Returns the weight byte of a material at a sample. */
static uint8_t* weightAt(GameMap* map, uint32_t material, size_t sample) {
    uint8_t* layer = map->weights + (material / MATERIALS_PER_LAYER) * editorLayerBytes(map);
    return layer + sample * MATERIALS_PER_LAYER + material % MATERIALS_PER_LAYER;
}

/*
 * Moves one sample toward the material by the share, from 0 to 1. The
 * other materials shrink in proportion, so the weights still add up to
 * full, and the material takes whatever the rounding leaves.
 */
static void blendSample(GameMap* map, uint32_t materialCount, uint32_t material, size_t sample,
                        float share) {
    uint32_t current = *weightAt(map, material, sample);
    uint32_t wanted = current + (uint32_t)lroundf((float)(FULL_WEIGHT - current) * share);
    uint32_t othersBefore = 0;
    for (uint32_t other = 0; other < materialCount; other++) {
        othersBefore += other != material ? *weightAt(map, other, sample) : 0;
    }
    uint32_t othersAfter = FULL_WEIGHT - (wanted < FULL_WEIGHT ? wanted : FULL_WEIGHT);
    uint32_t given = 0;
    for (uint32_t other = 0; other < materialCount; other++) {
        if (other == material) {
            continue;
        }
        uint8_t* weight = weightAt(map, other, sample);
        uint32_t scaled = othersBefore > 0 ? *weight * othersAfter / othersBefore : 0;
        *weight = (uint8_t)scaled;
        given += scaled;
    }
    *weightAt(map, material, sample) = (uint8_t)(FULL_WEIGHT - given);
}

/* Gives a cell the terrain class of the material that weighs most over its samples. */
static void followPaint(EditorDocument* document, uint32_t cellX, uint32_t cellY) {
    GameMap* map = &document->map;
    uint32_t perCell = map->weightsPerCell;
    uint32_t best = 0;
    uint32_t bestTotal = 0;
    for (uint32_t material = 0; material < document->set.materialCount; material++) {
        uint32_t total = 0;
        for (uint32_t row = 0; row < perCell; row++) {
            for (uint32_t column = 0; column < perCell; column++) {
                size_t sample = sampleIndex(map, cellX, cellY, column, row);
                total += *weightAt(map, material, sample);
            }
        }
        if (total > bestTotal) {
            best = material;
            bestTotal = total;
        }
    }
    map->terrain[(size_t)cellY * map->width + cellX] = document->set.materials[best].terrainClass;
}

void editorPaintMaterial(EditorDocument* document, uint32_t material, float x, float y,
                         float radius, float strength) {
    GameMap* map = &document->map;
    if (map->weights == NULL || material >= document->set.materialCount ||
        !reachesMap(map, x, y, radius)) {
        return;
    }
    CellBounds cells = boundsOf(map, x, y, radius);
    uint32_t perCell = map->weightsPerCell;
    float sampleSize = 1.0F / (float)perCell;
    for (uint32_t cellY = cells.bottom; cellY <= cells.top; cellY++) {
        for (uint32_t cellX = cells.left; cellX <= cells.right; cellX++) {
            editorHistoryTouchCell(document, cellX, cellY);
            for (uint32_t row = 0; row < perCell; row++) {
                for (uint32_t column = 0; column < perCell; column++) {
                    float sampleX = (float)cellX + ((float)column + 0.5F) * sampleSize;
                    float sampleY = (float)cellY + ((float)row + 0.5F) * sampleSize;
                    float distance = hypotf(sampleX - x, sampleY - y);
                    if (distance >= radius) {
                        continue;
                    }
                    float share = fminf(1.0F, strength * (1.0F - distance / radius) * 2.0F);
                    size_t sample = sampleIndex(map, cellX, cellY, column, row);
                    blendSample(map, document->set.materialCount, material, sample, share);
                }
            }
            if (document->classFollowsPaint) {
                followPaint(document, cellX, cellY);
            }
        }
    }
    editorMarkChanged(document, cells.left, cells.bottom, cells.right, cells.top);
    document->modified = true;
}

void editorPaintClass(EditorDocument* document, uint8_t terrainClass, float x, float y,
                      float radius) {
    GameMap* map = &document->map;
    if (terrainClass >= document->definitions->terrainClassCount ||
        !reachesMap(map, x, y, radius)) {
        return;
    }
    CellBounds cells = boundsOf(map, x, y, radius);
    for (uint32_t cellY = cells.bottom; cellY <= cells.top; cellY++) {
        for (uint32_t cellX = cells.left; cellX <= cells.right; cellX++) {
            if (cellInside((float)cellX, (float)cellY, x, y, radius)) {
                editorHistoryTouchCell(document, cellX, cellY);
                map->terrain[(size_t)cellY * map->width + cellX] = terrainClass;
            }
        }
    }
    editorMarkChanged(document, cells.left, cells.bottom, cells.right, cells.top);
    document->modified = true;
}

void editorPaintResource(EditorDocument* document, uint8_t resource, uint16_t amount, float x,
                         float y, float radius) {
    GameMap* map = &document->map;
    if (resource >= document->definitions->resourceCount || !reachesMap(map, x, y, radius)) {
        return;
    }
    CellBounds cells = boundsOf(map, x, y, radius);
    uint32_t fieldCount = map->fieldCount;
    for (uint32_t cellY = cells.bottom; cellY <= cells.top; cellY++) {
        for (uint32_t cellX = cells.left; cellX <= cells.right; cellX++) {
            size_t cell = (size_t)cellY * map->width + cellX;
            bool isNew = map->resourceAmounts[cell] == 0 && amount > 0;
            if (!cellInside((float)cellX, (float)cellY, x, y, radius) ||
                (isNew && fieldCount >= MAP_MAX_RESOURCE_CELLS)) {
                continue;
            }
            editorHistoryTouchCell(document, cellX, cellY);
            fieldCount += isNew;
            fieldCount -= map->resourceAmounts[cell] > 0 && amount == 0;
            map->resourceTypes[cell] = amount > 0 ? resource : 0;
            map->resourceAmounts[cell] = amount;
        }
    }
    /* When memory runs out the old list stays; saving and loading list the fields again. */
    (void)mapListFields(map);
    editorMarkChanged(document, cells.left, cells.bottom, cells.right, cells.top);
    document->modified = true;
}

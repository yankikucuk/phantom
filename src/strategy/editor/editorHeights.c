#include "strategy/editor/editorInternal.h"

#include "engine/terrain/terrainHeight.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/*
 * The height brushes change the corners of the cells, which the history
 * keeps with the tiles that own them. Heights are fixed-point values in
 * the map, so each brush works in floats and writes the rounded result.
 */

/* The corners that a round brush can reach, clipped to the map. */
typedef struct CornerBounds {
    uint32_t left;
    uint32_t bottom;
    uint32_t right;
    uint32_t top;
} CornerBounds;

/* Tells whether the brush reaches the map's corners, and writes the corners it can reach. */
static bool cornersOf(const GameMap* map, float x, float y, float radius, CornerBounds* bounds) {
    if (radius <= 0.0F || x + radius < 0.0F || y + radius < 0.0F ||
        x - radius > (float)map->width || y - radius > (float)map->height) {
        return false;
    }
    bounds->left = (uint32_t)fmaxf(0.0F, ceilf(x - radius));
    bounds->bottom = (uint32_t)fmaxf(0.0F, ceilf(y - radius));
    bounds->right = (uint32_t)fminf((float)map->width, floorf(x + radius));
    bounds->top = (uint32_t)fminf((float)map->height, floorf(y + radius));
    return bounds->left <= bounds->right && bounds->bottom <= bounds->top;
}

/* Returns the weight of the brush at a corner: 1 in the middle, easing to 0 at the radius. */
static float falloff(float cornerX, float cornerY, float x, float y, float radius) {
    float distance = hypotf(cornerX - x, cornerY - y) / radius;
    if (distance >= 1.0F) {
        return 0.0F;
    }
    float inside = 1.0F - distance * distance;
    return inside * inside;
}

static Fixed* cornerAt(GameMap* map, uint32_t x, uint32_t y) {
    return &map->cornerHeights[(size_t)y * (map->width + 1) + x];
}

static float toFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

/* Writes a height, kept within the limit, as a fixed-point value. */
static void setHeight(Fixed* corner, float height) {
    float limited = fminf((float)EDITOR_HEIGHT_LIMIT, fmaxf(-(float)EDITOR_HEIGHT_LIMIT, height));
    *corner = (Fixed)lroundf(limited * (float)FIXED_ONE);
}

/* Notes the cells whose corners lay within the bounds as changed, with the document changed. */
static void markCorners(EditorDocument* document, CornerBounds bounds) {
    const GameMap* map = &document->map;
    uint32_t left = bounds.left > 0 ? bounds.left - 1 : 0;
    uint32_t bottom = bounds.bottom > 0 ? bounds.bottom - 1 : 0;
    uint32_t right = bounds.right < map->width ? bounds.right : map->width - 1;
    uint32_t top = bounds.top < map->height ? bounds.top : map->height - 1;
    editorMarkChanged(document, left, bottom, right, top);
    document->modified = true;
}

/* Moves every reached corner toward its target by the brush's weight there times the strength. */
typedef float (*HeightTarget)(const GameMap* map, const Fixed* before, CornerBounds bounds,
                              uint32_t x, uint32_t y, float wanted);

static float raisedTarget(const GameMap* map, const Fixed* before, CornerBounds bounds, uint32_t x,
                          uint32_t y, float amount) {
    (void)map;
    uint32_t columns = bounds.right - bounds.left + 1;
    return toFloat(before[(y - bounds.bottom) * columns + (x - bounds.left)]) + amount;
}

static float flatTarget(const GameMap* map, const Fixed* before, CornerBounds bounds, uint32_t x,
                        uint32_t y, float height) {
    (void)map;
    (void)before;
    (void)bounds;
    (void)x;
    (void)y;
    return height;
}

/*
 * The average of a corner and its eight neighbours, as they were before
 * the brush; neighbours beyond the map do not count, and those beyond the
 * brush's reach are read from the map, which the brush has not changed.
 */
static float smoothTarget(const GameMap* map, const Fixed* before, CornerBounds bounds, uint32_t x,
                          uint32_t y, float unused) {
    (void)unused;
    uint32_t columns = bounds.right - bounds.left + 1;
    float total = 0.0F;
    float count = 0.0F;
    for (int32_t offsetY = -1; offsetY <= 1; offsetY++) {
        for (int32_t offsetX = -1; offsetX <= 1; offsetX++) {
            int32_t nearX = (int32_t)x + offsetX;
            int32_t nearY = (int32_t)y + offsetY;
            if (nearX < 0 || nearY < 0 || nearX > (int32_t)map->width ||
                nearY > (int32_t)map->height) {
                continue;
            }
            bool reached = nearX >= (int32_t)bounds.left && nearX <= (int32_t)bounds.right &&
                           nearY >= (int32_t)bounds.bottom && nearY <= (int32_t)bounds.top;
            Fixed value =
                reached ? before[(size_t)(nearY - (int32_t)bounds.bottom) * columns +
                                 (size_t)(nearX - (int32_t)bounds.left)]
                        : map->cornerHeights[(size_t)nearY * (map->width + 1) + (size_t)nearX];
            total += toFloat(value);
            count += 1.0F;
        }
    }
    return total / count;
}

/*
 * Applies a height brush: it copies the reached corners first, so every
 * target is measured on the ground as it was, then moves each corner
 * toward its target by the brush's weight there times the strength.
 */
static void applyHeightBrush(EditorDocument* document, float x, float y, float radius,
                             float strength, HeightTarget target, float wanted) {
    GameMap* map = &document->map;
    CornerBounds bounds;
    if (!cornersOf(map, x, y, radius, &bounds)) {
        return;
    }
    uint32_t columns = bounds.right - bounds.left + 1;
    uint32_t rows = bounds.top - bounds.bottom + 1;
    Fixed* before = malloc(sizeof(Fixed) * columns * rows);
    if (before == NULL) {
        return;
    }
    for (uint32_t row = 0; row < rows; row++) {
        memcpy(before + (size_t)row * columns, cornerAt(map, bounds.left, bounds.bottom + row),
               sizeof(Fixed) * columns);
    }
    for (uint32_t cornerY = bounds.bottom; cornerY <= bounds.top; cornerY++) {
        for (uint32_t cornerX = bounds.left; cornerX <= bounds.right; cornerX++) {
            float weight = falloff((float)cornerX, (float)cornerY, x, y, radius) * strength;
            if (weight <= 0.0F) {
                continue;
            }
            float current = toFloat(
                before[(size_t)(cornerY - bounds.bottom) * columns + (cornerX - bounds.left)]);
            float goal = target(map, before, bounds, cornerX, cornerY, wanted);
            editorHistoryTouchCorner(document, cornerX, cornerY);
            setHeight(cornerAt(map, cornerX, cornerY), current + (goal - current) * weight);
        }
    }
    free(before);
    markCorners(document, bounds);
}

void editorRaiseHeights(EditorDocument* document, float x, float y, float radius, float amount) {
    applyHeightBrush(document, x, y, radius, 1.0F, raisedTarget, amount);
}

void editorSmoothHeights(EditorDocument* document, float x, float y, float radius, float strength) {
    applyHeightBrush(document, x, y, radius, fminf(1.0F, fmaxf(0.0F, strength)), smoothTarget,
                     0.0F);
}

void editorFlattenHeights(EditorDocument* document, float x, float y, float radius, float height,
                          float strength) {
    applyHeightBrush(document, x, y, radius, fminf(1.0F, fmaxf(0.0F, strength)), flatTarget,
                     height);
}

float editorHeightAt(const EditorDocument* document, float x, float y) {
    const GameMap* map = &document->map;
    return toFloat(terrainHeightAt(map->cornerHeights, map->width, map->height,
                                   (Fixed)lroundf(x * (float)FIXED_ONE),
                                   (Fixed)lroundf(y * (float)FIXED_ONE)));
}

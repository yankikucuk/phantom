#include "render/renderer.h"

#include "core/handle.h"

#include <stddef.h>

static const PlatformColor BACKGROUND_COLOR = {0.09F, 0.11F, 0.14F, 1.0F};
static const PlatformColor GROUND_COLOR = {0.20F, 0.24F, 0.20F, 1.0F};
static const PlatformColor MARKER_COLOR = {0.95F, 0.70F, 0.25F, 1.0F};

/* The marker's edge length as a share of the ground's edge length. */
static const float MARKER_SIZE = 0.03F;

/* The largest square that fits in the window, centred, in pixels. */
typedef struct GroundArea {
    float left;
    float top;
    float size;
} GroundArea;

static GroundArea groundArea(int width, int height) {
    float size = (float)(width < height ? width : height);
    return (GroundArea){((float)width - size) / 2.0F, ((float)height - size) / 2.0F, size};
}

static float fixedToFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

/* Finds the entity's position in the previous snapshot, if it was there. */
static const EntityView* findPrevious(const WorldSnapshot* previous, Handle entity) {
    for (uint32_t index = 0; index < previous->entityCount; index++) {
        if (handleEquals(previous->entities[index].entity, entity)) {
            return &previous->entities[index];
        }
    }
    return NULL;
}

static PlatformRectangle markerRectangle(const EntityView* before, const EntityView* after,
                                         float blend, GroundArea ground) {
    float x = fixedToFloat(after->position.x);
    float y = fixedToFloat(after->position.y);
    if (before != NULL) {
        float startX = fixedToFloat(before->position.x);
        float startY = fixedToFloat(before->position.y);
        x = startX + (x - startX) * blend;
        y = startY + (y - startY) * blend;
    }
    float pixelsPerUnit = ground.size / (float)WORLD_SIZE;
    float size = ground.size * MARKER_SIZE;
    /* World y grows upward, while window y grows downward. */
    return (PlatformRectangle){
        .x = ground.left + x * pixelsPerUnit - size / 2.0F,
        .y = ground.top + ground.size - y * pixelsPerUnit - size / 2.0F,
        .width = size,
        .height = size,
        .color = MARKER_COLOR,
    };
}

void renderFrame(Platform* platform, const WorldSnapshot* previous, const WorldSnapshot* current,
                 float blend) {
    int width = 0;
    int height = 0;
    platformDrawableSize(platform, &width, &height);
    GroundArea ground = groundArea(width, height);

    PlatformRectangle rectangles[PLATFORM_MAX_RECTANGLES];
    uint32_t count = 0;
    rectangles[count++] =
        (PlatformRectangle){ground.left, ground.top, ground.size, ground.size, GROUND_COLOR};
    for (uint32_t index = 0; index < current->entityCount && count < PLATFORM_MAX_RECTANGLES;
         index++) {
        const EntityView* after = &current->entities[index];
        const EntityView* before = findPrevious(previous, after->entity);
        rectangles[count++] = markerRectangle(before, after, blend, ground);
    }
    platformPresent(platform, BACKGROUND_COLOR, rectangles, count);
}

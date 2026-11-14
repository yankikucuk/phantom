#include "render/renderer.h"

#include <math.h>
#include <stddef.h>

static const CanvasColor BACKGROUND = {18, 20, 24, 255};
static const CanvasColor GRID_LINE = {0, 0, 0, 28};
static const CanvasColor OUTLINE = {16, 16, 18, 255};
static const CanvasColor FACING_MARK = {250, 250, 240, 255};
static const CanvasColor SELECTION = {250, 250, 250, 255};
static const CanvasColor HEALTH_BACK = {20, 20, 20, 220};
static const CanvasColor SHOT = {255, 236, 150, 255};
static const CanvasColor BOX_FILL = {120, 220, 120, 40};
static const CanvasColor BOX_EDGE = {140, 240, 140, 255};
static const CanvasColor MOVE_MARKER = {120, 240, 120, 255};
static const CanvasColor ATTACK_MARKER = {250, 80, 70, 255};

/* A shot stays visible for this many ticks after it was fired. */
static const uint32_t SHOT_TICKS = 2;

static const float TWO_PI = 6.28318531F;

static float fixedToFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static float angleToRadians(Angle angle) {
    return (float)angle * TWO_PI / 65536.0F;
}

static CanvasColor playerColor(const GameMap* map, uint8_t player) {
    const MapPlayer* slot = &map->players[player < map->playerCount ? player : 0];
    return (CanvasColor){slot->red, slot->green, slot->blue, 255};
}

static CanvasColor darker(CanvasColor color) {
    return (CanvasColor){(uint8_t)(color.red * 3 / 5), (uint8_t)(color.green * 3 / 5),
                         (uint8_t)(color.blue * 3 / 5), color.alpha};
}

/* Draws the cells that the view can show, each in the colour of its terrain class. */
static void drawTerrain(Canvas* canvas, const Camera* camera, const RenderScene* scene) {
    const GameMap* map = scene->map;
    float cell = camera->pixelsPerCell;
    float halfWidth = camera->viewWidth / (2.0F * cell);
    float halfHeight = camera->viewHeight / (2.0F * cell);
    int firstX = (int)fmaxf(floorf(camera->centreX - halfWidth), 0.0F);
    int lastX = (int)fminf(ceilf(camera->centreX + halfWidth), (float)map->width - 1.0F);
    int firstY = (int)fmaxf(floorf(camera->centreY - halfHeight), 0.0F);
    int lastY = (int)fminf(ceilf(camera->centreY + halfHeight), (float)map->height - 1.0F);
    for (int y = firstY; y <= lastY; y++) {
        for (int x = firstX; x <= lastX; x++) {
            const TerrainClass* terrain =
                &scene->definitions->terrainClasses[map->terrain[(size_t)y * map->width + x]];
            CanvasColor color = {terrain->red, terrain->green, terrain->blue, 255};
            ScreenPoint corner = cameraToScreen(camera, (float)x, (float)y + 1.0F, 0.0F);
            canvasFillRectangle(canvas, corner.x, corner.y, cell, cell, color);
            canvasFillRectangle(canvas, corner.x, corner.y, cell, 1.0F, GRID_LINE);
            canvasFillRectangle(canvas, corner.x, corner.y + 1.0F, 1.0F, cell - 1.0F, GRID_LINE);
        }
    }
}

/* A drawn entity is placed where it appears in this frame, between the snapshots. */
typedef struct DrawnEntity {
    const EntityView* view;
    const EntityDefinition* type;
    ScreenPoint centre;
    float facing;
    float radius;
} DrawnEntity;

static bool isSelected(const RenderOverlay* overlay, Handle entity) {
    for (uint32_t index = 0; index < overlay->selectionCount; index++) {
        if (handleEquals(overlay->selection[index], entity)) {
            return true;
        }
    }
    return false;
}

static void drawBuilding(Canvas* canvas, const DrawnEntity* entity, float cell, CanvasColor color) {
    float width = (float)entity->type->building.width * cell;
    float height = (float)entity->type->building.height * cell;
    float left = entity->centre.x - width / 2.0F;
    float top = entity->centre.y - height / 2.0F;
    canvasFillRectangle(canvas, left, top, width, height, OUTLINE);
    canvasFillRectangle(canvas, left + 2.0F, top + 2.0F, width - 4.0F, height - 4.0F,
                        darker(color));
    canvasFillRectangle(canvas, left + width / 4.0F, top + height / 4.0F, width / 2.0F,
                        height / 2.0F, color);
}

/* Infantry is a disc with a mark that points the way it faces. */
static void drawInfantry(Canvas* canvas, const DrawnEntity* entity, CanvasColor color) {
    float radius = entity->radius;
    canvasFillCircle(canvas, entity->centre, radius + 1.5F, OUTLINE);
    canvasFillCircle(canvas, entity->centre, radius, color);
    ScreenPoint tip = {entity->centre.x + cosf(entity->facing) * (radius + 3.0F),
                       entity->centre.y - sinf(entity->facing) * (radius + 3.0F)};
    canvasDrawLine(canvas, entity->centre, tip, 2.5F, FACING_MARK);
}

/* A vehicle is a long body with a light wedge at its front. */
static void drawVehicle(Canvas* canvas, const DrawnEntity* entity, CanvasColor color) {
    float radius = entity->radius;
    float forwardX = cosf(entity->facing);
    float forwardY = -sinf(entity->facing);
    float sideX = -forwardY;
    float sideY = forwardX;
    float length = radius * 1.15F;
    float width = radius * 0.8F;
    ScreenPoint centre = entity->centre;
    ScreenPoint corners[4] = {
        {centre.x + forwardX * length + sideX * width,
         centre.y + forwardY * length + sideY * width},
        {centre.x + forwardX * length - sideX * width,
         centre.y + forwardY * length - sideY * width},
        {centre.x - forwardX * length - sideX * width,
         centre.y - forwardY * length - sideY * width},
        {centre.x - forwardX * length + sideX * width,
         centre.y - forwardY * length + sideY * width},
    };
    canvasDrawLine(canvas, corners[0], corners[1], 3.0F, OUTLINE);
    canvasDrawLine(canvas, corners[1], corners[2], 3.0F, OUTLINE);
    canvasDrawLine(canvas, corners[2], corners[3], 3.0F, OUTLINE);
    canvasDrawLine(canvas, corners[3], corners[0], 3.0F, OUTLINE);
    canvasFillTriangle(canvas, corners[0], corners[1], corners[2], color);
    canvasFillTriangle(canvas, corners[0], corners[2], corners[3], color);
    ScreenPoint nose = {centre.x + forwardX * (length + 4.0F),
                        centre.y + forwardY * (length + 4.0F)};
    ScreenPoint wingLeft = {centre.x + sideX * width * 0.7F, centre.y + sideY * width * 0.7F};
    ScreenPoint wingRight = {centre.x - sideX * width * 0.7F, centre.y - sideY * width * 0.7F};
    canvasFillTriangle(canvas, nose, wingLeft, wingRight, FACING_MARK);
}

static void drawHealthBar(Canvas* canvas, const DrawnEntity* entity, float halfExtent) {
    float fraction =
        fixedToFloat(entity->view->health) / fixedToFloat(entity->type->health.maximum);
    float width = fmaxf(2.0F * halfExtent, 16.0F);
    float left = entity->centre.x - width / 2.0F;
    float top = entity->centre.y - halfExtent - 8.0F;
    CanvasColor fill = {(uint8_t)(255.0F * fminf(1.0F, 2.0F - 2.0F * fraction)),
                        (uint8_t)(220.0F * fminf(1.0F, 2.0F * fraction)), 60, 255};
    canvasFillRectangle(canvas, left - 1.0F, top - 1.0F, width + 2.0F, 5.0F, HEALTH_BACK);
    canvasFillRectangle(canvas, left, top, width * fraction, 3.0F, fill);
}

/* Returns half the size of the square that encloses the entity on the screen. */
static float halfExtent(const DrawnEntity* entity, float cell) {
    if (entity->type->placeholder == PLACEHOLDER_BLOCK) {
        return fmaxf((float)entity->type->building.width, (float)entity->type->building.height) *
               cell / 2.0F;
    }
    return entity->radius + 3.0F;
}

static void drawEntity(Canvas* canvas, const Camera* camera, const RenderScene* scene,
                       const DrawnEntity* entity) {
    CanvasColor color = playerColor(scene->map, entity->view->owner);
    uint32_t components = entity->type->components;
    if (entity->type->placeholder == PLACEHOLDER_BLOCK) {
        drawBuilding(canvas, entity, camera->pixelsPerCell, color);
    } else if (entity->type->placeholder == PLACEHOLDER_DISC) {
        drawInfantry(canvas, entity, color);
    } else {
        drawVehicle(canvas, entity, color);
    }
    float extent = halfExtent(entity, camera->pixelsPerCell);
    bool selected = isSelected(scene->overlay, entity->view->entity);
    if (selected) {
        canvasOutlineRectangle(canvas, entity->centre.x - extent - 2.0F,
                               entity->centre.y - extent - 2.0F, 2.0F * extent + 4.0F,
                               2.0F * extent + 4.0F, 1.0F, SELECTION);
    }
    bool damaged = entity->view->health < entity->type->health.maximum;
    if ((components & COMPONENT_HEALTH) && (selected || damaged)) {
        drawHealthBar(canvas, entity, extent);
    }
}

/*
 * Finds the entity in the previous snapshot. Both snapshots list their
 * entities in the order of their index, so a cursor that only moves
 * forward finds every entity in one pass over both lists.
 */
static const EntityView* findPrevious(const WorldSnapshot* previous, uint32_t* cursor,
                                      Handle entity) {
    uint32_t index = handleIndex(entity);
    while (*cursor < previous->entityCount &&
           handleIndex(previous->entities[*cursor].entity) < index) {
        (*cursor)++;
    }
    if (*cursor < previous->entityCount &&
        handleEquals(previous->entities[*cursor].entity, entity)) {
        return &previous->entities[*cursor];
    }
    return NULL;
}

static DrawnEntity placeEntity(const Camera* camera, const RenderScene* scene,
                               const EntityView* before, const EntityView* after) {
    float x = fixedToFloat(after->position.x);
    float y = fixedToFloat(after->position.y);
    float z = fixedToFloat(after->position.z);
    float facing = angleToRadians(after->facing);
    if (before != NULL) {
        float blend = scene->blend;
        x = fixedToFloat(before->position.x) + (x - fixedToFloat(before->position.x)) * blend;
        y = fixedToFloat(before->position.y) + (y - fixedToFloat(before->position.y)) * blend;
        float turn = (float)angleDifference(before->facing, after->facing);
        facing = angleToRadians(before->facing) + turn * TWO_PI / 65536.0F * blend;
    }
    const EntityDefinition* type = &scene->definitions->entityTypes[after->entityType];
    return (DrawnEntity){
        .view = after,
        .type = type,
        .centre = cameraToScreen(camera, x, y, z),
        .facing = facing,
        .radius = fixedToFloat(type->radius) * camera->pixelsPerCell,
    };
}

static void drawShot(Canvas* canvas, const Camera* camera, const RenderScene* scene,
                     const DrawnEntity* entity) {
    const EntityView* view = entity->view;
    if (view->lastShotTick == 0 || scene->current->tick - view->lastShotTick >= SHOT_TICKS) {
        return;
    }
    ScreenPoint hit = cameraToScreen(camera, fixedToFloat(view->shotAt.x),
                                     fixedToFloat(view->shotAt.y), fixedToFloat(view->shotAt.z));
    canvasDrawLine(canvas, entity->centre, hit, 1.5F, SHOT);
    canvasFillCircle(canvas, hit, 3.0F, SHOT);
}

static void drawEntities(Canvas* canvas, const Camera* camera, const RenderScene* scene) {
    uint32_t cursor = 0;
    for (uint32_t index = 0; index < scene->current->entityCount; index++) {
        const EntityView* after = &scene->current->entities[index];
        const EntityView* before = findPrevious(scene->previous, &cursor, after->entity);
        DrawnEntity entity = placeEntity(camera, scene, before, after);
        drawEntity(canvas, camera, scene, &entity);
        drawShot(canvas, camera, scene, &entity);
    }
}

static void drawOverlay(Canvas* canvas, const Camera* camera, const RenderOverlay* overlay) {
    if (overlay->markerVisible) {
        ScreenPoint centre = cameraToScreen(camera, overlay->markerX, overlay->markerY, 0.0F);
        float size = 10.0F * (1.0F - overlay->markerFade) + 3.0F;
        CanvasColor color = overlay->markerIsAttack ? ATTACK_MARKER : MOVE_MARKER;
        canvasDrawLine(canvas, (ScreenPoint){centre.x - size, centre.y - size},
                       (ScreenPoint){centre.x + size, centre.y + size}, 2.5F, color);
        canvasDrawLine(canvas, (ScreenPoint){centre.x - size, centre.y + size},
                       (ScreenPoint){centre.x + size, centre.y - size}, 2.5F, color);
    }
    if (overlay->boxVisible) {
        float left = fminf(overlay->boxCorner.x, overlay->boxOtherCorner.x);
        float top = fminf(overlay->boxCorner.y, overlay->boxOtherCorner.y);
        float width = fabsf(overlay->boxCorner.x - overlay->boxOtherCorner.x);
        float height = fabsf(overlay->boxCorner.y - overlay->boxOtherCorner.y);
        canvasFillRectangle(canvas, left, top, width, height, BOX_FILL);
        canvasOutlineRectangle(canvas, left, top, width, height, 1.0F, BOX_EDGE);
    }
}

void renderFrame(Platform* platform, Canvas* canvas, const Camera* camera,
                 const RenderScene* scene) {
    if (!canvasResize(canvas, (int)camera->viewWidth, (int)camera->viewHeight)) {
        return;
    }
    canvasClear(canvas, BACKGROUND);
    drawTerrain(canvas, camera, scene);
    drawEntities(canvas, camera, scene);
    drawOverlay(canvas, camera, scene->overlay);
    platformPresentImage(platform, (const uint8_t*)canvas->pixels, canvas->width, canvas->height);
}

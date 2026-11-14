#include "render/renderer.h"

#include "data/terrainWeights.h"
#include "platform/graphics.h"
#include "render/atlas.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    /* A frame holds at most this many quads, which is about sixteen for every entity. */
    QUAD_CAPACITY = 65536,
    PATH_CAPACITY = 512,
};

_Static_assert(TERRAIN_SET_MAX_MATERIALS <= GRAPHICS_MAX_MATERIALS,
               "the terrain shader must be able to blend every material of a terrain set");

static const Color WHITE = {255, 255, 255, 255};
static const Color OUTLINE = {16, 16, 18, 255};
static const Color FACING_MARK = {250, 250, 240, 255};
static const Color SELECTION = {250, 250, 250, 255};
static const Color HEALTH_BACK = {20, 20, 20, 220};
static const Color SHOT = {255, 236, 150, 255};
static const Color BOX_FILL = {120, 220, 120, 40};
static const Color BOX_EDGE = {140, 240, 140, 255};
static const Color MOVE_MARKER = {120, 240, 120, 255};
static const Color ATTACK_MARKER = {250, 80, 70, 255};
/* The middle ring of a building is the owner's colour at three fifths of its brightness. */
static const Color DARKER = {153, 153, 153, 255};
static const uint8_t BACKGROUND[3] = {18, 20, 24};

/* A shot stays visible for this many ticks after it was fired. */
static const uint32_t SHOT_TICKS = 2;

static const float TWO_PI = 6.28318531F;

/* An entity as it appears in this frame, between the two snapshots. */
typedef struct DrawnEntity {
    const EntityView* view;
    const EntityDefinition* type;
    float x;
    float y;
    float facing;
    ScreenPoint centre;
    /* Entities lower on the screen stand nearer to the viewer and are drawn later. */
    float depth;
    /* The rectangle on the screen that encloses the entity's shape. */
    float left;
    float top;
    float right;
    float bottom;
} DrawnEntity;

struct Renderer {
    Platform* platform;
    Atlas atlas;
    GraphicsTexture* atlasColors;
    GraphicsTexture* atlasMasks;
    GraphicsTerrain* terrain;
    SpriteBatch batch;
    DrawnEntity* drawn;
    uint32_t drawnCount;
};

static float fixedToFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static float angleToRadians(Angle angle) {
    return (float)angle * TWO_PI / 65536.0F;
}

/* Loads the image of every material. All of them must have the same size. */
static bool loadMaterialImages(const TerrainSet* set, const char* gameFolder,
                               GraphicsImage* images) {
    for (uint32_t material = 0; material < set->materialCount; material++) {
        char path[PATH_CAPACITY];
        snprintf(path, sizeof path, "%s/%s", gameFolder, set->materials[material].texture);
        if (!graphicsLoadImage(path, &images[material])) {
            return false;
        }
        if (images[material].width != images[0].width ||
            images[material].height != images[0].height) {
            fprintf(stderr, "phantom: %s must be as large as the first material's image\n", path);
            return false;
        }
    }
    return true;
}

static float* convertHeights(const GameMap* map) {
    size_t cornerCount = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    float* heights = malloc(sizeof(float) * cornerCount);
    for (size_t corner = 0; heights != NULL && corner < cornerCount; corner++) {
        heights[corner] = fixedToFloat(map->cornerHeights[corner]);
    }
    return heights;
}

/* Uploads the terrain. The images, weights and heights are only needed until then. */
static bool uploadTerrain(Renderer* renderer, const GameMap* map, const TerrainSet* set,
                          const char* gameFolder) {
    GraphicsImage images[TERRAIN_SET_MAX_MATERIALS] = {0};
    TerrainWeights weights = {0};
    float* heights = convertHeights(map);
    bool ready = heights != NULL && loadMaterialImages(set, gameFolder, images) &&
                 terrainWeightsGenerate(map, set, &weights);
    if (ready) {
        GraphicsTerrainInfo info = {
            .width = map->width,
            .height = map->height,
            .cornerHeights = heights,
            .materialCount = set->materialCount,
            .materialImages = images,
            .weightsPerCell = weights.weightsPerCell,
            .weights = weights.bytes,
            .noiseStrength = fixedToFloat(set->borderNoise),
        };
        for (uint32_t material = 0; material < set->materialCount; material++) {
            info.materialScales[material] = fixedToFloat(set->materials[material].scale);
        }
        renderer->terrain = graphicsCreateTerrain(renderer->platform, &info);
        ready = renderer->terrain != NULL;
    }
    for (uint32_t material = 0; material < set->materialCount; material++) {
        graphicsFreeImage(&images[material]);
    }
    terrainWeightsRelease(&weights);
    free(heights);
    return ready;
}

/* Generates the placeholder atlas and uploads it. The images in main memory are freed then. */
static bool uploadAtlas(Renderer* renderer) {
    if (!atlasGenerate(&renderer->atlas)) {
        return false;
    }
    renderer->atlasColors = graphicsCreateTexture(renderer->platform, &renderer->atlas.colors);
    renderer->atlasMasks = graphicsCreateTexture(renderer->platform, &renderer->atlas.masks);
    atlasRelease(&renderer->atlas);
    return renderer->atlasColors != NULL && renderer->atlasMasks != NULL;
}

Renderer* rendererCreate(Platform* platform, const GameMap* map, const TerrainSet* terrainSet,
                         const char* gameFolder) {
    Renderer* renderer = calloc(1, sizeof *renderer);
    if (renderer == NULL) {
        return NULL;
    }
    renderer->platform = platform;
    renderer->drawn = malloc(sizeof(DrawnEntity) * WORLD_MAX_ENTITIES);
    bool ready = renderer->drawn != NULL && spriteBatchCreate(&renderer->batch, QUAD_CAPACITY) &&
                 uploadAtlas(renderer) && uploadTerrain(renderer, map, terrainSet, gameFolder);
    if (!ready) {
        fprintf(stderr, "phantom: the renderer could not be created\n");
        rendererDestroy(renderer);
        return NULL;
    }
    return renderer;
}

void rendererDestroy(Renderer* renderer) {
    graphicsDestroyTerrain(renderer->platform, renderer->terrain);
    graphicsDestroyTexture(renderer->platform, renderer->atlasColors);
    graphicsDestroyTexture(renderer->platform, renderer->atlasMasks);
    spriteBatchDestroy(&renderer->batch);
    free(renderer->drawn);
    free(renderer);
}

static Color playerColor(const GameMap* map, uint8_t player) {
    const MapPlayer* slot = &map->players[player < map->playerCount ? player : 0];
    return (Color){slot->red, slot->green, slot->blue, 255};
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

/* Projects the corners of a rectangle on the ground, given by its centre and two half axes. */
static void projectRectangle(const Camera* camera, float x, float y, float alongX, float alongY,
                             float acrossX, float acrossY, ScreenPoint corners[4]) {
    corners[0] = cameraToScreen(camera, x + alongX + acrossX, y + alongY + acrossY, 0.0F);
    corners[1] = cameraToScreen(camera, x + alongX - acrossX, y + alongY - acrossY, 0.0F);
    corners[2] = cameraToScreen(camera, x - alongX - acrossX, y - alongY - acrossY, 0.0F);
    corners[3] = cameraToScreen(camera, x - alongX + acrossX, y - alongY + acrossY, 0.0F);
}

/* Sets the enclosing rectangle: the footprint of a building, or a square around a unit. */
static void encloseEntity(const Camera* camera, DrawnEntity* entity) {
    if (entity->type->components & COMPONENT_BUILDING) {
        ScreenPoint corners[4];
        projectRectangle(camera, entity->x, entity->y, (float)entity->type->building.width / 2.0F,
                         0.0F, 0.0F, (float)entity->type->building.height / 2.0F, corners);
        entity->left = entity->right = corners[0].x;
        entity->top = entity->bottom = corners[0].y;
        for (int corner = 1; corner < 4; corner++) {
            entity->left = fminf(entity->left, corners[corner].x);
            entity->right = fmaxf(entity->right, corners[corner].x);
            entity->top = fminf(entity->top, corners[corner].y);
            entity->bottom = fmaxf(entity->bottom, corners[corner].y);
        }
        return;
    }
    float extent = fixedToFloat(entity->type->radius) * camera->pixelsPerCell + 3.0F;
    entity->left = entity->centre.x - extent;
    entity->right = entity->centre.x + extent;
    entity->top = entity->centre.y - extent;
    entity->bottom = entity->centre.y + extent;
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
    DrawnEntity entity = {
        .view = after,
        .type = &scene->definitions->entityTypes[after->entityType],
        .x = x,
        .y = y,
        .facing = facing,
        .centre = cameraToScreen(camera, x, y, z),
        .depth = cameraToScreen(camera, x, y, 0.0F).y,
    };
    encloseEntity(camera, &entity);
    return entity;
}

/* Orders entities from the back of the view to the front, and by index where depths are equal. */
static int compareDepth(const void* first, const void* second) {
    const DrawnEntity* a = first;
    const DrawnEntity* b = second;
    if (a->depth != b->depth) {
        return a->depth < b->depth ? -1 : 1;
    }
    uint32_t indexA = handleIndex(a->view->entity);
    uint32_t indexB = handleIndex(b->view->entity);
    return indexA < indexB ? -1 : (indexA > indexB ? 1 : 0);
}

static void placeEntities(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    uint32_t cursor = 0;
    renderer->drawnCount = 0;
    for (uint32_t index = 0; index < scene->current->entityCount; index++) {
        const EntityView* after = &scene->current->entities[index];
        const EntityView* before = findPrevious(scene->previous, &cursor, after->entity);
        renderer->drawn[renderer->drawnCount++] = placeEntity(camera, scene, before, after);
    }
    qsort(renderer->drawn, renderer->drawnCount, sizeof(DrawnEntity), compareDepth);
}

/* A building is its footprint with a dark edge, a darker ring and a bright middle. */
static void drawBuilding(Renderer* renderer, const Camera* camera, const DrawnEntity* entity,
                         Color owner) {
    const Atlas* atlas = &renderer->atlas;
    float halfWidth = (float)entity->type->building.width / 2.0F;
    float halfHeight = (float)entity->type->building.height / 2.0F;
    float edge = 2.0F / camera->pixelsPerCell;
    ScreenPoint corners[4];
    projectRectangle(camera, entity->x, entity->y, halfWidth, 0.0F, 0.0F, halfHeight, corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->plain, OUTLINE, WHITE);
    projectRectangle(camera, entity->x, entity->y, halfWidth - edge, 0.0F, 0.0F, halfHeight - edge,
                     corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->owned, DARKER, owner);
    projectRectangle(camera, entity->x, entity->y, halfWidth / 2.0F, 0.0F, 0.0F, halfHeight / 2.0F,
                     corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->owned, WHITE, owner);
}

/* Infantry is a disc with a mark that points the way it faces. */
static void drawInfantry(Renderer* renderer, const Camera* camera, const DrawnEntity* entity,
                         Color owner) {
    float radius = fixedToFloat(entity->type->radius) * camera->pixelsPerCell + 1.5F;
    spriteBatchAddRectangle(&renderer->batch, entity->centre.x - radius, entity->centre.y - radius,
                            2.0F * radius, 2.0F * radius, renderer->atlas.disc, WHITE, owner);
    /* The facing is a direction on the ground, so the mark follows its projection. */
    ScreenPoint ahead = cameraToScreen(camera, entity->x + cosf(entity->facing),
                                       entity->y + sinf(entity->facing), 0.0F);
    ScreenPoint ground = cameraToScreen(camera, entity->x, entity->y, 0.0F);
    float directionX = ahead.x - ground.x;
    float directionY = ahead.y - ground.y;
    float length = sqrtf(directionX * directionX + directionY * directionY);
    float reach = radius + 1.5F;
    ScreenPoint tip = {entity->centre.x + directionX / length * reach,
                       entity->centre.y + directionY / length * reach};
    spriteBatchAddLine(&renderer->batch, entity->centre, tip, 2.5F, renderer->atlas.plain,
                       FACING_MARK);
}

/* A vehicle is a long body on the ground with a light wedge at its front. */
static void drawVehicle(Renderer* renderer, const Camera* camera, const DrawnEntity* entity,
                        Color owner) {
    const Atlas* atlas = &renderer->atlas;
    float radius = fixedToFloat(entity->type->radius);
    float forwardX = cosf(entity->facing);
    float forwardY = sinf(entity->facing);
    float length = radius * 1.15F;
    float width = radius * 0.8F;
    float edge = 1.5F / camera->pixelsPerCell;
    ScreenPoint corners[4];
    projectRectangle(camera, entity->x, entity->y, forwardX * (length + edge),
                     forwardY * (length + edge), -forwardY * (width + edge),
                     forwardX * (width + edge), corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->plain, OUTLINE, WHITE);
    projectRectangle(camera, entity->x, entity->y, forwardX * length, forwardY * length,
                     -forwardY * width, forwardX * width, corners);
    spriteBatchAddQuad(&renderer->batch, corners, atlas->owned, WHITE, owner);
    float nose = length + 4.0F / camera->pixelsPerCell;
    float wing = width * 0.7F;
    ScreenPoint wedge[4] = {
        cameraToScreen(camera, entity->x + forwardX * nose, entity->y + forwardY * nose, 0.0F),
        cameraToScreen(camera, entity->x - forwardY * wing, entity->y + forwardX * wing, 0.0F),
        cameraToScreen(camera, entity->x + forwardY * wing, entity->y - forwardX * wing, 0.0F),
    };
    wedge[3] = wedge[2];
    spriteBatchAddQuad(&renderer->batch, wedge, atlas->plain, FACING_MARK, WHITE);
}

static void drawBody(Renderer* renderer, const Camera* camera, const RenderScene* scene,
                     const DrawnEntity* entity) {
    Color owner = playerColor(scene->map, entity->view->owner);
    if (entity->type->placeholder == PLACEHOLDER_BLOCK) {
        drawBuilding(renderer, camera, entity, owner);
    } else if (entity->type->placeholder == PLACEHOLDER_DISC) {
        drawInfantry(renderer, camera, entity, owner);
    } else {
        drawVehicle(renderer, camera, entity, owner);
    }
}

static void drawShot(Renderer* renderer, const Camera* camera, const RenderScene* scene,
                     const DrawnEntity* entity) {
    const EntityView* view = entity->view;
    if (view->lastShotTick == 0 || scene->current->tick - view->lastShotTick >= SHOT_TICKS) {
        return;
    }
    ScreenPoint hit = cameraToScreen(camera, fixedToFloat(view->shotAt.x),
                                     fixedToFloat(view->shotAt.y), fixedToFloat(view->shotAt.z));
    spriteBatchAddLine(&renderer->batch, entity->centre, hit, 1.5F, renderer->atlas.plain, SHOT);
    spriteBatchAddRectangle(&renderer->batch, hit.x - 3.0F, hit.y - 3.0F, 6.0F, 6.0F,
                            renderer->atlas.dot, SHOT, WHITE);
}

/* Draws the border of a rectangle as four thin rectangles. */
static void outlineRectangle(Renderer* renderer, float left, float top, float width, float height,
                             Color color) {
    AtlasRegion plain = renderer->atlas.plain;
    SpriteBatch* batch = &renderer->batch;
    spriteBatchAddRectangle(batch, left, top, width, 1.0F, plain, color, WHITE);
    spriteBatchAddRectangle(batch, left, top + height - 1.0F, width, 1.0F, plain, color, WHITE);
    spriteBatchAddRectangle(batch, left, top + 1.0F, 1.0F, height - 2.0F, plain, color, WHITE);
    spriteBatchAddRectangle(batch, left + width - 1.0F, top + 1.0F, 1.0F, height - 2.0F, plain,
                            color, WHITE);
}

static void drawHealthBar(Renderer* renderer, const DrawnEntity* entity) {
    float fraction =
        fixedToFloat(entity->view->health) / fixedToFloat(entity->type->health.maximum);
    float width = fmaxf(entity->right - entity->left, 16.0F);
    float left = entity->centre.x - width / 2.0F;
    float top = entity->top - 8.0F;
    Color fill = {(uint8_t)(255.0F * fminf(1.0F, 2.0F - 2.0F * fraction)),
                  (uint8_t)(220.0F * fminf(1.0F, 2.0F * fraction)), 60, 255};
    AtlasRegion plain = renderer->atlas.plain;
    spriteBatchAddRectangle(&renderer->batch, left - 1.0F, top - 1.0F, width + 2.0F, 5.0F, plain,
                            HEALTH_BACK, WHITE);
    spriteBatchAddRectangle(&renderer->batch, left, top, width * fraction, 3.0F, plain, fill,
                            WHITE);
}

static bool isSelected(const RenderOverlay* overlay, Handle entity) {
    for (uint32_t index = 0; index < overlay->selectionCount; index++) {
        if (handleEquals(overlay->selection[index], entity)) {
            return true;
        }
    }
    return false;
}

/* Selected entities show a frame and a health bar, and damaged entities always show the bar. */
static void drawMarks(Renderer* renderer, const RenderScene* scene, const DrawnEntity* entity) {
    bool selected = isSelected(scene->overlay, entity->view->entity);
    if (selected) {
        outlineRectangle(renderer, entity->left - 2.0F, entity->top - 2.0F,
                         entity->right - entity->left + 4.0F, entity->bottom - entity->top + 4.0F,
                         SELECTION);
    }
    bool damaged = entity->view->health < entity->type->health.maximum;
    if ((entity->type->components & COMPONENT_HEALTH) && (selected || damaged)) {
        drawHealthBar(renderer, entity);
    }
}

static void drawOverlay(Renderer* renderer, const Camera* camera, const RenderOverlay* overlay) {
    AtlasRegion plain = renderer->atlas.plain;
    if (overlay->markerVisible) {
        ScreenPoint centre = cameraToScreen(camera, overlay->markerX, overlay->markerY, 0.0F);
        float size = 10.0F * (1.0F - overlay->markerFade) + 3.0F;
        Color color = overlay->markerIsAttack ? ATTACK_MARKER : MOVE_MARKER;
        spriteBatchAddLine(&renderer->batch, (ScreenPoint){centre.x - size, centre.y - size},
                           (ScreenPoint){centre.x + size, centre.y + size}, 2.5F, plain, color);
        spriteBatchAddLine(&renderer->batch, (ScreenPoint){centre.x - size, centre.y + size},
                           (ScreenPoint){centre.x + size, centre.y - size}, 2.5F, plain, color);
    }
    if (overlay->boxVisible) {
        float left = fminf(overlay->boxCorner.x, overlay->boxOtherCorner.x);
        float top = fminf(overlay->boxCorner.y, overlay->boxOtherCorner.y);
        float width = fabsf(overlay->boxCorner.x - overlay->boxOtherCorner.x);
        float height = fabsf(overlay->boxCorner.y - overlay->boxOtherCorner.y);
        spriteBatchAddRectangle(&renderer->batch, left, top, width, height, plain, BOX_FILL, WHITE);
        outlineRectangle(renderer, left, top, width, height, BOX_EDGE);
    }
}

void renderFrame(Renderer* renderer, const Camera* camera, const RenderScene* scene) {
    spriteBatchClear(&renderer->batch);
    placeEntities(renderer, camera, scene);
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        drawBody(renderer, camera, scene, &renderer->drawn[index]);
    }
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        drawShot(renderer, camera, scene, &renderer->drawn[index]);
    }
    for (uint32_t index = 0; index < renderer->drawnCount; index++) {
        drawMarks(renderer, scene, &renderer->drawn[index]);
    }
    drawOverlay(renderer, camera, scene->overlay);

    GraphicsFrame frame = {
        .clearColor = {BACKGROUND[0], BACKGROUND[1], BACKGROUND[2]},
        .viewWidth = camera->viewWidth,
        .viewHeight = camera->viewHeight,
        .terrain = renderer->terrain,
        .atlasColors = renderer->atlasColors,
        .atlasMasks = renderer->atlasMasks,
        .vertices = renderer->batch.vertices,
        .quadCount = renderer->batch.quadCount,
    };
    cameraWorldToClip(camera, frame.worldToClip);
    graphicsDrawFrame(renderer->platform, &frame);
}

#include "strategy/interface/placement.h"

#include <math.h>

/* A footprint on the grid: its first cell and its size in cells. */
typedef struct Area {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} Area;

/* The footprint of a building in the snapshot, found as the simulation finds it. */
static Area buildingArea(const EntityDefinition* type, const EntityView* entity) {
    return (Area){
        fixedFloor(entity->position.x - fixedFromRatio(type->building.width, 2)),
        fixedFloor(entity->position.y - fixedFromRatio(type->building.height, 2)),
        type->building.width,
        type->building.height,
    };
}

static int32_t larger(int32_t first, int32_t second) {
    return first > second ? first : second;
}

/* Returns how many cells lie between two areas along the axis on which they are farthest apart. */
static int32_t areaGap(Area first, Area second) {
    int32_t gapX = larger(first.x - (second.x + second.width), second.x - (first.x + first.width));
    int32_t gapY =
        larger(first.y - (second.y + second.height), second.y - (first.y + first.height));
    return larger(larger(gapX, gapY), 0);
}

void placementCorner(const EntityDefinition* type, float x, float y, int32_t* cornerX,
                     int32_t* cornerY) {
    *cornerX = (int32_t)floorf(x - (float)type->building.width / 2.0F + 0.5F);
    *cornerY = (int32_t)floorf(y - (float)type->building.height / 2.0F + 0.5F);
}

/* Tells whether a cell lies on the map, is buildable and holds no resources now. */
static bool cellIsOpen(const InterfaceView* view, int32_t x, int32_t y) {
    const GameMap* map = view->map;
    if (x < 0 || y < 0 || x >= (int32_t)map->width || y >= (int32_t)map->height) {
        return false;
    }
    uint32_t cell = (uint32_t)y * map->width + (uint32_t)x;
    if (!view->definitions->terrainClasses[map->terrain[cell]].buildable) {
        return false;
    }
    int32_t field = mapFieldOfCell(map, cell);
    const WorldSnapshot* snapshot = view->snapshot;
    return field < 0 || (uint32_t)field >= snapshot->resourceCount ||
           snapshot->resourceAmounts[field] == 0;
}

/* Clears the bits of the cells of the preview that lie in the area. */
static void blockArea(RenderPlacement* preview, Area area) {
    for (uint32_t row = 0; row < preview->height; row++) {
        for (uint32_t column = 0; column < preview->width; column++) {
            int32_t x = preview->x + (int32_t)column;
            int32_t y = preview->y + (int32_t)row;
            if (x >= area.x && x < area.x + area.width && y >= area.y && y < area.y + area.height) {
                preview->freeCells &= ~((uint64_t)1 << (row * preview->width + column));
            }
        }
    }
}

/* Blocks the cells under buildings and units, and finds the player's buildings nearby. */
static void checkEntities(const InterfaceView* view, uint8_t player, RenderPlacement* preview) {
    Area footprint = {preview->x, preview->y, (int32_t)preview->width, (int32_t)preview->height};
    uint32_t distance = view->definitions->rules.placementDistance;
    const WorldSnapshot* snapshot = view->snapshot;
    for (uint32_t index = 0; index < snapshot->entityCount; index++) {
        const EntityView* entity = &snapshot->entities[index];
        const EntityDefinition* type = &view->definitions->entityTypes[entity->entityType];
        if (type->components & COMPONENT_BUILDING) {
            Area area = buildingArea(type, entity);
            blockArea(preview, area);
            preview->near |=
                entity->owner == player && areaGap(footprint, area) <= (int32_t)distance;
        } else if (type->components & COMPONENT_MOVEMENT) {
            Area cell = {fixedFloor(entity->position.x), fixedFloor(entity->position.y), 1, 1};
            blockArea(preview, cell);
        }
    }
}

void placementPreview(const InterfaceView* view, uint8_t player, uint16_t entityType,
                      int32_t cornerX, int32_t cornerY, RenderPlacement* preview) {
    const EntityDefinition* type = &view->definitions->entityTypes[entityType];
    *preview = (RenderPlacement){
        .visible = true,
        .x = cornerX,
        .y = cornerY,
        .width = type->building.width,
        .height = type->building.height,
    };
    for (uint32_t row = 0; row < preview->height; row++) {
        for (uint32_t column = 0; column < preview->width; column++) {
            if (cellIsOpen(view, cornerX + (int32_t)column, cornerY + (int32_t)row)) {
                preview->freeCells |= (uint64_t)1 << (row * preview->width + column);
            }
        }
    }
    checkEntities(view, player, preview);
}

bool placementFits(const RenderPlacement* preview) {
    uint32_t cellCount = preview->width * preview->height;
    uint64_t all = cellCount >= 64 ? UINT64_MAX : ((uint64_t)1 << cellCount) - 1;
    return preview->near && (preview->freeCells & all) == all;
}

#include "strategy/simulation/worldQueries.h"

#include "strategy/simulation/systems.h"

#include <stdlib.h>

/* A route's cost counts sixteenths of a terrain cost for every tenth of a straight step. */
static const uint32_t COST_PER_PLAIN_CELL = 16 * ROUTE_STRAIGHT_STEP;

bool entitySetHas(const EntitySet* set, uint32_t index) {
    return (set->bits[index / 8] >> (index % 8) & 1U) != 0;
}

void entitySetAdd(EntitySet* set, uint32_t index) {
    set->bits[index / 8] = (uint8_t)(set->bits[index / 8] | 1U << (index % 8));
}

WorldPosition worldFootprintCentre(const World* world, uint16_t entityType, int32_t x, int32_t y) {
    const BuildingDefinition* building = &world->definitions.entityTypes[entityType].building;
    return (WorldPosition){
        fixedFromInt(x) + fixedFromRatio(building->width, 2),
        fixedFromInt(y) + fixedFromRatio(building->height, 2),
        0,
    };
}

/* Tells whether no building covers the cells around the footprint, so units can pass. */
static bool hasFreeMargin(const World* world, int32_t x, int32_t y, uint32_t width,
                          uint32_t height) {
    for (int32_t row = y - 1; row <= y + (int32_t)height; row++) {
        for (int32_t column = x - 1; column <= x + (int32_t)width; column++) {
            uint32_t cell = gridCell(&world->grid, column, row);
            if (cell != GRID_OUTSIDE && world->grid.buildingCover[cell] != 0) {
                return false;
            }
        }
    }
    return true;
}

static bool fitsAt(const World* world, uint8_t player, uint16_t entityType, int32_t x, int32_t y) {
    const BuildingDefinition* building = &world->definitions.entityTypes[entityType].building;
    return worldCanPlace(world, player, entityType,
                         worldFootprintCentre(world, entityType, x, y)) &&
           hasFreeMargin(world, x, y, building->width, building->height);
}

bool worldFindPlacement(const World* world, uint8_t player, uint16_t entityType, int32_t x,
                        int32_t y, uint32_t reach, int32_t* footprintX, int32_t* footprintY) {
    if (entityType >= world->definitions.entityTypeCount ||
        !(world->definitions.entityTypes[entityType].components & COMPONENT_BUILDING)) {
        return false;
    }
    const BuildingDefinition* building = &world->definitions.entityTypes[entityType].building;
    /* The cell (x, y) is the wanted middle, so the footprint starts half its size before it. */
    int32_t originX = x - building->width / 2;
    int32_t originY = y - building->height / 2;
    for (int32_t ring = 0; ring <= (int32_t)reach; ring++) {
        for (int32_t stepY = -ring; stepY <= ring; stepY++) {
            for (int32_t stepX = -ring; stepX <= ring; stepX++) {
                bool onRing = abs(stepX) == ring || abs(stepY) == ring;
                if (onRing && fitsAt(world, player, entityType, originX + stepX, originY + stepY)) {
                    *footprintX = originX + stepX;
                    *footprintY = originY + stepY;
                    return true;
                }
            }
        }
    }
    return false;
}

/* What worldNearestField looks for, and the nearest field found so far. */
typedef struct NearestFieldSearch {
    int32_t resourceType;
    WorldPosition point;
    int32_t nearest;
    int64_t nearestDistance;
} NearestFieldSearch;

/*
 * Weighs the fields of one square of the index. A field wins when it lies
 * nearer, or as near and earlier in the list, whose fields run in the
 * order of their cells, so the answer is that of a walk over the list.
 */
static void weighSquare(const World* world, uint32_t square, void* context) {
    NearestFieldSearch* search = context;
    const ResourceFields* fields = &world->resources;
    for (uint32_t entry = fields->bucketStarts[square]; entry < fields->bucketStarts[square + 1];
         entry++) {
        uint32_t field = fields->bucketFields[entry];
        if (fields->amounts[field] == 0 ||
            (search->resourceType >= 0 && fields->types[field] != (uint32_t)search->resourceType)) {
            continue;
        }
        WorldPosition centre = cellCentre(&world->grid, fields->cells[field], 0);
        int64_t distanceX = (int64_t)centre.x - search->point.x;
        int64_t distanceY = (int64_t)centre.y - search->point.y;
        int64_t distance = distanceX * distanceX + distanceY * distanceY;
        if (distance < search->nearestDistance ||
            (distance == search->nearestDistance && (int32_t)field < search->nearest)) {
            search->nearest = (int32_t)field;
            search->nearestDistance = distance;
        }
    }
}

int32_t worldNearestField(const World* world, int32_t resourceType, WorldPosition point) {
    NearestFieldSearch search = {resourceType, point, -1, INT64_MAX};
    visitFieldSquares(world, point, &search.nearestDistance, weighSquare, &search);
    return search.nearest;
}

bool threatMapCreate(ThreatMap* map, const World* world) {
    map->columns = (world->grid.width + THREAT_SQUARE_EDGE - 1) / THREAT_SQUARE_EDGE;
    map->rows = (world->grid.height + THREAT_SQUARE_EDGE - 1) / THREAT_SQUARE_EDGE;
    map->values = calloc((size_t)map->columns * map->rows, sizeof(uint32_t));
    return map->values != NULL;
}

void threatMapDestroy(ThreatMap* map) {
    free(map->values);
    *map = (ThreatMap){0};
}

uint32_t worldTypeFirepower(const World* world, uint16_t entityType) {
    const EntityDefinition* type = &world->definitions.entityTypes[entityType];
    if (!(type->components & COMPONENT_WEAPON)) {
        return 0;
    }
    uint32_t cooldown = type->weapon.cooldownTicks > 0 ? type->weapon.cooldownTicks : 1;
    uint64_t perSecond =
        (uint64_t)fixedFloor(type->weapon.damage) * world->definitions.ticksPerSecond;
    return (uint32_t)(perSecond / cooldown);
}

/* Returns an entity's damage per second, or zero when it cannot fire, like a building without
 * power. */
static uint32_t firepowerOf(const World* world, uint32_t index) {
    return isUnpowered(world, index) ? 0 : worldTypeFirepower(world, world->entityTypes[index]);
}

void threatMapBuild(ThreatMap* map, const World* world, uint8_t player, const EntitySet* visible) {
    size_t squareCount = (size_t)map->columns * map->rows;
    for (size_t square = 0; square < squareCount; square++) {
        map->values[square] = 0;
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || record->dying || world->owners[index] == player ||
            !entitySetHas(visible, index)) {
            continue;
        }
        uint32_t column = (uint32_t)fixedFloor(world->positions[index].x) / THREAT_SQUARE_EDGE;
        uint32_t row = (uint32_t)fixedFloor(world->positions[index].y) / THREAT_SQUARE_EDGE;
        if (column < map->columns && row < map->rows) {
            map->values[row * map->columns + column] += firepowerOf(world, index);
        }
    }
}

uint32_t threatMapAt(const ThreatMap* map, int32_t x, int32_t y, uint32_t radius) {
    int32_t firstColumn = (x - (int32_t)radius) / THREAT_SQUARE_EDGE;
    int32_t lastColumn = (x + (int32_t)radius) / THREAT_SQUARE_EDGE;
    int32_t firstRow = (y - (int32_t)radius) / THREAT_SQUARE_EDGE;
    int32_t lastRow = (y + (int32_t)radius) / THREAT_SQUARE_EDGE;
    uint32_t total = 0;
    for (int32_t row = firstRow < 0 ? 0 : firstRow; row <= lastRow && row < (int32_t)map->rows;
         row++) {
        for (int32_t column = firstColumn < 0 ? 0 : firstColumn;
             column <= lastColumn && column < (int32_t)map->columns; column++) {
            total += map->values[(uint32_t)row * map->columns + (uint32_t)column];
        }
    }
    return total;
}

int32_t worldRouteDistance(const World* world, RouteFinder* finder, uint8_t movementClass,
                           uint32_t fromCell, uint32_t toCell, uint32_t budget) {
    uint32_t cellCount = world->grid.width * world->grid.height;
    if (fromCell >= cellCount || toCell >= cellCount ||
        movementClass >= world->grid.movementClassCount) {
        return -1;
    }
    routeSearchBegin(finder, &world->grid, movementClass, fromCell, toCell);
    if (!routeSearchContinue(finder, &world->grid, &budget) || routeSearchEnd(finder) != toCell) {
        return -1;
    }
    return (int32_t)(routeSearchCost(finder, toCell) / COST_PER_PLAIN_CELL);
}

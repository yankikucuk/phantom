#include "strategy/simulation/clusterMap.h"

#include <stdalign.h>
#include <string.h>

size_t clusterMapMemory(uint32_t width, uint32_t height, uint32_t movementClassCount) {
    size_t count = (size_t)((width + CLUSTER_EDGE - 1) / CLUSTER_EDGE) *
                   ((height + CLUSTER_EDGE - 1) / CLUSTER_EDGE);
    size_t perLayer = count * (CLUSTER_SLOTS * sizeof(ClusterNode) +
                               (size_t)CLUSTER_SLOTS * CLUSTER_SLOTS * sizeof(uint32_t));
    return 2 * count + movementClassCount * perLayer;
}

uint32_t clusterOfCell(const ClusterMap* map, const Grid* grid, uint32_t cell) {
    uint32_t x = cell % grid->width;
    uint32_t y = cell / grid->width;
    return (y / CLUSTER_EDGE) * map->columns + x / CLUSTER_EDGE;
}

RouteArea clusterArea(const ClusterMap* map, const Grid* grid, uint32_t cluster) {
    int32_t left = (int32_t)(cluster % map->columns * CLUSTER_EDGE);
    int32_t bottom = (int32_t)(cluster / map->columns * CLUSTER_EDGE);
    int32_t right = left + CLUSTER_EDGE - 1;
    int32_t top = bottom + CLUSTER_EDGE - 1;
    /* Clusters on the eastern and northern edges of the map may be cut short. */
    right = right < (int32_t)grid->width ? right : (int32_t)grid->width - 1;
    top = top < (int32_t)grid->height ? top : (int32_t)grid->height - 1;
    return (RouteArea){left, bottom, right, top, NULL, 0, 0};
}

uint32_t clusterCost(const ClusterLayer* layer, uint32_t cluster, uint32_t from, uint32_t to) {
    return layer->costs[((size_t)cluster * CLUSTER_SLOTS + from) * CLUSTER_SLOTS + to];
}

static uint32_t sideSlot(ClusterSide side, uint32_t entrance) {
    return (uint32_t)side * CLUSTER_SLOTS_PER_SIDE + entrance;
}

static void clearSide(ClusterLayer* layer, uint32_t cluster, ClusterSide side) {
    for (uint32_t entrance = 0; entrance < CLUSTER_SLOTS_PER_SIDE; entrance++) {
        layer->nodes[cluster * CLUSTER_SLOTS + sideSlot(side, entrance)] =
            (ClusterNode){GRID_OUTSIDE, GRID_OUTSIDE};
    }
}

/* Joins the two cells of an entrance as a pair of nodes. */
static void placeEntrance(ClusterLayer* layer, uint32_t cluster, uint32_t neighbour,
                          ClusterSide side, uint32_t entrance, uint32_t cell,
                          uint32_t neighbourCell) {
    ClusterSide opposite = side == CLUSTER_EAST ? CLUSTER_WEST : CLUSTER_SOUTH;
    uint32_t node = cluster * CLUSTER_SLOTS + sideSlot(side, entrance);
    uint32_t partner = neighbour * CLUSTER_SLOTS + sideSlot(opposite, entrance);
    layer->nodes[node] = (ClusterNode){cell, partner};
    layer->nodes[partner] = (ClusterNode){neighbourCell, node};
}

/*
 * Finds the entrances along the eastern or northern border of a cluster.
 * An entrance is a run of border positions where the cells on both sides
 * can be entered, and its middle cell on each side becomes a node.
 */
static void buildBorder(ClusterMap* map, const Grid* grid, uint8_t movementClass, uint32_t cluster,
                        ClusterSide side) {
    ClusterLayer* layer = &map->layers[movementClass];
    uint32_t neighbour = side == CLUSTER_EAST ? cluster + 1 : cluster + map->columns;
    clearSide(layer, cluster, side);
    clearSide(layer, neighbour, side == CLUSTER_EAST ? CLUSTER_WEST : CLUSTER_SOUTH);
    RouteArea area = clusterArea(map, grid, cluster);
    bool east = side == CLUSTER_EAST;
    int32_t length = east ? area.top - area.bottom + 1 : area.right - area.left + 1;
    uint32_t entrance = 0;
    int32_t runStart = -1;
    for (int32_t position = 0; position <= length; position++) {
        int32_t x = east ? area.right : area.left + position;
        int32_t y = east ? area.bottom + position : area.top;
        uint32_t cell = gridCell(grid, x, y);
        uint32_t across = gridCell(grid, east ? x + 1 : x, east ? y : y + 1);
        bool open = position < length && routeWeight(grid, movementClass, cell) > 0 &&
                    routeWeight(grid, movementClass, across) > 0;
        if (open && runStart < 0) {
            runStart = position;
        }
        if (!open && runStart >= 0) {
            int32_t middle = (runStart + position - 1) / 2;
            int32_t middleX = east ? x : area.left + middle;
            int32_t middleY = east ? area.bottom + middle : y;
            placeEntrance(
                layer, cluster, neighbour, side, entrance++, gridCell(grid, middleX, middleY),
                gridCell(grid, east ? middleX + 1 : middleX, east ? middleY : middleY + 1));
            runStart = -1;
        }
    }
}

/* Rebuilds every border of a cluster for every movement class. */
static void buildBorders(ClusterMap* map, const Grid* grid, uint32_t cluster) {
    uint32_t column = cluster % map->columns;
    uint32_t row = cluster / map->columns;
    for (uint32_t movementClass = 0; movementClass < map->movementClassCount; movementClass++) {
        uint8_t classIndex = (uint8_t)movementClass;
        if (column + 1 < map->columns) {
            buildBorder(map, grid, classIndex, cluster, CLUSTER_EAST);
        }
        if (row + 1 < map->rows) {
            buildBorder(map, grid, classIndex, cluster, CLUSTER_NORTH);
        }
        if (column > 0) {
            buildBorder(map, grid, classIndex, cluster - 1, CLUSTER_EAST);
        }
        if (row > 0) {
            buildBorder(map, grid, classIndex, cluster - map->columns, CLUSTER_NORTH);
        }
    }
}

/* Measures the costs between all nodes of a cluster, with one search inside it from each node. */
static void buildCosts(ClusterMap* map, const Grid* grid, RouteFinder* finder,
                       uint8_t movementClass, uint32_t cluster) {
    ClusterLayer* layer = &map->layers[movementClass];
    const ClusterNode* nodes = layer->nodes + (size_t)cluster * CLUSTER_SLOTS;
    uint32_t* table = layer->costs + (size_t)cluster * CLUSTER_SLOTS * CLUSTER_SLOTS;
    memset(table, 0xff, sizeof(uint32_t) * CLUSTER_SLOTS * CLUSTER_SLOTS);
    RouteQuery query = {.movementClass = movementClass,
                        .goal = GRID_OUTSIDE,
                        .area = clusterArea(map, grid, cluster)};
    for (uint32_t from = 0; from < CLUSTER_SLOTS; from++) {
        if (nodes[from].cell == GRID_OUTSIDE) {
            continue;
        }
        query.start = nodes[from].cell;
        routeSearchComplete(finder, grid, &query);
        for (uint32_t to = 0; to < CLUSTER_SLOTS; to++) {
            table[from * CLUSTER_SLOTS + to] = routeSearchCost(finder, nodes[to].cell);
        }
    }
}

bool clusterMapCreate(ClusterMap* map, Arena* arena, const Grid* grid, RouteFinder* finder) {
    *map = (ClusterMap){
        .columns = (grid->width + CLUSTER_EDGE - 1) / CLUSTER_EDGE,
        .rows = (grid->height + CLUSTER_EDGE - 1) / CLUSTER_EDGE,
        .movementClassCount = grid->movementClassCount,
    };
    map->count = map->columns * map->rows;
    map->dirty = arenaAllocate(arena, map->count, 1);
    map->changed = arenaAllocate(arena, map->count, 1);
    if (map->dirty == NULL || map->changed == NULL) {
        return false;
    }
    for (uint32_t movementClass = 0; movementClass < map->movementClassCount; movementClass++) {
        ClusterLayer* layer = &map->layers[movementClass];
        size_t nodeCount = (size_t)map->count * CLUSTER_SLOTS;
        layer->nodes = arenaAllocate(arena, sizeof(ClusterNode) * nodeCount, alignof(ClusterNode));
        layer->costs =
            arenaAllocate(arena, sizeof(uint32_t) * nodeCount * CLUSTER_SLOTS, alignof(uint32_t));
        if (layer->nodes == NULL || layer->costs == NULL) {
            return false;
        }
        memset(layer->nodes, 0xff, sizeof(ClusterNode) * nodeCount);
    }
    memset(map->dirty, 1, map->count);
    map->anyDirty = true;
    clusterMapUpdate(map, grid, finder);
    return true;
}

void clusterMapMarkArea(ClusterMap* map, int32_t x, int32_t y, uint32_t width, uint32_t height) {
    int32_t lastX = x + (int32_t)width - 1;
    int32_t lastY = y + (int32_t)height - 1;
    int32_t limitX = (int32_t)map->columns * CLUSTER_EDGE - 1;
    int32_t limitY = (int32_t)map->rows * CLUSTER_EDGE - 1;
    x = x < 0 ? 0 : x;
    y = y < 0 ? 0 : y;
    lastX = lastX > limitX ? limitX : lastX;
    lastY = lastY > limitY ? limitY : lastY;
    for (int32_t row = y / CLUSTER_EDGE; row <= lastY / CLUSTER_EDGE && lastY >= y; row++) {
        for (int32_t column = x / CLUSTER_EDGE; column <= lastX / CLUSTER_EDGE && lastX >= x;
             column++) {
            map->dirty[(uint32_t)row * map->columns + (uint32_t)column] = 1;
            map->anyDirty = true;
        }
    }
}

/* Marks a cluster and its four neighbours, whose node slots share its borders. */
static void markWithNeighbours(ClusterMap* map, uint32_t cluster) {
    uint32_t column = cluster % map->columns;
    uint32_t row = cluster / map->columns;
    map->changed[cluster] = 1;
    if (column > 0) {
        map->changed[cluster - 1] = 1;
    }
    if (column + 1 < map->columns) {
        map->changed[cluster + 1] = 1;
    }
    if (row > 0) {
        map->changed[cluster - map->columns] = 1;
    }
    if (row + 1 < map->rows) {
        map->changed[cluster + map->columns] = 1;
    }
}

bool clusterMapUpdate(ClusterMap* map, const Grid* grid, RouteFinder* finder) {
    if (!map->anyDirty) {
        return false;
    }
    memset(map->changed, 0, map->count);
    for (uint32_t cluster = 0; cluster < map->count; cluster++) {
        if (map->dirty[cluster]) {
            buildBorders(map, grid, cluster);
            markWithNeighbours(map, cluster);
        }
    }
    for (uint32_t cluster = 0; cluster < map->count; cluster++) {
        for (uint32_t movementClass = 0;
             map->changed[cluster] && movementClass < map->movementClassCount; movementClass++) {
            buildCosts(map, grid, finder, (uint8_t)movementClass, cluster);
        }
    }
    memset(map->dirty, 0, map->count);
    map->anyDirty = false;
    return true;
}

void clusterMapRebuild(ClusterMap* map, const Grid* grid, RouteFinder* finder) {
    memset(map->dirty, 1, map->count);
    map->anyDirty = true;
    clusterMapUpdate(map, grid, finder);
    memset(map->changed, 0, map->count);
}

void clusterMapSaveMarks(const ClusterMap* map, ByteWriter* writer) {
    byteWriteNumber(writer, map->count, 4);
    byteWrite(writer, map->dirty, map->count);
    byteWrite(writer, map->changed, map->count);
    byteWriteNumber(writer, map->anyDirty, 1);
}

bool clusterMapRestoreMarks(ClusterMap* map, ByteReader* reader) {
    if (byteReadNumber(reader, 4) != map->count) {
        return false;
    }
    const uint8_t* dirty = byteRead(reader, map->count);
    const uint8_t* changed = byteRead(reader, map->count);
    uint64_t anyDirty = byteReadNumber(reader, 1);
    if (dirty == NULL || changed == NULL || anyDirty > 1) {
        return false;
    }
    memcpy(map->dirty, dirty, map->count);
    memcpy(map->changed, changed, map->count);
    map->anyDirty = anyDirty == 1;
    return true;
}

#include "strategy/simulation/clusterSearch.h"

#include "strategy/simulation/searchMarks.h"

#include <stdalign.h>
#include <string.h>

size_t clusterSearchMemory(uint32_t clusterCount) {
    uint32_t nodeCount = clusterCount * CLUSTER_SLOTS + 1;
    return (size_t)nodeCount * 4 * sizeof(uint32_t) + routeHeapMemory(nodeCount);
}

bool clusterSearchCreate(ClusterSearch* search, Arena* arena, uint32_t clusterCount) {
    uint32_t nodeCount = clusterCount * CLUSTER_SLOTS + 1;
    *search = (ClusterSearch){.nodeCount = nodeCount, .goalNode = nodeCount - 1};
    size_t numbers = sizeof(uint32_t) * nodeCount;
    search->costSoFar = arenaAllocate(arena, numbers, alignof(uint32_t));
    search->parent = arenaAllocate(arena, numbers, alignof(uint32_t));
    search->stamp = arenaAllocate(arena, numbers, alignof(uint32_t));
    search->chain = arenaAllocate(arena, numbers, alignof(uint32_t));
    return search->costSoFar != NULL && search->parent != NULL && search->stamp != NULL &&
           search->chain != NULL && routeHeapCreate(&search->open, arena, nodeCount);
}

void clusterSearchBegin(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                        uint8_t movementClass, uint32_t goalCell, bool reverse) {
    search->currentStamp++;
    if (search->currentStamp == 0) {
        memset(search->stamp, 0, sizeof(uint32_t) * search->nodeCount);
        search->currentStamp = 1;
    }
    search->open.count = 0;
    search->movementClass = movementClass;
    search->reverse = reverse;
    search->goalCell = goalCell;
    search->goalCluster = clusterOfCell(map, grid, goalCell);
    memset(search->goalLinks, 0xff, sizeof search->goalLinks);
    search->lowestWeight = routeLowestWeight(grid, movementClass);
    search->closestNode = ROUTE_NO_PATH;
    search->closestEstimate = UINT32_MAX;
    search->wanted = NULL;
    search->wantedRemaining = 0;
}

static uint32_t nodeCell(const ClusterSearch* search, const ClusterMap* map, uint32_t node) {
    if (node == search->goalNode) {
        return search->goalCell;
    }
    return map->layers[search->movementClass].nodes[node].cell;
}

/* A reverse search needs no guide, because it measures every node it reaches. */
static uint32_t estimate(const ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                         uint32_t node) {
    if (search->reverse) {
        return 0;
    }
    return routeEstimate(grid, search->lowestWeight, nodeCell(search, map, node), search->goalCell);
}

static void offer(ClusterSearch* search, const ClusterMap* map, const Grid* grid, uint32_t node,
                  uint32_t from, uint32_t cost) {
    bool seen = search->stamp[node] == search->currentStamp;
    if (seen &&
        (search->open.positions[node] == ROUTE_HEAP_TAKEN || search->costSoFar[node] <= cost)) {
        return;
    }
    search->stamp[node] = search->currentStamp;
    search->costSoFar[node] = cost;
    search->parent[node] = from;
    uint32_t guess = estimate(search, map, grid, node);
    RouteNode entry = {cost + guess, guess, node};
    if (seen) {
        routeHeapImprove(&search->open, entry);
    } else {
        routeHeapPush(&search->open, entry);
    }
}

void clusterSearchSeed(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                       uint32_t node, uint32_t cost) {
    offer(search, map, grid, node, node, cost);
}

/*
 * Visits the neighbours of a node: the other nodes of its cluster, its
 * partner across the border, and the goal when the node is linked to it.
 * In reverse, every way is followed backwards, so the cost of a step into
 * the partner is the weight of the node's own cell.
 */
static void expand(ClusterSearch* search, const ClusterMap* map, const Grid* grid, uint32_t node) {
    const ClusterLayer* layer = &map->layers[search->movementClass];
    uint32_t cluster = node / CLUSTER_SLOTS;
    uint32_t slot = node % CLUSTER_SLOTS;
    uint32_t cost = search->costSoFar[node];
    for (uint32_t other = 0; other < CLUSTER_SLOTS; other++) {
        uint32_t step = search->reverse ? clusterCost(layer, cluster, other, slot)
                                        : clusterCost(layer, cluster, slot, other);
        if (other != slot && step != ROUTE_NO_PATH) {
            offer(search, map, grid, cluster * CLUSTER_SLOTS + other, node, cost + step);
        }
    }
    uint32_t partner = layer->nodes[node].partner;
    if (partner != GRID_OUTSIDE) {
        uint32_t entered = search->reverse ? layer->nodes[node].cell : layer->nodes[partner].cell;
        uint32_t step = routeWeight(grid, search->movementClass, entered) * ROUTE_STRAIGHT_STEP;
        offer(search, map, grid, partner, node, cost + step);
    }
    if (!search->reverse && cluster == search->goalCluster &&
        search->goalLinks[slot] != ROUTE_NO_PATH) {
        offer(search, map, grid, search->goalNode, node, cost + search->goalLinks[slot]);
    }
}

/* Clears the mark of a wanted cluster. It returns true once every wanted cluster was visited. */
static bool coverCluster(ClusterSearch* search, uint32_t node) {
    uint32_t cluster = node / CLUSTER_SLOTS;
    if (search->wanted != NULL && search->wanted[cluster]) {
        search->wanted[cluster] = 0;
        search->wantedRemaining--;
    }
    return search->wanted != NULL && search->wantedRemaining == 0;
}

bool clusterSearchContinue(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                           uint32_t* budget) {
    while (*budget > 0) {
        if (search->open.count == 0) {
            return true;
        }
        RouteNode entry = routeHeapTake(&search->open);
        (*budget)--;
        if (entry.id == search->goalNode) {
            search->open.count = 0;
            return true;
        }
        if (!search->reverse && entry.estimate < search->closestEstimate) {
            search->closestEstimate = entry.estimate;
            search->closestNode = entry.id;
        }
        if (search->reverse && coverCluster(search, entry.id)) {
            search->open.count = 0;
            return true;
        }
        expand(search, map, grid, entry.id);
    }
    return search->open.count == 0;
}

uint32_t clusterSearchCost(const ClusterSearch* search, uint32_t node) {
    if (search->stamp[node] != search->currentStamp) {
        return ROUTE_NO_PATH;
    }
    return search->costSoFar[node];
}

uint32_t clusterSearchTrace(ClusterSearch* search, uint32_t lastNode) {
    uint32_t length = 0;
    uint32_t node = lastNode;
    for (;;) {
        search->chain[length++] = node;
        if (search->parent[node] == node) {
            return length;
        }
        node = search->parent[node];
    }
}

static SearchMarks marksOf(ClusterSearch* search) {
    return (SearchMarks){search->nodeCount, search->costSoFar,     search->parent, search->stamp,
                         search->chain,     &search->currentStamp, &search->open};
}

void clusterSearchSave(const ClusterSearch* search, ByteWriter* writer) {
    byteWriteNumber(writer, search->movementClass, 1);
    byteWriteNumber(writer, search->reverse, 1);
    byteWriteNumber(writer, search->goalCell, 4);
    byteWriteNumber(writer, search->goalCluster, 4);
    for (uint32_t slot = 0; slot < CLUSTER_SLOTS; slot++) {
        byteWriteNumber(writer, search->goalLinks[slot], 4);
    }
    byteWriteNumber(writer, search->lowestWeight, 4);
    byteWriteNumber(writer, search->closestNode, 4);
    byteWriteNumber(writer, search->closestEstimate, 4);
    byteWriteNumber(writer, search->wanted != NULL, 1);
    byteWriteNumber(writer, search->wantedRemaining, 4);
    /* The marks are only read, but the shared description holds writable pointers. */
    ClusterSearch copy = *search;
    SearchMarks marks = marksOf(&copy);
    searchMarksSave(&marks, writer);
}

bool clusterSearchRestore(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                          ByteReader* reader, uint8_t* wanted) {
    search->movementClass = (uint8_t)byteReadNumber(reader, 1);
    search->reverse = byteReadNumber(reader, 1) != 0;
    search->goalCell = (uint32_t)byteReadNumber(reader, 4);
    search->goalCluster = (uint32_t)byteReadNumber(reader, 4);
    for (uint32_t slot = 0; slot < CLUSTER_SLOTS; slot++) {
        search->goalLinks[slot] = (uint32_t)byteReadNumber(reader, 4);
    }
    search->lowestWeight = (uint32_t)byteReadNumber(reader, 4);
    search->closestNode = (uint32_t)byteReadNumber(reader, 4);
    search->closestEstimate = (uint32_t)byteReadNumber(reader, 4);
    search->wanted = byteReadNumber(reader, 1) != 0 ? wanted : NULL;
    search->wantedRemaining = (uint32_t)byteReadNumber(reader, 4);
    SearchMarks marks = marksOf(search);
    if (reader->broken || search->nodeCount != map->count * CLUSTER_SLOTS + 1 ||
        !searchMarksRestore(&marks, reader)) {
        return false;
    }
    /* A search that never ran has empty fields, which are never read. */
    if (search->currentStamp == 0) {
        return true;
    }
    bool closestFits = search->closestNode == ROUTE_NO_PATH ||
                       (search->closestNode < search->nodeCount &&
                        search->stamp[search->closestNode] == search->currentStamp);
    return search->movementClass < map->movementClassCount &&
           search->goalCell < grid->width * grid->height && search->goalCluster < map->count &&
           search->wantedRemaining <= map->count && closestFits;
}

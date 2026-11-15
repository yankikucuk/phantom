#pragma once

#include "engine/core/arena.h"
#include "engine/core/byteStream.h"
#include "strategy/simulation/grid.h"
#include "strategy/simulation/routeFinding.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The cluster map is the upper layer of the hierarchical route finding of
 * routeFinding.md. The grid is divided into square clusters, and every
 * movement class has its own graph over them. Where the cells on both
 * sides of the border between two clusters can be entered, they form an
 * entrance, and the middle of each entrance becomes a pair of nodes, one
 * on each side, joined by a single step. Inside a cluster, the cost of the
 * cheapest way between every two of its nodes is kept in a cache.
 *
 * Each side of a cluster has a fixed range of node slots, so rebuilding
 * the entrances of one border never renumbers the nodes of another. A
 * building that appears or disappears marks the clusters it touches, and
 * only their borders and the caches of their neighbours are rebuilt.
 */

enum {
    /* A cluster covers this many cells along each edge. */
    CLUSTER_EDGE = 16,
    /* Each side of a cluster has room for this many entrances, which a border of 16 cells needs. */
    CLUSTER_SLOTS_PER_SIDE = CLUSTER_EDGE / 2,
    CLUSTER_SLOTS = 4 * CLUSTER_SLOTS_PER_SIDE,
};

/* The sides of a cluster, in the order of their node slots. */
typedef enum ClusterSide {
    CLUSTER_EAST,
    CLUSTER_WEST,
    CLUSTER_NORTH,
    CLUSTER_SOUTH,
} ClusterSide;

/*
 * A node is the middle cell of an entrance on one side of a border. Its
 * partner is the node on the other side, one step away. An empty slot has
 * the cell GRID_OUTSIDE.
 */
typedef struct ClusterNode {
    uint32_t cell;
    uint32_t partner;
} ClusterNode;

/*
 * The graph of one movement class. A node's number is its cluster times
 * CLUSTER_SLOTS plus its slot, and the costs of a cluster form a square
 * table from slot to slot, with ROUTE_NO_PATH where no way exists inside
 * the cluster.
 */
typedef struct ClusterLayer {
    ClusterNode* nodes;
    uint32_t* costs;
} ClusterLayer;

typedef struct ClusterMap {
    uint32_t columns;
    uint32_t rows;
    uint32_t count;
    uint32_t movementClassCount;
    ClusterLayer layers[DEFINITIONS_MAX_MOVEMENT_CLASSES];
    /* These mark the clusters whose borders must be rebuilt. */
    uint8_t* dirty;
    /* These mark the clusters whose caches were rebuilt by the last update. */
    uint8_t* changed;
    bool anyDirty;
} ClusterMap;

/* Returns the number of arena bytes that clusterMapCreate needs, without alignment. */
size_t clusterMapMemory(uint32_t width, uint32_t height, uint32_t movementClassCount);

/*
 * Takes the memory for the clusters of the grid from the arena and builds
 * every graph, using the finder for the searches inside the clusters. It
 * returns false when the arena is too small.
 */
bool clusterMapCreate(ClusterMap* map, Arena* arena, const Grid* grid, RouteFinder* finder);

/* Marks the clusters that a rectangle of cells touches, after its cells have changed. */
void clusterMapMarkArea(ClusterMap* map, int32_t x, int32_t y, uint32_t width, uint32_t height);

/*
 * Rebuilds the entrances and caches that the marked clusters affect, and
 * marks those clusters as changed. It returns false, and leaves the marks
 * of the previous update alone, when no cluster was marked. The work is
 * small, because a building touches only a few clusters, so it is not
 * counted against the route budget of a tick.
 */
bool clusterMapUpdate(ClusterMap* map, const Grid* grid, RouteFinder* finder);

/* Returns the cluster that contains a cell. */
uint32_t clusterOfCell(const ClusterMap* map, const Grid* grid, uint32_t cell);

/* Returns the area of the cells of one cluster. */
RouteArea clusterArea(const ClusterMap* map, const Grid* grid, uint32_t cluster);

/* Returns the cached cost from one slot of a cluster to another, or ROUTE_NO_PATH. */
uint32_t clusterCost(const ClusterLayer* layer, uint32_t cluster, uint32_t from, uint32_t to);

/*
 * Rebuilds every graph from the grid as it is now, which gives the same
 * nodes and costs as the updates that led to this grid, because an update
 * rebuilds the borders and caches it touches completely. A restored game
 * rebuilds the map this way instead of reading it from the saved game,
 * where it would take tens of megabytes on the largest maps. The marks are
 * cleared, so the caller restores them afterwards.
 */
void clusterMapRebuild(ClusterMap* map, const Grid* grid, RouteFinder* finder);

/* Writes the marks of the clusters that wait for an update or that the last update changed. */
void clusterMapSaveMarks(const ClusterMap* map, ByteWriter* writer);

/* Restores the marks that clusterMapSaveMarks wrote. It returns false when they are malformed. */
bool clusterMapRestoreMarks(ClusterMap* map, ByteReader* reader);

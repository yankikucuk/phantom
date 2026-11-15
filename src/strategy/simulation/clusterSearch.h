#pragma once

#include "engine/core/arena.h"
#include "engine/core/byteStream.h"
#include "strategy/simulation/clusterMap.h"
#include "strategy/simulation/grid.h"
#include "strategy/simulation/routeHeap.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A search over the nodes of the cluster graph, which finds the coarse
 * route between clusters. Like the cell search, it takes its memory from
 * an arena once, can be spread over several ticks, and visits its nodes in
 * a fixed order.
 *
 * A forward search starts from the nodes that the caller seeds, with the
 * cost of reaching each of them from the start cell, and ends in a goal
 * node that stands for the goal cell. The caller links the nodes of the
 * goal's cluster to it with the cost of the way from each of them to the
 * goal. When the goal cannot be reached, the search remembers the node
 * closest to it.
 *
 * A reverse search starts from the nodes of the goal's cluster, seeded with
 * the cost of their way to the goal, and measures the cost of reaching the
 * goal from every node it visits. It stops once it has visited a node in
 * every cluster that the caller marked as wanted, which is how a flow field
 * learns which clusters lie on the routes of its group.
 */
typedef struct ClusterSearch {
    /* The nodes of the graph, and one more for the goal. */
    uint32_t nodeCount;
    uint32_t goalNode;
    uint32_t* costSoFar;
    /* A node's parent is the node it was reached from; a seeded node is its own parent. */
    uint32_t* parent;
    uint32_t* stamp;
    uint32_t currentStamp;
    RouteHeap open;
    uint32_t* chain;
    uint8_t movementClass;
    bool reverse;
    uint32_t goalCell;
    uint32_t goalCluster;
    uint32_t goalLinks[CLUSTER_SLOTS];
    uint32_t lowestWeight;
    /* The forward search remembers the visited node closest to the goal. */
    uint32_t closestNode;
    uint32_t closestEstimate;
    /* The reverse search clears a cluster's mark when it visits the cluster. */
    uint8_t* wanted;
    uint32_t wantedRemaining;
} ClusterSearch;

/* Returns the number of arena bytes that clusterSearchCreate needs, without alignment. */
size_t clusterSearchMemory(uint32_t clusterCount);

/* Takes the memory for the nodes of the given number of clusters from the arena. */
bool clusterSearchCreate(ClusterSearch* search, Arena* arena, uint32_t clusterCount);

/*
 * Starts a search toward or, in reverse, away from the goal cell. The goal
 * links are cleared, and the open list is empty until nodes are seeded.
 */
void clusterSearchBegin(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                        uint8_t movementClass, uint32_t goalCell, bool reverse);

/* Opens a node with the cost of its way from the start, or to the goal in reverse. */
void clusterSearchSeed(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                       uint32_t node, uint32_t cost);

/*
 * Continues the search. Every node taken from the open list costs one unit
 * of the budget. It returns true when the search is finished, and false
 * when the budget ran out first.
 */
bool clusterSearchContinue(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                           uint32_t* budget);

/* Returns the cost that the search found for a node, or ROUTE_NO_PATH. */
uint32_t clusterSearchCost(const ClusterSearch* search, uint32_t node);

/*
 * Fills the chain with the nodes from the given one back to the seeded
 * node it was reached from, and returns their number.
 */
uint32_t clusterSearchTrace(ClusterSearch* search, uint32_t lastNode);

/*
 * Writes the state of the current search for a saved game. The chain is
 * not written, because it only lives within the call that traces a route,
 * and the wanted marks belong to the flow fields, so only whether the
 * search uses them is written.
 */
void clusterSearchSave(const ClusterSearch* search, ByteWriter* writer);

/*
 * Restores a search that clusterSearchSave wrote into a search over the
 * same cluster map. A search that used wanted marks gets the given ones. It
 * returns false when the bytes are malformed or name nodes, cells or
 * clusters outside the map.
 */
bool clusterSearchRestore(ClusterSearch* search, const ClusterMap* map, const Grid* grid,
                          ByteReader* reader, uint8_t* wanted);

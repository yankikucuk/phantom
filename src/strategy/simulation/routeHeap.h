#pragma once

#include "engine/core/arena.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The open list of a route search: a binary heap of nodes ordered by their
 * total cost, then by their estimate, then by their number, so that every
 * search visits its nodes in the same order on every machine. A node is a
 * cell of the grid or a node of the cluster graph, and the heap remembers
 * where each node sits, so a cheaper way to a node that is already open
 * moves it up instead of adding it twice.
 */

/* An entry of the heap. The estimate is the part of the total that is still a guess. */
typedef struct RouteNode {
    uint32_t total;
    uint32_t estimate;
    uint32_t id;
} RouteNode;

/* A position that marks a node which has been taken from the heap. */
static const uint32_t ROUTE_HEAP_TAKEN = UINT32_MAX;

typedef struct RouteHeap {
    RouteNode* nodes;
    /* This holds the position of each node in the heap, valid while the node is open. */
    uint32_t* positions;
    uint32_t count;
} RouteHeap;

/*
 * Takes the memory for nodes numbered below the capacity from the arena. It
 * returns false when the arena is too small.
 */
bool routeHeapCreate(RouteHeap* heap, Arena* arena, uint32_t capacity);

/* Returns the number of arena bytes that routeHeapCreate needs, without alignment. */
size_t routeHeapMemory(uint32_t capacity);

/* Adds a node that is not in the heap. */
void routeHeapPush(RouteHeap* heap, RouteNode node);

/* Replaces an open node with the same id by a cheaper one. */
void routeHeapImprove(RouteHeap* heap, RouteNode node);

/* Removes and returns the first node, and marks its position as taken. */
RouteNode routeHeapTake(RouteHeap* heap);

#pragma once

#include "engine/core/arena.h"
#include "engine/core/byteStream.h"
#include "strategy/simulation/grid.h"
#include "strategy/simulation/routeHeap.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A* route search on the grid, with eight neighbours per cell. All of its
 * memory is taken from an arena when it is created, so a search never
 * allocates. One search runs at a time, and it can be spread over several
 * ticks, because each call to routeSearchContinue spends at most the
 * budget it is given. There is no limit on the size of a search.
 *
 * When the goal cannot be reached, the search ends in the reachable cell
 * that lies closest to the goal, so a unit sent onto a cliff walks to its
 * edge instead of standing still.
 *
 * A search can be limited to an area, such as one cluster of the
 * hierarchical route finding or the clusters along a group's route, and a
 * search without a goal visits every reachable cell of its area, cheapest
 * first. A reverse search measures, for every cell, the cost of the way
 * from that cell to the start, which is what a flow field needs.
 */

enum {
    /*
     * Steps are weighted 10 straight and 14 diagonally, which is close to
     * the ratio of one to the square root of two and stays in integers.
     */
    ROUTE_STRAIGHT_STEP = 10,
    ROUTE_DIAGONAL_STEP = 14,
    ROUTE_NEIGHBOUR_COUNT = 8,
};

/* A cost that stands for "no way at all". */
static const uint32_t ROUTE_NO_PATH = UINT32_MAX;

/*
 * The neighbours in a fixed order: east, west, north, south, then the four
 * diagonals. The fixed order makes every search deterministic.
 */
static const int32_t ROUTE_NEIGHBOUR_X[ROUTE_NEIGHBOUR_COUNT] = {1, -1, 0, 0, 1, -1, 1, -1};
static const int32_t ROUTE_NEIGHBOUR_Y[ROUTE_NEIGHBOUR_COUNT] = {0, 0, 1, -1, 1, 1, -1, -1};

/*
 * The cells a search may visit: a rectangle of cells, given by its first
 * and last column and row, and optionally only those whose cluster is
 * marked in a mask with one byte per cluster.
 */
typedef struct RouteArea {
    int32_t left;
    int32_t bottom;
    int32_t right;
    int32_t top;
    const uint8_t* clusterMask;
    uint32_t clusterEdge;
    uint32_t clusterColumns;
} RouteArea;

/* What a search looks for. */
typedef struct RouteQuery {
    uint8_t movementClass;
    uint32_t start;
    /* The goal is GRID_OUTSIDE for a search that visits every reachable cell of its area. */
    uint32_t goal;
    bool reverse;
    RouteArea area;
} RouteQuery;

typedef struct RouteFinder {
    uint32_t cellCount;
    /* This holds the cost of the cheapest known way from the start to each cell. */
    uint32_t* costSoFar;
    /* This holds the cell from which each cell was reached most cheaply. */
    uint32_t* parent;
    /* A cell's other entries belong to this search only if its stamp matches. */
    uint32_t* stamp;
    /* The open list, whose positions also mark the cells that are closed. */
    RouteHeap open;
    /* This buffer serves to walk a finished route backwards. */
    uint32_t* chain;
    uint32_t currentStamp;
    RouteQuery query;
    /* The column and row of the query's goal, which follow from it and are not saved. */
    uint32_t goalX;
    uint32_t goalY;
    uint32_t lowestWeight;
    uint32_t endCell;
    uint32_t endEstimate;
} RouteFinder;

/*
 * Takes the memory for a grid of the given number of cells from the arena.
 * It returns false when the arena is too small.
 */
bool routeFinderCreate(RouteFinder* finder, Arena* arena, uint32_t cellCount);

/* Returns the number of arena bytes that routeFinderCreate needs, without alignment. */
size_t routeFinderMemory(uint32_t cellCount);

/* Returns the area that covers the whole grid. */
RouteArea routeAreaOfGrid(const Grid* grid);

/*
 * Starts a search over the whole grid from the start cell to the goal
 * cell. The start cell is always used, even when its own terrain could not
 * be entered, because a unit may have been pushed onto it.
 */
void routeSearchBegin(RouteFinder* finder, const Grid* grid, uint8_t movementClass,
                      uint32_t startCell, uint32_t goalCell);

/* Starts a search as the query describes. The start cell must lie in the query's area. */
void routeSearchBeginQuery(RouteFinder* finder, const Grid* grid, const RouteQuery* query);

/*
 * Runs a whole search as the query describes, without a budget, and
 * returns the number of cells it took from its open list. Searches inside
 * one cluster are small enough for this.
 */
uint32_t routeSearchComplete(RouteFinder* finder, const Grid* grid, const RouteQuery* query);

/*
 * Continues the current search. Every cell taken from the open list costs
 * one unit of the budget, which the function lowers. It returns true when
 * the search is finished, and false when the budget ran out first.
 */
bool routeSearchContinue(RouteFinder* finder, const Grid* grid, uint32_t* budget);

/*
 * Returns the cell in which the finished route ends: the goal when it can
 * be reached, and otherwise the reachable cell closest to it.
 */
uint32_t routeSearchEnd(const RouteFinder* finder);

/* Returns the cost that the search found for a cell, or ROUTE_NO_PATH when it never reached it. */
uint32_t routeSearchCost(const RouteFinder* finder, uint32_t cell);

/*
 * Fills the finder's chain with the cells of the finished route backwards,
 * from the cell in which it ends to the cell after the start, and returns
 * their number.
 */
uint32_t routeSearchTrace(RouteFinder* finder);

/*
 * Writes the waypoints of the finished route, which are the cells where
 * the route changes direction and the cell in which it ends. The start cell
 * is not included. At most the given capacity of waypoints is written, the
 * first ones of the route, and the count is returned. The flag tells
 * whether the waypoints reach the end of the route.
 */
uint32_t routeSearchWaypoints(RouteFinder* finder, uint32_t* waypoints, uint32_t capacity,
                              bool* complete);

/*
 * Returns the weight of entering a cell in sixteenths of the terrain cost,
 * where zero means that the movement class cannot enter it.
 */
uint32_t routeWeight(const Grid* grid, uint8_t movementClass, uint32_t cell);

/* Returns the lowest weight of the movement class, so that estimates never exceed real costs. */
uint32_t routeLowestWeight(const Grid* grid, uint8_t movementClass);

/*
 * Returns the octile distance between two cells, weighted by the lowest
 * weight, which never exceeds the cost of a real way between them.
 */
uint32_t routeEstimate(const Grid* grid, uint32_t lowestWeight, uint32_t from, uint32_t to);

/*
 * Tells whether a diagonal step from (x, y) would cut the corner of a cell
 * that the movement class cannot enter. Such steps are never taken.
 */
bool routeCutsCorner(const Grid* grid, uint8_t movementClass, int32_t x, int32_t y, int32_t stepX,
                     int32_t stepY);

/*
 * Writes the state of the finder's current search for a saved game: its
 * query, its open list and the cells it has marked. The chain is not
 * written, because it only lives within the call that traces a route. A
 * cluster mask is a pointer into its owner's memory, so only whether the
 * query has one is written.
 */
void routeFinderSave(const RouteFinder* finder, ByteWriter* writer);

/*
 * Restores a search that routeFinderSave wrote into a finder of the same
 * grid. A query that had a cluster mask gets the given mask, which its
 * owner knows, with the edge and the number of columns of the clusters. It
 * returns false when the bytes are malformed or describe a search outside
 * the grid.
 */
bool routeFinderRestore(RouteFinder* finder, const Grid* grid, ByteReader* reader,
                        const uint8_t* clusterMask, uint32_t clusterEdge, uint32_t clusterColumns);

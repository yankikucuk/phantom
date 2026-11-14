#pragma once

#include "core/arena.h"
#include "simulation/grid.h"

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
 */

/* A route node is one entry of the open list. */
typedef struct RouteNode {
    uint32_t total;
    uint32_t estimate;
    uint32_t cell;
} RouteNode;

typedef struct RouteFinder {
    uint32_t cellCount;
    /* This holds the cost of the cheapest known way from the start to each cell. */
    uint32_t* costSoFar;
    /* This holds the cell from which each cell was reached most cheaply. */
    uint32_t* parent;
    /* A cell's other entries belong to this search only if its stamp matches. */
    uint32_t* stamp;
    /* This holds each cell's position in the open list, or a mark for a closed cell. */
    uint32_t* openPosition;
    /* The open list is a binary heap ordered by total cost and then by estimate. */
    RouteNode* open;
    uint32_t openCount;
    /* This buffer serves to walk a finished route backwards. */
    uint32_t* chain;
    uint32_t currentStamp;
    uint8_t movementClass;
    uint32_t goalCell;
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

/*
 * Starts a search from the start cell to the goal cell. The start cell is
 * always used, even when its own terrain could not be entered, because a
 * unit may have been pushed onto it.
 */
void routeSearchBegin(RouteFinder* finder, const Grid* grid, uint8_t movementClass,
                      uint32_t startCell, uint32_t goalCell);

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

/*
 * Writes the waypoints of the finished route, which are the cells where
 * the route changes direction and the cell in which it ends. The start cell
 * is not included. At most the given capacity of waypoints is written, the
 * first ones of the route, and the count is returned. The flag tells
 * whether the waypoints reach the end of the route.
 */
uint32_t routeSearchWaypoints(RouteFinder* finder, uint32_t* waypoints, uint32_t capacity,
                              bool* complete);

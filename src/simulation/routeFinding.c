#include "simulation/routeFinding.h"

#include <stdalign.h>
#include <string.h>

enum {
    /* Costs enter the search in sixteenths, so a cost of one weighs 16 units. */
    WEIGHT_SHIFT = FIXED_FRACTION_BITS - 4,
};

size_t routeFinderMemory(uint32_t cellCount) {
    return (size_t)cellCount * 4 * sizeof(uint32_t) + routeHeapMemory(cellCount);
}

bool routeFinderCreate(RouteFinder* finder, Arena* arena, uint32_t cellCount) {
    *finder = (RouteFinder){.cellCount = cellCount};
    size_t cellsOfNumbers = sizeof(uint32_t) * cellCount;
    finder->costSoFar = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->parent = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->stamp = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->chain = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    return finder->costSoFar != NULL && finder->parent != NULL && finder->stamp != NULL &&
           finder->chain != NULL && routeHeapCreate(&finder->open, arena, cellCount);
}

RouteArea routeAreaOfGrid(const Grid* grid) {
    return (RouteArea){0, 0, (int32_t)grid->width - 1, (int32_t)grid->height - 1, NULL, 0, 0};
}

/* Converts a cost to a weight in sixteenths, where zero means no entry. */
static uint32_t weightOfCost(Fixed cost) {
    if (cost <= 0) {
        return 0;
    }
    uint32_t weight = (uint32_t)cost >> WEIGHT_SHIFT;
    return weight == 0 ? 1 : weight;
}

uint32_t routeWeight(const Grid* grid, uint8_t movementClass, uint32_t cell) {
    return weightOfCost(gridCost(grid, movementClass, cell));
}

uint32_t routeLowestWeight(const Grid* grid, uint8_t movementClass) {
    uint32_t lowest = UINT32_MAX;
    for (uint32_t terrain = 0; terrain < DEFINITIONS_MAX_TERRAIN_CLASSES; terrain++) {
        uint32_t weight = weightOfCost(grid->costs[movementClass][terrain]);
        if (weight != 0 && weight < lowest) {
            lowest = weight;
        }
    }
    return lowest == UINT32_MAX ? 1 : lowest;
}

uint32_t routeEstimate(const Grid* grid, uint32_t lowestWeight, uint32_t from, uint32_t to) {
    uint32_t fromX = from % grid->width;
    uint32_t fromY = from / grid->width;
    uint32_t toX = to % grid->width;
    uint32_t toY = to / grid->width;
    uint32_t distanceX = fromX > toX ? fromX - toX : toX - fromX;
    uint32_t distanceY = fromY > toY ? fromY - toY : toY - fromY;
    uint32_t longer = distanceX > distanceY ? distanceX : distanceY;
    uint32_t shorter = distanceX > distanceY ? distanceY : distanceX;
    return lowestWeight *
           (ROUTE_STRAIGHT_STEP * longer + (ROUTE_DIAGONAL_STEP - ROUTE_STRAIGHT_STEP) * shorter);
}

static uint32_t estimate(const RouteFinder* finder, const Grid* grid, uint32_t cell) {
    if (finder->query.goal == GRID_OUTSIDE) {
        return 0;
    }
    return routeEstimate(grid, finder->lowestWeight, cell, finder->query.goal);
}

/* Tells whether a cell lies in the search's area. */
static bool isInArea(const RouteArea* area, int32_t x, int32_t y) {
    if (x < area->left || x > area->right || y < area->bottom || y > area->top) {
        return false;
    }
    if (area->clusterMask == NULL) {
        return true;
    }
    uint32_t cluster =
        ((uint32_t)y / area->clusterEdge) * area->clusterColumns + (uint32_t)x / area->clusterEdge;
    return area->clusterMask[cluster] != 0;
}

/* Records a cheaper way into a cell and adds the cell to the open list. */
static void offer(RouteFinder* finder, const Grid* grid, uint32_t cell, uint32_t from,
                  uint32_t cost) {
    bool seen = finder->stamp[cell] == finder->currentStamp;
    if (seen &&
        (finder->open.positions[cell] == ROUTE_HEAP_TAKEN || finder->costSoFar[cell] <= cost)) {
        return;
    }
    finder->stamp[cell] = finder->currentStamp;
    finder->costSoFar[cell] = cost;
    finder->parent[cell] = from;
    uint32_t guess = estimate(finder, grid, cell);
    RouteNode node = {cost + guess, guess, cell};
    if (seen) {
        routeHeapImprove(&finder->open, node);
    } else {
        routeHeapPush(&finder->open, node);
    }
}

void routeSearchBeginQuery(RouteFinder* finder, const Grid* grid, const RouteQuery* query) {
    finder->currentStamp++;
    if (finder->currentStamp == 0) {
        memset(finder->stamp, 0, sizeof(uint32_t) * finder->cellCount);
        finder->currentStamp = 1;
    }
    finder->query = *query;
    finder->lowestWeight = routeLowestWeight(grid, query->movementClass);
    finder->open.count = 0;
    finder->endCell = query->start;
    finder->endEstimate = UINT32_MAX;
    offer(finder, grid, query->start, query->start, 0);
}

void routeSearchBegin(RouteFinder* finder, const Grid* grid, uint8_t movementClass,
                      uint32_t startCell, uint32_t goalCell) {
    RouteQuery query = {movementClass, startCell, goalCell, false, routeAreaOfGrid(grid)};
    routeSearchBeginQuery(finder, grid, &query);
}

bool routeCutsCorner(const Grid* grid, uint8_t movementClass, int32_t x, int32_t y, int32_t stepX,
                     int32_t stepY) {
    return routeWeight(grid, movementClass, gridCell(grid, x + stepX, y)) == 0 ||
           routeWeight(grid, movementClass, gridCell(grid, x, y + stepY)) == 0;
}

/*
 * A forward step pays for the cell it enters. A reverse search walks the
 * steps backwards, from the cell entered to the cell the step came from,
 * so it pays for the cell it expands, and it counts a start cell that
 * cannot be entered as plain ground.
 */
static uint32_t stepWeight(const RouteFinder* finder, uint32_t weightHere, uint32_t weightThere) {
    if (!finder->query.reverse) {
        return weightThere;
    }
    return weightHere == 0 ? 1 : weightHere;
}

static void expand(RouteFinder* finder, const Grid* grid, uint32_t cell) {
    uint8_t movementClass = finder->query.movementClass;
    int32_t x = (int32_t)(cell % grid->width);
    int32_t y = (int32_t)(cell / grid->width);
    uint32_t weightHere = routeWeight(grid, movementClass, cell);
    for (uint32_t index = 0; index < ROUTE_NEIGHBOUR_COUNT; index++) {
        int32_t stepX = ROUTE_NEIGHBOUR_X[index];
        int32_t stepY = ROUTE_NEIGHBOUR_Y[index];
        if (!isInArea(&finder->query.area, x + stepX, y + stepY)) {
            continue;
        }
        uint32_t neighbour = gridCell(grid, x + stepX, y + stepY);
        uint32_t weightThere = routeWeight(grid, movementClass, neighbour);
        bool diagonal = stepX != 0 && stepY != 0;
        if (weightThere == 0 ||
            (diagonal && routeCutsCorner(grid, movementClass, x, y, stepX, stepY))) {
            continue;
        }
        uint32_t step = stepWeight(finder, weightHere, weightThere) *
                        (diagonal ? ROUTE_DIAGONAL_STEP : ROUTE_STRAIGHT_STEP);
        offer(finder, grid, neighbour, cell, finder->costSoFar[cell] + step);
    }
}

bool routeSearchContinue(RouteFinder* finder, const Grid* grid, uint32_t* budget) {
    while (*budget > 0) {
        if (finder->open.count == 0) {
            return true;
        }
        RouteNode node = routeHeapTake(&finder->open);
        (*budget)--;
        if (node.estimate < finder->endEstimate) {
            finder->endEstimate = node.estimate;
            finder->endCell = node.id;
        }
        if (node.id == finder->query.goal) {
            finder->open.count = 0;
            return true;
        }
        expand(finder, grid, node.id);
    }
    return finder->open.count == 0;
}

uint32_t routeSearchComplete(RouteFinder* finder, const Grid* grid, const RouteQuery* query) {
    routeSearchBeginQuery(finder, grid, query);
    uint32_t allowance = UINT32_MAX;
    routeSearchContinue(finder, grid, &allowance);
    return UINT32_MAX - allowance;
}

uint32_t routeSearchEnd(const RouteFinder* finder) {
    return finder->endCell;
}

uint32_t routeSearchCost(const RouteFinder* finder, uint32_t cell) {
    if (cell == GRID_OUTSIDE || finder->stamp[cell] != finder->currentStamp) {
        return ROUTE_NO_PATH;
    }
    return finder->costSoFar[cell];
}

uint32_t routeSearchTrace(RouteFinder* finder) {
    uint32_t length = 0;
    for (uint32_t cell = finder->endCell; finder->parent[cell] != cell;
         cell = finder->parent[cell]) {
        finder->chain[length++] = cell;
    }
    return length;
}

uint32_t routeSearchWaypoints(RouteFinder* finder, uint32_t* waypoints, uint32_t capacity,
                              bool* complete) {
    /* The chain holds the route backwards, from its end to the start. */
    uint32_t length = routeSearchTrace(finder);
    uint32_t count = 0;
    *complete = true;
    for (uint32_t index = length; index > 0; index--) {
        uint32_t cell = finder->chain[index - 1];
        bool last = index == 1;
        if (!last) {
            uint32_t previous = index < length ? finder->chain[index] : finder->parent[cell];
            uint32_t next = finder->chain[index - 2];
            /* On a straight line, the step into the cell equals the step out of it. */
            if (cell - previous == next - cell) {
                continue;
            }
        }
        if (count == capacity) {
            *complete = false;
            break;
        }
        waypoints[count++] = cell;
    }
    return count;
}

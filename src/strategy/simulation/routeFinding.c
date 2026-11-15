#include "strategy/simulation/routeFinding.h"

#include "strategy/simulation/searchMarks.h"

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

/*
 * Returns the estimate from the cell at (x, y) to the goal, as
 * routeEstimate gives it, from the coordinates that the caller already
 * has, so that no cell number is divided for them.
 */
static uint32_t estimate(const RouteFinder* finder, uint32_t x, uint32_t y) {
    if (finder->query.goal == GRID_OUTSIDE) {
        return 0;
    }
    uint32_t distanceX = x > finder->goalX ? x - finder->goalX : finder->goalX - x;
    uint32_t distanceY = y > finder->goalY ? y - finder->goalY : finder->goalY - y;
    uint32_t longer = distanceX > distanceY ? distanceX : distanceY;
    uint32_t shorter = distanceX > distanceY ? distanceY : distanceX;
    return finder->lowestWeight *
           (ROUTE_STRAIGHT_STEP * longer + (ROUTE_DIAGONAL_STEP - ROUTE_STRAIGHT_STEP) * shorter);
}

/* Keeps the coordinates of the query's goal, which every estimate measures from. */
static void noteGoal(RouteFinder* finder, const Grid* grid) {
    uint32_t goal = finder->query.goal;
    finder->goalX = goal == GRID_OUTSIDE ? 0 : goal % grid->width;
    finder->goalY = goal == GRID_OUTSIDE ? 0 : goal / grid->width;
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

/* Records a cheaper way into the cell at (x, y) and adds it to the open list. */
static void offer(RouteFinder* finder, uint32_t cell, uint32_t x, uint32_t y, uint32_t from,
                  uint32_t cost) {
    bool seen = finder->stamp[cell] == finder->currentStamp;
    if (seen &&
        (finder->open.positions[cell] == ROUTE_HEAP_TAKEN || finder->costSoFar[cell] <= cost)) {
        return;
    }
    finder->stamp[cell] = finder->currentStamp;
    finder->costSoFar[cell] = cost;
    finder->parent[cell] = from;
    uint32_t guess = estimate(finder, x, y);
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
    noteGoal(finder, grid);
    finder->lowestWeight = routeLowestWeight(grid, query->movementClass);
    finder->open.count = 0;
    finder->endCell = query->start;
    finder->endEstimate = UINT32_MAX;
    offer(finder, query->start, query->start % grid->width, query->start / grid->width,
          query->start, 0);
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
    /*
     * The weights of the eight neighbours are read once, because a diagonal
     * step also looks at the two straight neighbours beside it, as
     * routeCutsCorner does: east or west by its step along x, north or
     * south by its step along y.
     */
    uint32_t weights[ROUTE_NEIGHBOUR_COUNT];
    for (uint32_t index = 0; index < ROUTE_NEIGHBOUR_COUNT; index++) {
        uint32_t neighbour =
            gridCell(grid, x + ROUTE_NEIGHBOUR_X[index], y + ROUTE_NEIGHBOUR_Y[index]);
        weights[index] = routeWeight(grid, movementClass, neighbour);
    }
    for (uint32_t index = 0; index < ROUTE_NEIGHBOUR_COUNT; index++) {
        int32_t stepX = ROUTE_NEIGHBOUR_X[index];
        int32_t stepY = ROUTE_NEIGHBOUR_Y[index];
        if (!isInArea(&finder->query.area, x + stepX, y + stepY)) {
            continue;
        }
        uint32_t weightThere = weights[index];
        bool diagonal = stepX != 0 && stepY != 0;
        bool cutsCorner =
            diagonal && (weights[stepX > 0 ? 0 : 1] == 0 || weights[stepY > 0 ? 2 : 3] == 0);
        if (weightThere == 0 || cutsCorner) {
            continue;
        }
        uint32_t step = stepWeight(finder, weightHere, weightThere) *
                        (diagonal ? ROUTE_DIAGONAL_STEP : ROUTE_STRAIGHT_STEP);
        uint32_t neighbourX = (uint32_t)(x + stepX);
        uint32_t neighbourY = (uint32_t)(y + stepY);
        offer(finder, neighbourY * grid->width + neighbourX, neighbourX, neighbourY, cell,
              finder->costSoFar[cell] + step);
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

static SearchMarks marksOf(RouteFinder* finder) {
    return (SearchMarks){finder->cellCount, finder->costSoFar,     finder->parent, finder->stamp,
                         finder->chain,     &finder->currentStamp, &finder->open};
}

void routeFinderSave(const RouteFinder* finder, ByteWriter* writer) {
    const RouteQuery* query = &finder->query;
    byteWriteNumber(writer, query->movementClass, 1);
    byteWriteNumber(writer, query->start, 4);
    byteWriteNumber(writer, query->goal, 4);
    byteWriteNumber(writer, query->reverse, 1);
    byteWriteNumber(writer, (uint32_t)query->area.left, 4);
    byteWriteNumber(writer, (uint32_t)query->area.bottom, 4);
    byteWriteNumber(writer, (uint32_t)query->area.right, 4);
    byteWriteNumber(writer, (uint32_t)query->area.top, 4);
    byteWriteNumber(writer, query->area.clusterMask != NULL, 1);
    byteWriteNumber(writer, finder->lowestWeight, 4);
    byteWriteNumber(writer, finder->endCell, 4);
    byteWriteNumber(writer, finder->endEstimate, 4);
    /* The marks are only read, but the shared description holds writable pointers. */
    RouteFinder copy = *finder;
    SearchMarks marks = marksOf(&copy);
    searchMarksSave(&marks, writer);
}

static bool areaFitsGrid(const RouteArea* area, const Grid* grid) {
    return area->left >= 0 && area->bottom >= 0 && area->left <= area->right &&
           area->bottom <= area->top && area->right < (int32_t)grid->width &&
           area->top < (int32_t)grid->height;
}

bool routeFinderRestore(RouteFinder* finder, const Grid* grid, ByteReader* reader,
                        const uint8_t* clusterMask, uint32_t clusterEdge, uint32_t clusterColumns) {
    RouteQuery* query = &finder->query;
    *query = (RouteQuery){0};
    query->movementClass = (uint8_t)byteReadNumber(reader, 1);
    query->start = (uint32_t)byteReadNumber(reader, 4);
    query->goal = (uint32_t)byteReadNumber(reader, 4);
    query->reverse = byteReadNumber(reader, 1) != 0;
    query->area.left = (int32_t)byteReadNumber(reader, 4);
    query->area.bottom = (int32_t)byteReadNumber(reader, 4);
    query->area.right = (int32_t)byteReadNumber(reader, 4);
    query->area.top = (int32_t)byteReadNumber(reader, 4);
    if (byteReadNumber(reader, 1) != 0) {
        query->area.clusterMask = clusterMask;
        query->area.clusterEdge = clusterEdge;
        query->area.clusterColumns = clusterColumns;
    }
    finder->lowestWeight = (uint32_t)byteReadNumber(reader, 4);
    noteGoal(finder, grid);
    finder->endCell = (uint32_t)byteReadNumber(reader, 4);
    finder->endEstimate = (uint32_t)byteReadNumber(reader, 4);
    SearchMarks marks = marksOf(finder);
    if (reader->broken || finder->cellCount != grid->width * grid->height ||
        !searchMarksRestore(&marks, reader)) {
        return false;
    }
    /* A finder that never searched has an empty query, which is never read. */
    if (finder->currentStamp == 0) {
        return true;
    }
    bool goalFits = query->goal == GRID_OUTSIDE || query->goal < finder->cellCount;
    bool endMarked = finder->endCell < finder->cellCount &&
                     finder->stamp[finder->endCell] == finder->currentStamp;
    return query->movementClass < grid->movementClassCount && query->start < finder->cellCount &&
           goalFits && endMarked && areaFitsGrid(&query->area, grid);
}

#include "simulation/routeFinding.h"

#include <stdalign.h>
#include <string.h>

enum {
    /*
     * Steps are weighted 10 straight and 14 diagonally, which is close to
     * the ratio of one to the square root of two and stays in integers.
     */
    STRAIGHT_STEP = 10,
    DIAGONAL_STEP = 14,
    /* Costs enter the search in sixteenths, so a cost of one weighs 16 units. */
    WEIGHT_SHIFT = FIXED_FRACTION_BITS - 4,
    NEIGHBOUR_COUNT = 8,
};

static const uint32_t CLOSED = UINT32_MAX;

/*
 * The neighbours in a fixed order: east, west, north, south, then the four
 * diagonals. The fixed order makes the search deterministic.
 */
static const int32_t NEIGHBOUR_X[NEIGHBOUR_COUNT] = {1, -1, 0, 0, 1, -1, 1, -1};
static const int32_t NEIGHBOUR_Y[NEIGHBOUR_COUNT] = {0, 0, 1, -1, 1, 1, -1, -1};

size_t routeFinderMemory(uint32_t cellCount) {
    return (size_t)cellCount * (5 * sizeof(uint32_t) + sizeof(RouteNode));
}

bool routeFinderCreate(RouteFinder* finder, Arena* arena, uint32_t cellCount) {
    *finder = (RouteFinder){.cellCount = cellCount};
    size_t cellsOfNumbers = sizeof(uint32_t) * cellCount;
    finder->costSoFar = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->parent = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->stamp = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->openPosition = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->chain = arenaAllocate(arena, cellsOfNumbers, alignof(uint32_t));
    finder->open = arenaAllocate(arena, sizeof(RouteNode) * cellCount, alignof(RouteNode));
    return finder->costSoFar != NULL && finder->parent != NULL && finder->stamp != NULL &&
           finder->openPosition != NULL && finder->chain != NULL && finder->open != NULL;
}

/* Converts a cost to a weight in sixteenths, where zero means no entry. */
static uint32_t weightOfCost(Fixed cost) {
    if (cost <= 0) {
        return 0;
    }
    uint32_t weight = (uint32_t)cost >> WEIGHT_SHIFT;
    return weight == 0 ? 1 : weight;
}

static uint32_t weightOf(const Grid* grid, uint8_t movementClass, uint32_t cell) {
    return weightOfCost(gridCost(grid, movementClass, cell));
}

/* The lowest weight of the class makes the estimate a lower bound. */
static uint32_t lowestWeight(const Grid* grid, uint8_t movementClass) {
    uint32_t lowest = UINT32_MAX;
    for (uint32_t terrain = 0; terrain < DEFINITIONS_MAX_TERRAIN_CLASSES; terrain++) {
        uint32_t weight = weightOfCost(grid->costs[movementClass][terrain]);
        if (weight != 0 && weight < lowest) {
            lowest = weight;
        }
    }
    return lowest == UINT32_MAX ? 1 : lowest;
}

/* Returns the octile distance to the goal, weighted by the lowest weight. */
static uint32_t estimate(const RouteFinder* finder, const Grid* grid, uint32_t cell) {
    uint32_t x = cell % grid->width;
    uint32_t y = cell / grid->width;
    uint32_t distanceX = x > finder->goalX ? x - finder->goalX : finder->goalX - x;
    uint32_t distanceY = y > finder->goalY ? y - finder->goalY : finder->goalY - y;
    uint32_t longer = distanceX > distanceY ? distanceX : distanceY;
    uint32_t shorter = distanceX > distanceY ? distanceY : distanceX;
    return finder->lowestWeight *
           (STRAIGHT_STEP * longer + (DIAGONAL_STEP - STRAIGHT_STEP) * shorter);
}

/* Orders open nodes by total cost, then by estimate, then by cell number. */
static bool comesBefore(RouteNode first, RouteNode second) {
    if (first.total != second.total) {
        return first.total < second.total;
    }
    if (first.estimate != second.estimate) {
        return first.estimate < second.estimate;
    }
    return first.cell < second.cell;
}

static void placeNode(RouteFinder* finder, uint32_t position, RouteNode node) {
    finder->open[position] = node;
    finder->openPosition[node.cell] = position;
}

static void siftUp(RouteFinder* finder, uint32_t position) {
    RouteNode node = finder->open[position];
    while (position > 0) {
        uint32_t parent = (position - 1) / 2;
        if (!comesBefore(node, finder->open[parent])) {
            break;
        }
        placeNode(finder, position, finder->open[parent]);
        position = parent;
    }
    placeNode(finder, position, node);
}

static void siftDown(RouteFinder* finder, uint32_t position) {
    RouteNode node = finder->open[position];
    for (;;) {
        uint32_t child = 2 * position + 1;
        if (child >= finder->openCount) {
            break;
        }
        if (child + 1 < finder->openCount &&
            comesBefore(finder->open[child + 1], finder->open[child])) {
            child++;
        }
        if (!comesBefore(finder->open[child], node)) {
            break;
        }
        placeNode(finder, position, finder->open[child]);
        position = child;
    }
    placeNode(finder, position, node);
}

static RouteNode takeFirst(RouteFinder* finder) {
    RouteNode first = finder->open[0];
    finder->openCount--;
    if (finder->openCount > 0) {
        finder->open[0] = finder->open[finder->openCount];
        siftDown(finder, 0);
    }
    finder->openPosition[first.cell] = CLOSED;
    return first;
}

/* Records a cheaper way into a cell and adds the cell to the open list. */
static void offer(RouteFinder* finder, const Grid* grid, uint32_t cell, uint32_t from,
                  uint32_t cost) {
    bool seen = finder->stamp[cell] == finder->currentStamp;
    if (seen && (finder->openPosition[cell] == CLOSED || finder->costSoFar[cell] <= cost)) {
        return;
    }
    finder->stamp[cell] = finder->currentStamp;
    finder->costSoFar[cell] = cost;
    finder->parent[cell] = from;
    uint32_t guess = estimate(finder, grid, cell);
    RouteNode node = {cost + guess, guess, cell};
    if (seen) {
        uint32_t position = finder->openPosition[cell];
        finder->open[position] = node;
        siftUp(finder, position);
        return;
    }
    finder->open[finder->openCount] = node;
    finder->openPosition[cell] = finder->openCount;
    finder->openCount++;
    siftUp(finder, finder->openCount - 1);
}

void routeSearchBegin(RouteFinder* finder, const Grid* grid, uint8_t movementClass,
                      uint32_t startCell, uint32_t goalCell) {
    finder->currentStamp++;
    if (finder->currentStamp == 0) {
        memset(finder->stamp, 0, sizeof(uint32_t) * finder->cellCount);
        finder->currentStamp = 1;
    }
    finder->movementClass = movementClass;
    finder->goalCell = goalCell;
    finder->goalX = goalCell % grid->width;
    finder->goalY = goalCell / grid->width;
    finder->lowestWeight = lowestWeight(grid, movementClass);
    finder->openCount = 0;
    finder->endCell = startCell;
    finder->endEstimate = UINT32_MAX;
    offer(finder, grid, startCell, startCell, 0);
}

/* Tells whether a diagonal step would cut the corner of a cell it cannot enter. */
static bool cutsCorner(const RouteFinder* finder, const Grid* grid, int32_t x, int32_t y,
                       int32_t stepX, int32_t stepY) {
    return weightOf(grid, finder->movementClass, gridCell(grid, x + stepX, y)) == 0 ||
           weightOf(grid, finder->movementClass, gridCell(grid, x, y + stepY)) == 0;
}

static void expand(RouteFinder* finder, const Grid* grid, uint32_t cell) {
    int32_t x = (int32_t)(cell % grid->width);
    int32_t y = (int32_t)(cell / grid->width);
    for (uint32_t index = 0; index < NEIGHBOUR_COUNT; index++) {
        int32_t stepX = NEIGHBOUR_X[index];
        int32_t stepY = NEIGHBOUR_Y[index];
        uint32_t neighbour = gridCell(grid, x + stepX, y + stepY);
        uint32_t weight = weightOf(grid, finder->movementClass, neighbour);
        bool diagonal = stepX != 0 && stepY != 0;
        if (weight == 0 || (diagonal && cutsCorner(finder, grid, x, y, stepX, stepY))) {
            continue;
        }
        uint32_t step = weight * (diagonal ? DIAGONAL_STEP : STRAIGHT_STEP);
        offer(finder, grid, neighbour, cell, finder->costSoFar[cell] + step);
    }
}

bool routeSearchContinue(RouteFinder* finder, const Grid* grid, uint32_t* budget) {
    while (*budget > 0) {
        if (finder->openCount == 0) {
            return true;
        }
        RouteNode node = takeFirst(finder);
        (*budget)--;
        if (node.estimate < finder->endEstimate) {
            finder->endEstimate = node.estimate;
            finder->endCell = node.cell;
        }
        if (node.cell == finder->goalCell) {
            finder->openCount = 0;
            return true;
        }
        expand(finder, grid, node.cell);
    }
    return finder->openCount == 0;
}

uint32_t routeSearchEnd(const RouteFinder* finder) {
    return finder->endCell;
}

uint32_t routeSearchWaypoints(RouteFinder* finder, uint32_t* waypoints, uint32_t capacity,
                              bool* complete) {
    /* The chain holds the route backwards, from its end to the start. */
    uint32_t length = 0;
    for (uint32_t cell = finder->endCell; finder->parent[cell] != cell;
         cell = finder->parent[cell]) {
        finder->chain[length++] = cell;
    }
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

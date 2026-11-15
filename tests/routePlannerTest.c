/*
 * Tests the hierarchical route finding. On many small random maps, the
 * planner must reach a goal exactly when plain A* does, every step of its
 * route must be a legal move, and its cost may exceed the cost of the
 * route that A* finds by at most the bound of routeFinding.md. A building
 * that blocks cells must change only the clusters around it, and the
 * result must equal a cluster map built from scratch. Finally, planning
 * spread over many small budgets must give the same route as planning at
 * once.
 */

#include "strategy/simulation/routePlanner.h"
#include "check.h"
#include "engine/core/random.h"
#include "strategy/simulation/clusterMap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    GROUND,
    ROCK,
    CLIFF,
    FOOT = 0,
    WHEELED = 1,
    MAX_EDGE = 64,
    UNLIMITED = 100000000,
};

/*
 * The planned cost may exceed the best cost by three tenths, plus a constant
 * of two straight steps on plain ground, which covers short routes whose
 * corridor misses the best way by a step or two.
 */
static const uint32_t BOUND_PERCENT = 130;
static const uint32_t BOUND_EXTRA = 2 * 16 * ROUTE_STRAIGHT_STEP;

typedef struct Fixture {
    Arena arena;
    Grid grid;
    RouteFinder finder;
    RouteFinder plainFinder;
    ClusterMap clusters;
    RoutePlanner planner;
    RouteContext context;
} Fixture;

static GameDefinitions routeDefinitions(void) {
    GameDefinitions definitions = {.terrainClassCount = 3, .movementClassCount = 2};
    definitions.movementClasses[FOOT].costs[GROUND] = FIXED_ONE;
    definitions.movementClasses[FOOT].costs[ROCK] = 2 * FIXED_ONE;
    definitions.movementClasses[WHEELED].costs[GROUND] = FIXED_ONE;
    return definitions;
}

static void createFixture(Fixture* fixture, uint32_t width, uint32_t height,
                          const uint8_t* terrain) {
    GameDefinitions definitions = routeDefinitions();
    uint32_t cellCount = width * height;
    uint32_t clusterCount = ((width + 15) / 16) * ((height + 15) / 16);
    CHECK(arenaCreate(&fixture->arena, 65536 + 2 * routeFinderMemory(cellCount) +
                                           clusterMapMemory(width, height, 2) +
                                           routePlannerMemory(cellCount, clusterCount) +
                                           2 * (size_t)cellCount));
    CHECK(gridCreate(&fixture->grid, &fixture->arena, &definitions, width, height, terrain));
    CHECK(routeFinderCreate(&fixture->finder, &fixture->arena, cellCount));
    CHECK(routeFinderCreate(&fixture->plainFinder, &fixture->arena, cellCount));
    CHECK(clusterMapCreate(&fixture->clusters, &fixture->arena, &fixture->grid, &fixture->finder));
    CHECK(
        routePlannerCreate(&fixture->planner, &fixture->arena, cellCount, fixture->clusters.count));
    fixture->context = (RouteContext){&fixture->grid, &fixture->clusters, &fixture->finder};
}

/* Fills a map with ground and scatters rectangles of rock and of cliff over it. */
static void generateMap(Random* random, uint32_t width, uint32_t height, uint8_t* terrain) {
    memset(terrain, GROUND, (size_t)width * height);
    uint32_t rectangles = width * height / 60;
    for (uint32_t number = 0; number < rectangles; number++) {
        uint8_t terrainClass = randomBelow(random, 3) == 0 ? CLIFF : ROCK;
        uint32_t left = randomBelow(random, width);
        uint32_t bottom = randomBelow(random, height);
        uint32_t rectangleWidth = 1 + randomBelow(random, 7);
        uint32_t rectangleHeight = 1 + randomBelow(random, 7);
        for (uint32_t y = bottom; y < bottom + rectangleHeight && y < height; y++) {
            for (uint32_t x = left; x < left + rectangleWidth && x < width; x++) {
                terrain[y * width + x] = terrainClass;
            }
        }
    }
}

static int32_t signOf(int32_t value) {
    return (value > 0) - (value < 0);
}

/*
 * Walks the planned route through its waypoints, checks that every step
 * is a legal move, and returns the cost of the whole route.
 */
static uint32_t walkRoute(const Fixture* fixture, uint8_t movementClass, uint32_t start) {
    const Grid* grid = &fixture->grid;
    const RoutePlanner* planner = &fixture->planner;
    int32_t x = (int32_t)(start % grid->width);
    int32_t y = (int32_t)(start / grid->width);
    uint32_t cost = 0;
    for (uint32_t number = 0; number < planner->waypointCount; number++) {
        int32_t targetX = (int32_t)(planner->waypoints[number] % grid->width);
        int32_t targetY = (int32_t)(planner->waypoints[number] / grid->width);
        int32_t stepX = signOf(targetX - x);
        int32_t stepY = signOf(targetY - y);
        CHECK(stepX == 0 || stepY == 0 || abs(targetX - x) == abs(targetY - y));
        while (x != targetX || y != targetY) {
            bool diagonal = stepX != 0 && stepY != 0;
            CHECK(!diagonal || !routeCutsCorner(grid, movementClass, x, y, stepX, stepY));
            x += stepX;
            y += stepY;
            uint32_t weight = routeWeight(grid, movementClass, gridCell(grid, x, y));
            CHECK(weight > 0);
            cost += weight * (diagonal ? ROUTE_DIAGONAL_STEP : ROUTE_STRAIGHT_STEP);
        }
    }
    return cost;
}

static void planAtOnce(Fixture* fixture, uint8_t movementClass, uint32_t start, uint32_t goal) {
    uint32_t budget = UNLIMITED;
    routePlannerBegin(&fixture->planner, &fixture->context, movementClass, start, goal,
                      ROUTE_PLANNER_MAX_WAYPOINTS, &budget);
    CHECK(routePlannerContinue(&fixture->planner, &fixture->context, &budget));
    CHECK(fixture->planner.complete);
}

/* Returns a random cell that the movement class can enter. */
static uint32_t enterableCell(Random* random, const Fixture* fixture, uint8_t movementClass) {
    for (;;) {
        uint32_t cell = randomBelow(random, fixture->grid.width * fixture->grid.height);
        if (routeWeight(&fixture->grid, movementClass, cell) > 0) {
            return cell;
        }
    }
}

typedef struct Comparison {
    uint32_t routes;
    uint32_t reached;
    uint64_t plainCost;
    uint64_t plannedCost;
    uint32_t worstPercent;
} Comparison;

static void compareRoute(Fixture* fixture, Random* random, uint8_t movementClass,
                         Comparison* comparison) {
    uint32_t start = enterableCell(random, fixture, movementClass);
    uint32_t goal = randomBelow(random, fixture->grid.width * fixture->grid.height);
    routeSearchBegin(&fixture->plainFinder, &fixture->grid, movementClass, start, goal);
    uint32_t budget = UNLIMITED;
    CHECK(routeSearchContinue(&fixture->plainFinder, &fixture->grid, &budget));
    bool plainReaches = routeSearchEnd(&fixture->plainFinder) == goal;

    planAtOnce(fixture, movementClass, start, goal);
    bool plannedReaches = routePlannerEnd(&fixture->planner) == goal;
    uint32_t plannedCost = walkRoute(fixture, movementClass, start);
    CHECK(plainReaches == plannedReaches);
    comparison->routes++;
    if (!plainReaches) {
        return;
    }
    uint32_t plainCost = routeSearchCost(&fixture->plainFinder, goal);
    CHECK(plannedCost >= plainCost);
    CHECK(plannedCost * 100 <= plainCost * BOUND_PERCENT + BOUND_EXTRA * 100);
    comparison->reached++;
    comparison->plainCost += plainCost;
    comparison->plannedCost += plannedCost;
    if (plainCost > 0) {
        uint32_t percent = (uint32_t)((uint64_t)plannedCost * 100 / plainCost);
        comparison->worstPercent =
            percent > comparison->worstPercent ? percent : comparison->worstPercent;
    }
}

static void testMatchesPlainSearch(void) {
    static const uint32_t mapSizes[][2] = {{40, 40}, {50, 37}, {64, 64}, {33, 61}};
    Random random;
    randomSeed(&random, 2026, 7);
    Comparison comparison = {0};
    static uint8_t terrain[MAX_EDGE * MAX_EDGE];
    for (uint32_t map = 0; map < 24; map++) {
        uint32_t width = mapSizes[map % 4][0];
        uint32_t height = mapSizes[map % 4][1];
        generateMap(&random, width, height, terrain);
        Fixture fixture;
        createFixture(&fixture, width, height, terrain);
        for (uint32_t route = 0; route < 150; route++) {
            compareRoute(&fixture, &random, route % 2 == 0 ? FOOT : WHEELED, &comparison);
        }
        arenaDestroy(&fixture.arena);
    }
    printf("%u routes, %u reached; planned cost %.1f%% of the best on average, %u%% at worst\n",
           comparison.routes, comparison.reached,
           100.0 * (double)comparison.plannedCost / (double)comparison.plainCost,
           comparison.worstPercent);
    CHECK(comparison.reached > comparison.routes / 2);
}

/* Copies the graphs of both movement classes, so that two cluster maps can be compared. */
static bool sameGraphs(const ClusterMap* first, const ClusterMap* second) {
    size_t nodeCount = (size_t)first->count * CLUSTER_SLOTS;
    for (uint32_t movementClass = 0; movementClass < 2; movementClass++) {
        const ClusterLayer* a = &first->layers[movementClass];
        const ClusterLayer* b = &second->layers[movementClass];
        if (memcmp(a->nodes, b->nodes, sizeof(ClusterNode) * nodeCount) != 0 ||
            memcmp(a->costs, b->costs, sizeof(uint32_t) * nodeCount * CLUSTER_SLOTS) != 0) {
            return false;
        }
    }
    return true;
}

static uint32_t changedClusters(const ClusterMap* map) {
    uint32_t count = 0;
    for (uint32_t cluster = 0; cluster < map->count; cluster++) {
        count += map->changed[cluster];
    }
    return count;
}

/* Tells whether the planned route passes through the rectangle of cells. */
static bool routeCrosses(const Fixture* fixture, uint32_t start, int32_t left, int32_t bottom,
                         int32_t right, int32_t top) {
    const Grid* grid = &fixture->grid;
    int32_t x = (int32_t)(start % grid->width);
    int32_t y = (int32_t)(start / grid->width);
    for (uint32_t number = 0; number < fixture->planner.waypointCount; number++) {
        int32_t targetX = (int32_t)(fixture->planner.waypoints[number] % grid->width);
        int32_t targetY = (int32_t)(fixture->planner.waypoints[number] / grid->width);
        while (x != targetX || y != targetY) {
            x += signOf(targetX - x);
            y += signOf(targetY - y);
            if (x >= left && x <= right && y >= bottom && y <= top) {
                return true;
            }
        }
    }
    return false;
}

/*
 * A building of six by six cells straddles the border of two clusters on a
 * plain map. Updating the clusters it touches must give the same graph
 * as a cluster map built from scratch, a route through its place must go
 * around it, and removing it must restore the original graph.
 */
static void testLocalUpdate(void) {
    static uint8_t terrain[64 * 48];
    memset(terrain, GROUND, sizeof terrain);
    Fixture fixture;
    createFixture(&fixture, 64, 48, terrain);
    Fixture original;
    createFixture(&original, 64, 48, terrain);
    uint32_t start = gridCell(&fixture.grid, 2, 8);
    uint32_t goal = gridCell(&fixture.grid, 60, 8);
    planAtOnce(&fixture, WHEELED, start, goal);
    CHECK(routeCrosses(&fixture, start, 13, 5, 18, 10));

    gridCoverCells(&fixture.grid, 13, 5, 6, 6, 1);
    clusterMapMarkArea(&fixture.clusters, 13, 5, 6, 6);
    CHECK(clusterMapUpdate(&fixture.clusters, &fixture.grid, &fixture.finder));
    /* Two clusters are touched, and their three other neighbours share their borders. */
    CHECK(changedClusters(&fixture.clusters) == 5);
    CHECK(!clusterMapUpdate(&fixture.clusters, &fixture.grid, &fixture.finder));

    Fixture rebuilt;
    createFixture(&rebuilt, 64, 48, terrain);
    gridCoverCells(&rebuilt.grid, 13, 5, 6, 6, 1);
    memset(rebuilt.clusters.dirty, 1, rebuilt.clusters.count);
    rebuilt.clusters.anyDirty = true;
    CHECK(clusterMapUpdate(&rebuilt.clusters, &rebuilt.grid, &rebuilt.finder));
    CHECK(sameGraphs(&fixture.clusters, &rebuilt.clusters));

    planAtOnce(&fixture, WHEELED, start, goal);
    CHECK(routePlannerEnd(&fixture.planner) == goal);
    CHECK(!routeCrosses(&fixture, start, 13, 5, 18, 10));

    gridCoverCells(&fixture.grid, 13, 5, 6, 6, -1);
    clusterMapMarkArea(&fixture.clusters, 13, 5, 6, 6);
    CHECK(clusterMapUpdate(&fixture.clusters, &fixture.grid, &fixture.finder));
    CHECK(sameGraphs(&fixture.clusters, &original.clusters));
    arenaDestroy(&fixture.arena);
    arenaDestroy(&original.arena);
    arenaDestroy(&rebuilt.arena);
}

/* Planning with a budget of a few nodes per call must give the same route as planning at once. */
static void testSmallBudgets(void) {
    static uint8_t terrain[64 * 64];
    Random random;
    randomSeed(&random, 99, 3);
    generateMap(&random, 64, 64, terrain);
    Fixture fixture;
    createFixture(&fixture, 64, 64, terrain);
    for (uint32_t route = 0; route < 40; route++) {
        uint32_t start = enterableCell(&random, &fixture, FOOT);
        uint32_t goal = enterableCell(&random, &fixture, FOOT);
        planAtOnce(&fixture, FOOT, start, goal);
        uint32_t expectedCount = fixture.planner.waypointCount;
        static uint32_t expected[ROUTE_PLANNER_MAX_WAYPOINTS];
        memcpy(expected, fixture.planner.waypoints, sizeof(uint32_t) * expectedCount);

        uint32_t budget = 3;
        routePlannerBegin(&fixture.planner, &fixture.context, FOOT, start, goal,
                          ROUTE_PLANNER_MAX_WAYPOINTS, &budget);
        uint32_t calls = 0;
        do {
            budget = 3;
            calls++;
        } while (!routePlannerContinue(&fixture.planner, &fixture.context, &budget));
        CHECK(fixture.planner.waypointCount == expectedCount);
        CHECK(memcmp(fixture.planner.waypoints, expected, sizeof(uint32_t) * expectedCount) == 0);
        CHECK(calls >= 1);
    }

    /* With room for only two waypoints, the route is cut short but still reaches toward the goal.
     */
    uint32_t start = gridCell(&fixture.grid, 0, 0);
    uint32_t goal = gridCell(&fixture.grid, 63, 63);
    if (routeWeight(&fixture.grid, FOOT, start) > 0 && routeWeight(&fixture.grid, FOOT, goal) > 0) {
        uint32_t budget = UNLIMITED;
        routePlannerBegin(&fixture.planner, &fixture.context, FOOT, start, goal, 2, &budget);
        CHECK(routePlannerContinue(&fixture.planner, &fixture.context, &budget));
        CHECK(fixture.planner.waypointCount == 2 && !fixture.planner.complete);
    }
    arenaDestroy(&fixture.arena);
}

int main(void) {
    testMatchesPlainSearch();
    testLocalUpdate();
    testSmallBudgets();
    return EXIT_SUCCESS;
}

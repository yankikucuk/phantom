/*
 * Tests A* on small grids drawn as text: straight routes, movement
 * classes with different terrain costs, unreachable goals, corners that
 * must not be cut, cells covered by buildings, and searches that are
 * spread over many small budgets.
 */

#include "strategy/simulation/routeFinding.h"
#include "check.h"

#include <string.h>

enum {
    GROUND,
    ROCK,
    CLIFF,
    FOOT = 0,
    WHEELED = 1,
    MAX_CELLS = 256,
    UNLIMITED = 1000000,
};

typedef struct Fixture {
    Arena arena;
    Grid grid;
    RouteFinder finder;
} Fixture;

/*
 * Builds a grid from rows of text, where "." is ground, "r" is rock and
 * "#" is cliff. The first row is the northern edge, as in map files.
 */
static void createFixture(Fixture* fixture, const char* const* rows, uint32_t height) {
    GameDefinitions definitions = {.terrainClassCount = 3, .movementClassCount = 2};
    definitions.movementClasses[FOOT].costs[GROUND] = FIXED_ONE;
    definitions.movementClasses[FOOT].costs[ROCK] = 2 * FIXED_ONE;
    definitions.movementClasses[WHEELED].costs[GROUND] = FIXED_ONE;
    uint32_t width = (uint32_t)strlen(rows[0]);
    uint8_t terrain[MAX_CELLS];
    CHECK(width * height <= MAX_CELLS);
    for (uint32_t row = 0; row < height; row++) {
        for (uint32_t x = 0; x < width; x++) {
            char symbol = rows[row][x];
            uint8_t terrainClass = symbol == 'r' ? ROCK : symbol == '#' ? CLIFF : GROUND;
            terrain[(height - 1 - row) * width + x] = terrainClass;
        }
    }
    CHECK(arenaCreate(&fixture->arena, 4096 + routeFinderMemory(width * height) * 2));
    CHECK(gridCreate(&fixture->grid, &fixture->arena, &definitions, width, height, terrain));
    CHECK(routeFinderCreate(&fixture->finder, &fixture->arena, width * height));
}

static uint32_t cellOf(const Fixture* fixture, int32_t x, int32_t y) {
    return gridCell(&fixture->grid, x, y);
}

static void search(Fixture* fixture, uint8_t movementClass, uint32_t start, uint32_t goal) {
    routeSearchBegin(&fixture->finder, &fixture->grid, movementClass, start, goal);
    uint32_t budget = UNLIMITED;
    CHECK(routeSearchContinue(&fixture->finder, &fixture->grid, &budget));
}

/* Tells whether the finished route passes through the cell. */
static bool routeVisits(const Fixture* fixture, uint32_t cell) {
    const RouteFinder* finder = &fixture->finder;
    for (uint32_t step = finder->endCell;; step = finder->parent[step]) {
        if (step == cell) {
            return true;
        }
        if (finder->parent[step] == step) {
            return false;
        }
    }
}

static void testStraightDiagonal(void) {
    const char* rows[] = {"......", "......", "......", "......", "......", "......"};
    Fixture fixture;
    createFixture(&fixture, rows, 6);
    search(&fixture, WHEELED, cellOf(&fixture, 0, 0), cellOf(&fixture, 5, 5));
    uint32_t waypoints[8];
    bool complete = false;
    CHECK(routeSearchWaypoints(&fixture.finder, waypoints, 8, &complete) == 1);
    CHECK(complete && waypoints[0] == cellOf(&fixture, 5, 5));
    arenaDestroy(&fixture.arena);
}

/* Infantry climbs over the rock, while the vehicle drives around it. */
static void testMovementClasses(void) {
    const char* rows[] = {
        "....r....", "....r....", "....r....", "....r....", ".........",
    };
    Fixture fixture;
    createFixture(&fixture, rows, 5);
    uint32_t start = cellOf(&fixture, 1, 2);
    uint32_t goal = cellOf(&fixture, 7, 2);
    search(&fixture, FOOT, start, goal);
    CHECK(routeSearchEnd(&fixture.finder) == goal);
    CHECK(routeVisits(&fixture, cellOf(&fixture, 4, 2)));

    search(&fixture, WHEELED, start, goal);
    CHECK(routeSearchEnd(&fixture.finder) == goal);
    CHECK(routeVisits(&fixture, cellOf(&fixture, 4, 0)));
    for (int32_t y = 1; y < 5; y++) {
        CHECK(!routeVisits(&fixture, cellOf(&fixture, 4, y)));
    }
    arenaDestroy(&fixture.arena);
}

/* A goal inside the cliffs ends in the reachable cell closest to it. */
static void testUnreachableGoal(void) {
    const char* rows[] = {".......", "..###..", "..###..", "..###..", "......."};
    Fixture fixture;
    createFixture(&fixture, rows, 5);
    search(&fixture, FOOT, cellOf(&fixture, 0, 2), cellOf(&fixture, 3, 2));
    CHECK(routeSearchEnd(&fixture.finder) == cellOf(&fixture, 1, 2));
    arenaDestroy(&fixture.arena);
}

/* Two cliffs that touch at a corner must not let a route slip between them. */
static void testCornersAreNotCut(void) {
    const char* rows[] = {"....", ".#..", "..#.", "...."};
    Fixture fixture;
    createFixture(&fixture, rows, 4);
    search(&fixture, FOOT, cellOf(&fixture, 1, 1), cellOf(&fixture, 2, 2));
    CHECK(routeSearchEnd(&fixture.finder) == cellOf(&fixture, 2, 2));
    uint32_t parent = fixture.finder.parent[cellOf(&fixture, 2, 2)];
    CHECK(parent != cellOf(&fixture, 1, 1));
    arenaDestroy(&fixture.arena);
}

static void testBuildingsBlockCells(void) {
    const char* rows[] = {".....", ".....", ".....", ".....", "....."};
    Fixture fixture;
    createFixture(&fixture, rows, 5);
    gridCoverCells(&fixture.grid, 1, 0, 3, 4, 1);
    search(&fixture, FOOT, cellOf(&fixture, 0, 0), cellOf(&fixture, 4, 0));
    CHECK(routeSearchEnd(&fixture.finder) == cellOf(&fixture, 4, 0));
    CHECK(routeVisits(&fixture, cellOf(&fixture, 2, 4)));
    gridCoverCells(&fixture.grid, 1, 0, 3, 4, -1);
    search(&fixture, FOOT, cellOf(&fixture, 0, 0), cellOf(&fixture, 4, 0));
    CHECK(!routeVisits(&fixture, cellOf(&fixture, 2, 4)));
    arenaDestroy(&fixture.arena);
}

/*
 * A search spread over budgets of one cell per call must find exactly the
 * same route as a search that finishes at once.
 */
static void testSmallBudgets(void) {
    const char* rows[] = {
        "............", "rrrrrrrrrrr.", "..........r.",
        "#########.r.", "..........r.", "............",
    };
    Fixture fixture;
    createFixture(&fixture, rows, 6);
    uint32_t start = cellOf(&fixture, 0, 3);
    uint32_t goal = cellOf(&fixture, 11, 5);
    search(&fixture, WHEELED, start, goal);
    uint32_t expected[16];
    bool expectedComplete = false;
    uint32_t expectedCount = routeSearchWaypoints(&fixture.finder, expected, 16, &expectedComplete);

    routeSearchBegin(&fixture.finder, &fixture.grid, WHEELED, start, goal);
    uint32_t calls = 0;
    bool finished = false;
    while (!finished) {
        uint32_t budget = 1;
        finished = routeSearchContinue(&fixture.finder, &fixture.grid, &budget);
        calls++;
    }
    CHECK(calls > 10);
    uint32_t actual[16];
    bool actualComplete = false;
    CHECK(routeSearchWaypoints(&fixture.finder, actual, 16, &actualComplete) == expectedCount);
    CHECK(actualComplete == expectedComplete);
    CHECK(memcmp(actual, expected, expectedCount * sizeof expected[0]) == 0);

    /* With room for only two waypoints, the route is cut short. */
    bool complete = true;
    CHECK(routeSearchWaypoints(&fixture.finder, actual, 2, &complete) == 2 && !complete);
    CHECK(expectedCount > 2 && actual[1] == expected[1]);
    arenaDestroy(&fixture.arena);
}

int main(void) {
    testStraightDiagonal();
    testMovementClasses();
    testUnreachableGoal();
    testCornersAreNotCut();
    testBuildingsBlockCells();
    testSmallBudgets();
    return EXIT_SUCCESS;
}

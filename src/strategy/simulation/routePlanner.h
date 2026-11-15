#pragma once

#include "strategy/simulation/clusterMap.h"
#include "strategy/simulation/clusterSearch.h"
#include "strategy/simulation/grid.h"
#include "strategy/simulation/routeFinding.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The route planner finds the route of one unit in the layers of
 * routeFinding.md. A goal in the unit's own cluster is first searched for
 * inside that cluster. Otherwise the planner links the start and the goal
 * to the nodes of their clusters and searches the coarse route over the
 * cluster graph. The clusters along the coarse route form a corridor, and
 * an A* search limited to the corridor's cells then finds the detailed
 * route. Both searches can be spread over several ticks.
 *
 * The planner writes waypoints, the cells where the route turns, as the
 * cell search does. When they fill its capacity, the rest of the route is
 * left out, and the unit asks for it once it has used them.
 */

enum {
    /* The planner holds at most this many waypoints, which tests use for whole routes. */
    ROUTE_PLANNER_MAX_WAYPOINTS = 512,
};

/* The shared parts that every route search works on. */
typedef struct RouteContext {
    const Grid* grid;
    const ClusterMap* clusters;
    /* This finder serves the searches inside one cluster, which always finish at once. */
    RouteFinder* finder;
} RouteContext;

typedef enum PlannerPhase {
    PLANNER_IDLE,
    PLANNER_COARSE,
    PLANNER_DETAILED,
    PLANNER_FINISHED,
} PlannerPhase;

typedef struct RoutePlanner {
    ClusterSearch search;
    /* The detailed search has a finder of its own, because it lasts over several ticks. */
    RouteFinder finder;
    /* One byte per cluster, set for the clusters of the coarse route. */
    uint8_t* corridor;
    PlannerPhase phase;
    uint8_t movementClass;
    uint32_t startCell;
    uint32_t goalCell;
    uint32_t endCell;
    uint32_t capacity;
    uint32_t waypointCount;
    uint32_t waypoints[ROUTE_PLANNER_MAX_WAYPOINTS];
    /* This tells whether the waypoints reach the end of the route. */
    bool complete;
} RoutePlanner;

/* Returns the number of arena bytes that routePlannerCreate needs, without alignment. */
size_t routePlannerMemory(uint32_t cellCount, uint32_t clusterCount);

/* Takes the planner's memory for a grid of the given size from the arena. */
bool routePlannerCreate(RoutePlanner* planner, Arena* arena, uint32_t cellCount,
                        uint32_t clusterCount);

/*
 * Starts planning a route from the start cell to the goal cell, with room
 * for at most the given number of waypoints. The searches inside the
 * start's and the goal's cluster already happen here, and the cells they
 * take from their open lists are subtracted from the budget.
 */
void routePlannerBegin(RoutePlanner* planner, const RouteContext* context, uint8_t movementClass,
                       uint32_t startCell, uint32_t goalCell, uint32_t capacity, uint32_t* budget);

/* Continues planning within the budget. It returns true when the route is planned. */
bool routePlannerContinue(RoutePlanner* planner, const RouteContext* context, uint32_t* budget);

/*
 * Returns the cell in which the planned route ends: the goal when it can be
 * reached, and otherwise a reachable cell close to it.
 */
uint32_t routePlannerEnd(const RoutePlanner* planner);

/* Writes the planner's state, with both of its searches, for a saved game. */
void routePlannerSave(const RoutePlanner* planner, const ClusterMap* clusters, ByteWriter* writer);

/*
 * Restores what routePlannerSave wrote into a planner of the same grid and
 * cluster map. It returns false when the bytes are malformed or describe a
 * plan outside the map.
 */
bool routePlannerRestore(RoutePlanner* planner, const RouteContext* context, ByteReader* reader);

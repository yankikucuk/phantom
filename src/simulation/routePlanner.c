#include "simulation/routePlanner.h"

size_t routePlannerMemory(uint32_t cellCount, uint32_t clusterCount) {
    return clusterSearchMemory(clusterCount) + routeFinderMemory(cellCount) + clusterCount;
}

bool routePlannerCreate(RoutePlanner* planner, Arena* arena, uint32_t cellCount,
                        uint32_t clusterCount) {
    *planner = (RoutePlanner){0};
    planner->corridor = arenaAllocate(arena, clusterCount, 1);
    return planner->corridor != NULL &&
           clusterSearchCreate(&planner->search, arena, clusterCount) &&
           routeFinderCreate(&planner->finder, arena, cellCount);
}

/* Runs a search inside one cluster to its end and subtracts its cells from the budget. */
static void searchInside(const RouteContext* context, const RouteQuery* query, uint32_t* budget) {
    uint32_t spent = routeSearchComplete(context->finder, context->grid, query);
    *budget = spent >= *budget ? 0 : *budget - spent;
}

static uint32_t clusterOf(const RouteContext* context, uint32_t cell) {
    return clusterOfCell(context->clusters, context->grid, cell);
}

/* Takes the waypoints and the end of a finished cell search. */
static void finish(RoutePlanner* planner, RouteFinder* finder) {
    planner->waypointCount =
        routeSearchWaypoints(finder, planner->waypoints, planner->capacity, &planner->complete);
    planner->endCell = routeSearchEnd(finder);
    planner->phase = PLANNER_FINISHED;
}

/*
 * Links the start to the nodes of its cluster, and the nodes of the goal's
 * cluster to the goal, with searches inside those two clusters. A goal that
 * cannot be entered gets no links, so the coarse search looks for the node
 * closest to it instead.
 */
static void linkStartAndGoal(RoutePlanner* planner, const RouteContext* context, uint32_t* budget) {
    const ClusterNode* nodes = context->clusters->layers[planner->movementClass].nodes;
    ClusterSearch* search = &planner->search;
    clusterSearchBegin(search, context->clusters, context->grid, planner->movementClass,
                       planner->goalCell, false);
    uint32_t startCluster = clusterOf(context, planner->startCell);
    RouteQuery query = {planner->movementClass, planner->startCell, GRID_OUTSIDE, false,
                        clusterArea(context->clusters, context->grid, startCluster)};
    searchInside(context, &query, budget);
    for (uint32_t slot = 0; slot < CLUSTER_SLOTS; slot++) {
        uint32_t node = startCluster * CLUSTER_SLOTS + slot;
        uint32_t cost = routeSearchCost(context->finder, nodes[node].cell);
        if (cost != ROUTE_NO_PATH) {
            clusterSearchSeed(search, context->clusters, context->grid, node, cost);
        }
    }
    if (routeWeight(context->grid, planner->movementClass, planner->goalCell) == 0) {
        return;
    }
    uint32_t goalCluster = search->goalCluster;
    query = (RouteQuery){planner->movementClass, planner->goalCell, GRID_OUTSIDE, true,
                         clusterArea(context->clusters, context->grid, goalCluster)};
    searchInside(context, &query, budget);
    for (uint32_t slot = 0; slot < CLUSTER_SLOTS; slot++) {
        search->goalLinks[slot] =
            routeSearchCost(context->finder, nodes[goalCluster * CLUSTER_SLOTS + slot].cell);
    }
}

void routePlannerBegin(RoutePlanner* planner, const RouteContext* context, uint8_t movementClass,
                       uint32_t startCell, uint32_t goalCell, uint32_t capacity, uint32_t* budget) {
    planner->movementClass = movementClass;
    planner->startCell = startCell;
    planner->goalCell = goalCell;
    planner->capacity =
        capacity < ROUTE_PLANNER_MAX_WAYPOINTS ? capacity : ROUTE_PLANNER_MAX_WAYPOINTS;
    uint32_t startCluster = clusterOf(context, startCell);
    if (startCluster == clusterOf(context, goalCell)) {
        RouteQuery query = {movementClass, startCell, goalCell, false,
                            clusterArea(context->clusters, context->grid, startCluster)};
        searchInside(context, &query, budget);
        if (routeSearchEnd(context->finder) == goalCell) {
            finish(planner, context->finder);
            return;
        }
    }
    linkStartAndGoal(planner, context, budget);
    planner->phase = PLANNER_COARSE;
}

/*
 * Marks the clusters of the coarse route as the corridor and starts the
 * detailed search inside it. The coarse route ends at the goal, or at the
 * node closest to it when the goal cannot be reached, and the start's own
 * cluster always belongs to the corridor.
 */
static void beginDetailed(RoutePlanner* planner, const RouteContext* context) {
    ClusterSearch* search = &planner->search;
    const ClusterMap* clusters = context->clusters;
    for (uint32_t cluster = 0; cluster < clusters->count; cluster++) {
        planner->corridor[cluster] = 0;
    }
    planner->corridor[clusterOf(context, planner->startCell)] = 1;
    bool reachesGoal = clusterSearchCost(search, search->goalNode) != ROUTE_NO_PATH;
    uint32_t last = reachesGoal ? search->goalNode : search->closestNode;
    uint32_t length = last == ROUTE_NO_PATH ? 0 : clusterSearchTrace(search, last);
    for (uint32_t step = 0; step < length; step++) {
        uint32_t node = search->chain[step];
        uint32_t cell = node == search->goalNode
                            ? planner->goalCell
                            : clusters->layers[planner->movementClass].nodes[node].cell;
        planner->corridor[clusterOf(context, cell)] = 1;
    }
    RouteQuery query = {
        .movementClass = planner->movementClass,
        .start = planner->startCell,
        .goal = planner->goalCell,
        .area = routeAreaOfGrid(context->grid),
    };
    query.area.clusterMask = planner->corridor;
    query.area.clusterEdge = CLUSTER_EDGE;
    query.area.clusterColumns = clusters->columns;
    routeSearchBeginQuery(&planner->finder, context->grid, &query);
    planner->phase = PLANNER_DETAILED;
}

bool routePlannerContinue(RoutePlanner* planner, const RouteContext* context, uint32_t* budget) {
    if (planner->phase == PLANNER_COARSE) {
        if (!clusterSearchContinue(&planner->search, context->clusters, context->grid, budget)) {
            return false;
        }
        beginDetailed(planner, context);
    }
    if (planner->phase == PLANNER_DETAILED) {
        if (!routeSearchContinue(&planner->finder, context->grid, budget)) {
            return false;
        }
        finish(planner, &planner->finder);
    }
    return true;
}

uint32_t routePlannerEnd(const RoutePlanner* planner) {
    return planner->endCell;
}

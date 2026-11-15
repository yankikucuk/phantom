#include "strategy/simulation/systems.h"

/*
 * The route system works on routes within a budget of nodes per tick, as
 * routeFinding.md decides. Route requests wait in a queue, and the route
 * planner works on them one by one with the hierarchical search. Groups
 * that share a flow field are served by the flow fields, which may spend
 * half of the budget first, so that neither kind of work starves the
 * other. Before any search, the clusters that buildings have changed are
 * rebuilt, and the plans and fields that relied on them start over.
 *
 * An entity whose request waits in the queue does not stand still: it
 * walks a leg toward its goal, found by a search in the square of cells
 * around it, and another from where that leg ends, until its own plan
 * begins, which then starts where the entity stands. The legs have a
 * budget of their own, so they never slow the planner down, and
 * tenthMilestoneSimulation.md explains why they are not the coarse route.
 */

enum {
    /* The searches of one tick may take this many nodes from their open lists. */
    ROUTE_BUDGET_PER_TICK = 16384,
    /* The legs of one tick may take this many nodes; a leg begun is always finished. */
    LEG_BUDGET_PER_TICK = 4096,
    /* A leg ends at most this many cells from where it starts, along either axis. */
    LEG_REACH = 16,
};

uint8_t movementClassOf(const World* world, uint32_t index) {
    return world->definitions.entityTypes[world->entityTypes[index]].movement.movementClass;
}

bool entityFlies(const World* world, uint32_t index) {
    const EntityRecord* record = entityAtIndex(world, index);
    return record != NULL && (record->components & COMPONENT_MOVEMENT) &&
           world->grid.flying[movementClassOf(world, index)];
}

RouteContext routeContextOf(World* world) {
    return (RouteContext){&world->grid, &world->clusters, &world->routeFinder};
}

void leaveFlowField(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    if (movement->flowField != 0) {
        flowFieldsLeave(&world->flowFields, movement->flowField - 1);
        movement->flowField = 0;
    }
}

void joinFlowField(World* world, uint32_t index, int32_t slot, WorldPosition goal) {
    leaveFlowField(world, index);
    Movement* movement = &world->movements[index];
    movement->goal = goal;
    movement->routeEnd = goal;
    movement->state = MOVEMENT_FLOWING;
    movement->waypointCount = 0;
    movement->nextWaypoint = 0;
    movement->stalledTicks = 0;
    movement->closestDistance = FIXED_MAX;
    movement->flowField = (uint8_t)(slot + 1);
    WorldPosition position = world->positions[index];
    uint32_t cell = gridCellAt(&world->grid, position.x, position.y);
    flowFieldsJoin(&world->flowFields, slot, clusterOfCell(&world->clusters, &world->grid, cell));
}

static void queueRouteRequest(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    if (movement->routeRequested) {
        return;
    }
    if (world->routeRequestCount == WORLD_MAX_ENTITIES) {
        stopMoving(world, index);
        return;
    }
    uint32_t slot = (world->routeRequestFirst + world->routeRequestCount) % WORLD_MAX_ENTITIES;
    world->routeRequests[slot] = poolHandleAt(&world->entities, index);
    world->routeRequestCount++;
    movement->routeRequested = true;
}

/* Sends a flying entity straight to its goal: its route is one waypoint, the goal itself. */
static void flyStraight(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    movement->routeEnd = movement->goal;
    movement->waypoints[0] = gridCellAt(&world->grid, movement->goal.x, movement->goal.y);
    movement->waypointCount = 1;
    movement->routeComplete = true;
    movement->state = MOVEMENT_FOLLOWING;
}

void requestRoute(World* world, uint32_t index, WorldPosition goal) {
    leaveFlowField(world, index);
    Movement* movement = &world->movements[index];
    movement->goal = goal;
    movement->state = MOVEMENT_WAITING;
    movement->waypointCount = 0;
    movement->nextWaypoint = 0;
    movement->stalledTicks = 0;
    movement->closestDistance = FIXED_MAX;
    movement->waitsInPlace = false;
    if (entityFlies(world, index)) {
        flyStraight(world, index);
        return;
    }
    queueRouteRequest(world, index);
}

static Handle takeRouteRequest(World* world) {
    Handle entity = world->routeRequests[world->routeRequestFirst];
    world->routeRequestFirst = (world->routeRequestFirst + 1) % WORLD_MAX_ENTITIES;
    world->routeRequestCount--;
    return entity;
}

/* Starts planning for the next waiting entity. It returns false when none waits. */
static bool beginNextPlan(World* world, const RouteContext* context, uint32_t* budget) {
    while (world->routeRequestCount > 0) {
        Handle entity = takeRouteRequest(world);
        int32_t index = livingIndex(world, entity);
        if (index < 0) {
            continue;
        }
        Movement* movement = &world->movements[index];
        if (movement->state != MOVEMENT_WAITING) {
            movement->routeRequested = false;
            continue;
        }
        /* The entity stops its leg, so the plan starts in the cell where it stands. */
        movement->waypointCount = 0;
        movement->nextWaypoint = 0;
        WorldPosition position = world->positions[index];
        uint32_t start = gridCellAt(&world->grid, position.x, position.y);
        uint32_t goal = gridCellAt(&world->grid, movement->goal.x, movement->goal.y);
        world->routeSearchEntity = entity;
        world->routeSearchGoal = movement->goal;
        routePlannerBegin(&world->planner, context, movementClassOf(world, (uint32_t)index), start,
                          goal, WORLD_MAX_WAYPOINTS, budget);
        return true;
    }
    return false;
}

static bool samePosition(WorldPosition first, WorldPosition second) {
    return first.x == second.x && first.y == second.y && first.z == second.z;
}

/* Gives the planned route to its entity, unless the entity wants another one by now. */
static void finishPlan(World* world) {
    int32_t index = livingIndex(world, world->routeSearchEntity);
    world->routeSearchEntity = HANDLE_NONE;
    if (index < 0) {
        return;
    }
    Movement* movement = &world->movements[index];
    movement->routeRequested = false;
    if (movement->state != MOVEMENT_WAITING) {
        return;
    }
    if (!samePosition(movement->goal, world->routeSearchGoal)) {
        queueRouteRequest(world, (uint32_t)index);
        return;
    }
    const RoutePlanner* planner = &world->planner;
    uint32_t count = planner->waypointCount;
    for (uint32_t number = 0; number < count; number++) {
        movement->waypoints[number] = planner->waypoints[number];
    }
    uint32_t end = routePlannerEnd(planner);
    if (count == 0) {
        /* The route ends in the start cell, so the entity only walks inside it. */
        movement->waypoints[0] = end;
        count = 1;
    }
    bool reachesGoal = end == gridCellAt(&world->grid, movement->goal.x, movement->goal.y);
    movement->routeEnd =
        reachesGoal ? movement->goal : cellCentre(&world->grid, end, movement->goal.z);
    movement->waypointCount = (uint8_t)count;
    movement->nextWaypoint = 0;
    movement->routeComplete = planner->complete;
    movement->state = MOVEMENT_FOLLOWING;
    /* A leg walked meanwhile measured its progress toward its own end. */
    movement->stalledTicks = 0;
    movement->closestDistance = FIXED_MAX;
}

static void planRoutes(World* world, const RouteContext* context, uint32_t* budget) {
    while (*budget > 0) {
        if (handleIsNone(world->routeSearchEntity) && !beginNextPlan(world, context, budget)) {
            return;
        }
        if (!routePlannerContinue(&world->planner, context, budget)) {
            return;
        }
        finishPlan(world);
    }
}

static int32_t clampTo(int32_t value, int32_t low, int32_t high) {
    if (value < low) {
        return low;
    }
    return value > high ? high : value;
}

/*
 * Searches a leg for the waiting entity: the way to the cell of the square
 * of LEG_REACH cells around it that lies nearest its goal, or to the
 * reachable cell nearest that one. It returns the nodes that the search
 * took. An entity that the leg would bring no nearer waits in place.
 */
static uint32_t findLeg(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    const Grid* grid = &world->grid;
    WorldPosition position = world->positions[index];
    uint32_t start = gridCellAt(grid, position.x, position.y);
    int32_t x = (int32_t)(start % grid->width);
    int32_t y = (int32_t)(start / grid->width);
    RouteArea area = {
        clampTo(x - LEG_REACH, 0, (int32_t)grid->width - 1),
        clampTo(y - LEG_REACH, 0, (int32_t)grid->height - 1),
        clampTo(x + LEG_REACH, 0, (int32_t)grid->width - 1),
        clampTo(y + LEG_REACH, 0, (int32_t)grid->height - 1),
        NULL,
        0,
        0,
    };
    int32_t goalX = clampTo(fixedFloor(movement->goal.x), area.left, area.right);
    int32_t goalY = clampTo(fixedFloor(movement->goal.y), area.bottom, area.top);
    RouteQuery query = {movementClassOf(world, index), start, gridCell(grid, goalX, goalY), false,
                        area};
    uint32_t spent = routeSearchComplete(&world->routeFinder, grid, &query);
    uint32_t end = routeSearchEnd(&world->routeFinder);
    bool complete = false;
    uint32_t count = end == start ? 0
                                  : routeSearchWaypoints(&world->routeFinder, movement->waypoints,
                                                         WORLD_MAX_WAYPOINTS, &complete);
    if (count == 0) {
        movement->waitsInPlace = true;
        return spent;
    }
    movement->waypointCount = (uint8_t)count;
    movement->nextWaypoint = 0;
    movement->routeComplete = false;
    movement->routeEnd = cellCentre(grid, movement->waypoints[count - 1], movement->goal.z);
    movement->stalledTicks = 0;
    movement->closestDistance = FIXED_MAX;
    return spent;
}

/* Tells whether the entity waits for its route in the queue and may take a leg. */
static bool wantsLeg(const World* world, uint32_t index) {
    const EntityRecord* record = entityAtIndex(world, index);
    if (record == NULL || record->dying || !(record->components & COMPONENT_MOVEMENT)) {
        return false;
    }
    const Movement* movement = &world->movements[index];
    return movement->state == MOVEMENT_WAITING && movement->routeRequested &&
           movement->waypointCount == 0 && !movement->waitsInPlace &&
           !handleEquals(poolHandleAt(&world->entities, index), world->routeSearchEntity);
}

/*
 * Gives legs to the entities that wait in the queue without one, in the
 * order of their slots, until the legs' budget of the tick is spent.
 */
static void findLegs(World* world) {
    if (!world->waitingUnitsWalk) {
        return;
    }
    uint32_t budget = LEG_BUDGET_PER_TICK;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES && budget > 0; index++) {
        if (wantsLeg(world, index)) {
            uint32_t spent = findLeg(world, index);
            budget = spent >= budget ? 0 : budget - spent;
        }
    }
}

/*
 * Rebuilds the clusters that buildings changed. A plan that is under way
 * relies on the old cluster graph, so it starts again from its beginning.
 */
static void updateClusters(World* world, const RouteContext* context, uint32_t* budget) {
    if (!clusterMapUpdate(&world->clusters, &world->grid, &world->routeFinder)) {
        return;
    }
    flowFieldsInvalidate(&world->flowFields, &world->clusters);
    if (!handleIsNone(world->routeSearchEntity)) {
        RoutePlanner* planner = &world->planner;
        routePlannerBegin(planner, context, planner->movementClass, planner->startCell,
                          planner->goalCell, WORLD_MAX_WAYPOINTS, budget);
    }
}

void findRoutes(World* world) {
    RouteContext context = routeContextOf(world);
    uint32_t budget = ROUTE_BUDGET_PER_TICK;
    updateClusters(world, &context, &budget);
    uint32_t fieldBudget = budget / 2;
    budget -= fieldBudget;
    flowFieldsWork(&world->flowFields, &context, &fieldBudget);
    /* Whatever the fields left over passes on to the single routes, and back again. */
    budget += fieldBudget;
    planRoutes(world, &context, &budget);
    flowFieldsWork(&world->flowFields, &context, &budget);
    findLegs(world);
}

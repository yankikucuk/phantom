#include "simulation/systems.h"

/*
 * Movement works in three steps. Route requests wait in a queue, and the
 * route system searches them one by one within a budget of grid cells per
 * tick, as routeFinding.md decides. The movement system then turns each
 * entity toward its next waypoint and moves it at its speed divided by
 * the cost of the cell it stands on. Finally the separation system pushes
 * overlapping entities apart, which is the simple local avoidance of this
 * milestone.
 */

enum {
    /* The route searches of one tick may take this many cells from their open lists. */
    ROUTE_BUDGET_PER_TICK = 4096,
};

/* An entity that faces further away from its way than this turns before it moves. */
static const int32_t TURN_BEFORE_MOVING = ANGLE_QUARTER_TURN / 2;

/* Getting closer to the goal by less than this does not count as progress. */
static const Fixed PROGRESS_STEP = FIXED_ONE / 16;

/* An entity that stalls this close to its goal counts as arrived. */
static const Fixed ARRIVAL_DISTANCE = 2 * FIXED_ONE;

/* After this many seconds without progress, an entity gives up or searches again. */
static const uint32_t STALL_SECONDS = 2;

static const MovementDefinition* movementOf(const World* world, uint32_t index) {
    return &world->definitions.entityTypes[world->entityTypes[index]].movement;
}

static Fixed distanceBetween(WorldPosition from, WorldPosition to) {
    return fixedLength(to.x - from.x, to.y - from.y);
}

static WorldPosition cellCentre(const Grid* grid, uint32_t cell, Fixed z) {
    Fixed half = FIXED_ONE / 2;
    return (WorldPosition){fixedFromInt((int32_t)(cell % grid->width)) + half,
                           fixedFromInt((int32_t)(cell / grid->width)) + half, z};
}

static bool samePosition(WorldPosition first, WorldPosition second) {
    return first.x == second.x && first.y == second.y && first.z == second.z;
}

Angle turnToward(Angle facing, Angle wanted, Angle turnRate) {
    int32_t difference = angleDifference(facing, wanted);
    if (difference <= turnRate && difference >= -(int32_t)turnRate) {
        return wanted;
    }
    return difference > 0 ? (Angle)(facing + turnRate) : (Angle)(facing - turnRate);
}

void stopMoving(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    movement->state = MOVEMENT_IDLE;
    movement->waypointCount = 0;
    movement->nextWaypoint = 0;
    movement->goal = world->positions[index];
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

void requestRoute(World* world, uint32_t index, WorldPosition goal) {
    Movement* movement = &world->movements[index];
    movement->goal = goal;
    movement->state = MOVEMENT_WAITING;
    movement->waypointCount = 0;
    movement->nextWaypoint = 0;
    movement->stalledTicks = 0;
    movement->closestDistance = FIXED_MAX;
    queueRouteRequest(world, index);
}

static Handle takeRouteRequest(World* world) {
    Handle entity = world->routeRequests[world->routeRequestFirst];
    world->routeRequestFirst = (world->routeRequestFirst + 1) % WORLD_MAX_ENTITIES;
    world->routeRequestCount--;
    return entity;
}

/* Starts the search for the next waiting entity. It returns false when none waits. */
static bool beginNextSearch(World* world) {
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
        WorldPosition position = world->positions[index];
        uint32_t start = gridCellAt(&world->grid, position.x, position.y);
        uint32_t goal = gridCellAt(&world->grid, movement->goal.x, movement->goal.y);
        routeSearchBegin(&world->routeFinder, &world->grid,
                         movementOf(world, (uint32_t)index)->movementClass, start, goal);
        world->routeSearchEntity = entity;
        world->routeSearchGoal = movement->goal;
        return true;
    }
    return false;
}

/* Gives the finished route to its entity, unless the entity wants another one by now. */
static void finishSearch(World* world) {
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
    bool complete = true;
    uint32_t count = routeSearchWaypoints(&world->routeFinder, movement->waypoints,
                                          WORLD_MAX_WAYPOINTS, &complete);
    uint32_t end = routeSearchEnd(&world->routeFinder);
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
    movement->routeComplete = complete;
    movement->state = MOVEMENT_FOLLOWING;
}

void findRoutes(World* world) {
    uint32_t budget = ROUTE_BUDGET_PER_TICK;
    while (budget > 0) {
        if (handleIsNone(world->routeSearchEntity) && !beginNextSearch(world)) {
            return;
        }
        if (!routeSearchContinue(&world->routeFinder, &world->grid, &budget)) {
            return;
        }
        finishSearch(world);
    }
}

/* Returns the point that the entity walks toward now. */
static WorldPosition currentTarget(const World* world, const Movement* movement, Fixed z) {
    bool last = movement->nextWaypoint + 1 == movement->waypointCount;
    if (last && movement->routeComplete) {
        return movement->routeEnd;
    }
    return cellCentre(&world->grid, movement->waypoints[movement->nextWaypoint], z);
}

/* Watches whether the entity still gets closer to the end of its route. */
static void trackProgress(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    Fixed distance = distanceBetween(world->positions[index], movement->routeEnd);
    if (distance + PROGRESS_STEP < movement->closestDistance) {
        movement->closestDistance = distance;
        movement->stalledTicks = 0;
        return;
    }
    movement->stalledTicks++;
    if (movement->stalledTicks < STALL_SECONDS * world->definitions.ticksPerSecond) {
        return;
    }
    if (distance < ARRIVAL_DISTANCE) {
        stopMoving(world, index);
    } else {
        requestRoute(world, index, movement->goal);
    }
}

static void reachWaypoint(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    movement->nextWaypoint++;
    if (movement->nextWaypoint < movement->waypointCount) {
        return;
    }
    if (movement->routeComplete) {
        stopMoving(world, index);
    } else {
        requestRoute(world, index, movement->goal);
    }
}

/* Returns the cost of the cell under the entity, or one on a cell it was pushed onto. */
static Fixed costHere(const World* world, uint8_t movementClass, WorldPosition position) {
    Fixed cost =
        gridCost(&world->grid, movementClass, gridCellAt(&world->grid, position.x, position.y));
    return cost > 0 ? cost : FIXED_ONE;
}

static bool canEnter(const World* world, uint8_t movementClass, WorldPosition from,
                     WorldPosition to) {
    uint32_t target = gridCellAt(&world->grid, to.x, to.y);
    return target == gridCellAt(&world->grid, from.x, from.y) ||
           gridCost(&world->grid, movementClass, target) > 0;
}

static void moveEntity(World* world, uint32_t index) {
    const MovementDefinition* definition = movementOf(world, index);
    Movement* movement = &world->movements[index];
    WorldPosition* position = &world->positions[index];
    WorldPosition target = currentTarget(world, movement, position->z);
    Fixed deltaX = target.x - position->x;
    Fixed deltaY = target.y - position->y;
    Fixed distance = fixedLength(deltaX, deltaY);
    if (distance > 0) {
        Angle wanted = angleOfVector(deltaX, deltaY);
        world->facings[index] = turnToward(world->facings[index], wanted, definition->turnRate);
        int32_t remainingTurn = angleDifference(world->facings[index], wanted);
        if (remainingTurn > TURN_BEFORE_MOVING || remainingTurn < -TURN_BEFORE_MOVING) {
            trackProgress(world, index);
            return;
        }
    }
    Fixed step =
        fixedDivide(definition->speed, costHere(world, definition->movementClass, *position));
    if (distance <= step) {
        *position = target;
        reachWaypoint(world, index);
        return;
    }
    Fixed share = fixedDivide(step, distance);
    WorldPosition next = {position->x + fixedMultiply(deltaX, share),
                          position->y + fixedMultiply(deltaY, share), position->z};
    if (canEnter(world, definition->movementClass, *position, next)) {
        *position = next;
    }
    trackProgress(world, index);
}

void moveEntities(World* world) {
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record != NULL && (record->components & COMPONENT_MOVEMENT) &&
            world->movements[index].state == MOVEMENT_FOLLOWING) {
            moveEntity(world, index);
        }
    }
}

static Fixed largestRadius(const World* world) {
    Fixed largest = 0;
    for (uint32_t type = 0; type < world->definitions.entityTypeCount; type++) {
        Fixed radius = world->definitions.entityTypes[type].radius;
        largest = radius > largest ? radius : largest;
    }
    return largest;
}

/*
 * Sums how far the entity must move to leave the entities it overlaps.
 * Each of two overlapping entities takes half of the overlap, and two
 * entities at exactly the same point part along the x axis in the order
 * of their index, so the result never depends on chance.
 */
static WorldPosition overlapPush(const World* world, uint32_t index, Fixed reach) {
    WorldPosition push = {0};
    WorldPosition position = world->positions[index];
    Fixed radius = world->definitions.entityTypes[world->entityTypes[index]].radius;
    NeighbourWalk walk = beginNeighbourWalk(world, position, reach);
    uint32_t other = 0;
    while (nextNeighbour(world, &walk, &other)) {
        if (other == index || !(entityAtIndex(world, other)->components & COMPONENT_MOVEMENT)) {
            continue;
        }
        Fixed deltaX = position.x - world->positions[other].x;
        Fixed deltaY = position.y - world->positions[other].y;
        Fixed distance = fixedLength(deltaX, deltaY);
        Fixed reachTogether =
            radius + world->definitions.entityTypes[world->entityTypes[other]].radius;
        if (distance >= reachTogether) {
            continue;
        }
        Fixed halfOverlap = (reachTogether - distance) / 2;
        if (distance == 0) {
            push.x += index < other ? -halfOverlap : halfOverlap;
            continue;
        }
        Fixed share = fixedDivide(halfOverlap, distance);
        push.x += fixedMultiply(deltaX, share);
        push.y += fixedMultiply(deltaY, share);
    }
    return push;
}

/*
 * Limits a push to half of the entity's radius per tick. That is more than
 * a unit moves in one tick, so a crowd parts even while units drive into
 * it, yet no unit jumps.
 */
static WorldPosition limitPush(WorldPosition push, Fixed radius) {
    Fixed limit = radius / 2;
    Fixed length = fixedLength(push.x, push.y);
    if (length <= limit) {
        return push;
    }
    Fixed share = fixedDivide(limit, length);
    return (WorldPosition){fixedMultiply(push.x, share), fixedMultiply(push.y, share), 0};
}

/* Moves the entity by its push, axis by axis, without entering closed cells. */
static void applyPush(World* world, uint32_t index, WorldPosition push) {
    uint8_t movementClass = movementOf(world, index)->movementClass;
    WorldPosition* position = &world->positions[index];
    WorldPosition alongX = {position->x + push.x, position->y, position->z};
    if (alongX.x >= 0 && alongX.x < fixedFromInt((int32_t)world->grid.width) &&
        canEnter(world, movementClass, *position, alongX)) {
        *position = alongX;
    }
    WorldPosition alongY = {position->x, position->y + push.y, position->z};
    if (alongY.y >= 0 && alongY.y < fixedFromInt((int32_t)world->grid.height) &&
        canEnter(world, movementClass, *position, alongY)) {
        *position = alongY;
    }
}

void separateEntities(World* world) {
    rebuildNeighbours(world);
    Fixed reachExtra = largestRadius(world);
    /* The pushes are all measured first and applied afterwards, so the order does not matter. */
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        world->pushes[index] = (WorldPosition){0};
        if (record != NULL && (record->components & COMPONENT_MOVEMENT)) {
            Fixed radius = world->definitions.entityTypes[world->entityTypes[index]].radius;
            world->pushes[index] =
                limitPush(overlapPush(world, index, radius + reachExtra), radius);
        }
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        WorldPosition push = world->pushes[index];
        if (push.x != 0 || push.y != 0) {
            applyPush(world, index, push);
        }
    }
}

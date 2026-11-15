#include "strategy/simulation/systems.h"

/*
 * Movement works in three steps. The route system plans routes and flow
 * fields within its budget. The movement system then turns each entity
 * toward its next waypoint, or toward the neighbouring cell that its
 * group's flow field points to, and moves it at its speed divided by the
 * cost of the cell it stands on; an entity that waits for its route walks
 * the leg that the route system gave it. Finally the separation system
 * pushes overlapping entities apart, which is the simple local avoidance. A
 * flying entity has a route of one waypoint, its goal, and every cell
 * costs it one, so it flies straight over everything.
 */

/* An entity that faces further away from its way than this turns before it moves. */
static const int32_t TURN_BEFORE_MOVING = ANGLE_QUARTER_TURN / 2;

/* Getting closer to the goal by less than this does not count as progress. */
static const Fixed PROGRESS_STEP = FIXED_ONE / 16;

/* An entity that stalls this close to its goal counts as arrived. */
static const Fixed ARRIVAL_DISTANCE = 2 * FIXED_ONE;

/* After this many seconds without progress, an entity gives up or searches again. */
static const uint32_t STALL_SECONDS = 2;

/* A member of a group leaves the flow field this close to its own goal. */
static const Fixed LEAVE_FIELD_DISTANCE = 3 * FIXED_ONE;

/* A member also leaves when it is this much nearer to the group's goal than its own goal is. */
static const Fixed LEAVE_FIELD_MARGIN = 2 * FIXED_ONE;

static const MovementDefinition* movementOf(const World* world, uint32_t index) {
    return &world->definitions.entityTypes[world->entityTypes[index]].movement;
}

static Fixed distanceBetween(WorldPosition from, WorldPosition to) {
    return fixedLength(to.x - from.x, to.y - from.y);
}

WorldPosition cellCentre(const Grid* grid, uint32_t cell, Fixed z) {
    Fixed half = FIXED_ONE / 2;
    return (WorldPosition){fixedFromInt((int32_t)(cell % grid->width)) + half,
                           fixedFromInt((int32_t)(cell / grid->width)) + half, z};
}

Angle turnToward(Angle facing, Angle wanted, Angle turnRate) {
    int32_t difference = angleDifference(facing, wanted);
    if (difference <= turnRate && difference >= -(int32_t)turnRate) {
        return wanted;
    }
    return difference > 0 ? (Angle)(facing + turnRate) : (Angle)(facing - turnRate);
}

void stopMoving(World* world, uint32_t index) {
    leaveFlowField(world, index);
    Movement* movement = &world->movements[index];
    movement->state = MOVEMENT_IDLE;
    movement->waypointCount = 0;
    movement->nextWaypoint = 0;
    movement->goal = world->positions[index];
}

/*
 * Stops an entity that has arrived. A formation ends with the move, while
 * an attack move ends only when the weapon system finds no enemy left.
 */
static void arrive(World* world, uint32_t index) {
    stopMoving(world, index);
    world->orders[index].speedLimit = 0;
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
        arrive(world, index);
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
        arrive(world, index);
    } else {
        requestRoute(world, index, movement->goal);
    }
}

/* Returns the cost of the cell under the entity, or one on a cell it was pushed onto. */
static Fixed costHere(const World* world, uint8_t movementClass, WorldPosition position) {
    Fixed cost =
        gridMoveCost(&world->grid, movementClass, gridCellAt(&world->grid, position.x, position.y));
    return cost > 0 ? cost : FIXED_ONE;
}

static bool canEnter(const World* world, uint8_t movementClass, WorldPosition from,
                     WorldPosition to) {
    uint32_t target = gridCellAt(&world->grid, to.x, to.y);
    return target == gridCellAt(&world->grid, from.x, from.y) ||
           gridMoveCost(&world->grid, movementClass, target) > 0;
}

/*
 * Returns the step shortened by the climb of the way toward the target:
 * the step's length is divided by 1 + climb * grade, where the grade is
 * the height gained over the full step, per world unit. A class without
 * climb, a flying class, and a step that does not rise keep the step.
 */
static Fixed slowedByClimb(const World* world, uint8_t movementClass, WorldPosition from,
                           WorldPosition target, Fixed step) {
    Fixed climb = world->definitions.movementClasses[movementClass].climb;
    Fixed distance = fixedLength(target.x - from.x, target.y - from.y);
    if (climb == 0 || world->grid.flying[movementClass] || !world->hasHeights || distance == 0 ||
        step == 0) {
        return step;
    }
    Fixed share = distance < step ? FIXED_ONE : fixedDivide(step, distance);
    Fixed reach = distance < step ? distance : step;
    Fixed nextX = from.x + fixedMultiply(target.x - from.x, share);
    Fixed nextY = from.y + fixedMultiply(target.y - from.y, share);
    Fixed rise =
        gridHeightAt(&world->grid, nextX, nextY) - gridHeightAt(&world->grid, from.x, from.y);
    if (rise <= 0) {
        return step;
    }
    Fixed grade = fixedDivide(rise, reach);
    return fixedDivide(step, FIXED_ONE + fixedMultiply(climb, grade));
}

/*
 * Turns the entity toward the target and moves it at its speed. An entity
 * that faces too far away only turns. It returns true when the entity
 * stands on the target.
 */
static bool approach(World* world, uint32_t index, WorldPosition target) {
    const MovementDefinition* definition = movementOf(world, index);
    WorldPosition* position = &world->positions[index];
    Fixed deltaX = target.x - position->x;
    Fixed deltaY = target.y - position->y;
    Fixed distance = fixedLength(deltaX, deltaY);
    if (distance > 0) {
        Angle wanted = angleOfVector(deltaX, deltaY);
        world->facings[index] = turnToward(world->facings[index], wanted, definition->turnRate);
        int32_t remainingTurn = angleDifference(world->facings[index], wanted);
        if (remainingTurn > TURN_BEFORE_MOVING || remainingTurn < -TURN_BEFORE_MOVING) {
            return false;
        }
    }
    Fixed speed = definition->speed;
    Fixed limit = world->orders[index].speedLimit;
    speed = limit > 0 && limit < speed ? limit : speed;
    Fixed step = fixedDivide(speed, costHere(world, definition->movementClass, *position));
    step = slowedByClimb(world, definition->movementClass, *position, target, step);
    if (distance <= step) {
        *position = target;
        return true;
    }
    Fixed share = fixedDivide(step, distance);
    WorldPosition next = {position->x + fixedMultiply(deltaX, share),
                          position->y + fixedMultiply(deltaY, share), position->z};
    if (canEnter(world, definition->movementClass, *position, next)) {
        *position = next;
    }
    return false;
}

static void followRoute(World* world, uint32_t index) {
    WorldPosition target =
        currentTarget(world, &world->movements[index], world->positions[index].z);
    if (approach(world, index, target)) {
        reachWaypoint(world, index);
        return;
    }
    trackProgress(world, index);
}

/*
 * Walks the leg of an entity that waits for its route. At the leg's end
 * the entity drops it, so the route system may give it the next one, and
 * an entity that makes no progress on its leg drops it and waits in place
 * rather than asking for a route again, because its request is queued.
 */
static void walkLeg(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    WorldPosition target = cellCentre(&world->grid, movement->waypoints[movement->nextWaypoint],
                                      world->positions[index].z);
    if (approach(world, index, target)) {
        movement->nextWaypoint++;
        if (movement->nextWaypoint == movement->waypointCount) {
            movement->waypointCount = 0;
            movement->nextWaypoint = 0;
        }
        return;
    }
    Fixed distance = distanceBetween(world->positions[index], movement->routeEnd);
    if (distance + PROGRESS_STEP < movement->closestDistance) {
        movement->closestDistance = distance;
        movement->stalledTicks = 0;
    } else if (++movement->stalledTicks >= STALL_SECONDS * world->definitions.ticksPerSecond) {
        movement->waypointCount = 0;
        movement->nextWaypoint = 0;
        movement->waitsInPlace = true;
    }
}

/*
 * A member leaves its group's flow field for a route of its own once it is
 * near its own goal, or once it is about as near to the group's goal as its
 * own goal is, because the last stretch is different for every member.
 */
static bool reachesGroup(const World* world, const FlowField* field, const Movement* movement,
                         WorldPosition position) {
    WorldPosition groupGoal = cellCentre(&world->grid, field->goalCell, position.z);
    Fixed toOwnGoal = distanceBetween(position, movement->goal);
    Fixed toGroupGoal = distanceBetween(position, groupGoal);
    Fixed ownOffset = distanceBetween(movement->goal, groupGoal);
    return toOwnGoal <= LEAVE_FIELD_DISTANCE || toGroupGoal <= ownOffset + LEAVE_FIELD_MARGIN;
}

/*
 * Moves a member of a group toward the neighbouring cell that the flow
 * field points to. Members wait while their field is computed, and a
 * member that the field does not cover asks for a route of its own.
 */
static void followFlowField(World* world, uint32_t index) {
    Movement* movement = &world->movements[index];
    const FlowField* field = &world->flowFields.fields[movement->flowField - 1];
    if (field->state != FLOW_FIELD_READY) {
        return;
    }
    WorldPosition position = world->positions[index];
    RouteContext context = routeContextOf(world);
    uint32_t next = 0;
    if (reachesGroup(world, field, movement, position) ||
        !flowFieldNext(field, &context, gridCellAt(&world->grid, position.x, position.y), &next)) {
        requestRoute(world, index, movement->goal);
        return;
    }
    approach(world, index, cellCentre(&world->grid, next, position.z));
    trackProgress(world, index);
}

void moveEntities(World* world) {
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || !(record->components & COMPONENT_MOVEMENT)) {
            continue;
        }
        const Movement* movement = &world->movements[index];
        if (movement->state == MOVEMENT_FOLLOWING) {
            followRoute(world, index);
        } else if (movement->state == MOVEMENT_FLOWING) {
            followFlowField(world, index);
        } else if (movement->state == MOVEMENT_WAITING && movement->waypointCount > 0) {
            walkLeg(world, index);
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
 * of their index, so the result never depends on chance. Flying entities
 * only keep apart from flying ones, and those on the ground from those on
 * the ground.
 */
static WorldPosition overlapPush(const World* world, uint32_t index, Fixed reach) {
    WorldPosition push = {0};
    WorldPosition position = world->positions[index];
    Fixed radius = world->definitions.entityTypes[world->entityTypes[index]].radius;
    bool flies = entityFlies(world, index);
    NeighbourWalk walk = beginNeighbourWalk(world, position, reach);
    uint32_t other = 0;
    while (nextNeighbour(world, &walk, &other)) {
        /* The neighbour lists hold only living entities, so the record is there. */
        if (other == index || !(entityAtIndex(world, other)->components & COMPONENT_MOVEMENT) ||
            world->grid.flying[movementClassOf(world, other)] != flies) {
            continue;
        }
        Fixed deltaX = position.x - world->positions[other].x;
        Fixed deltaY = position.y - world->positions[other].y;
        Fixed reachTogether =
            radius + world->definitions.entityTypes[world->entityTypes[other]].radius;
        /*
         * The length is the square root of the squares rounded down, so it
         * reaches the sum of the radii exactly when the squares reach its
         * square; most neighbours are told apart without the root.
         */
        uint64_t squares =
            (uint64_t)((int64_t)deltaX * deltaX) + (uint64_t)((int64_t)deltaY * deltaY);
        if (reachTogether <= 0 || squares >= (uint64_t)((int64_t)reachTogether * reachTogether)) {
            continue;
        }
        Fixed distance = fixedLength(deltaX, deltaY);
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
    /*
     * Every moving entity then stands on the ground where it has arrived,
     * or flies at its class's altitude above it.
     */
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record != NULL && (record->components & COMPONENT_MOVEMENT)) {
            WorldPosition* position = &world->positions[index];
            position->z = gridHeightAt(&world->grid, position->x, position->y);
            if (entityFlies(world, index)) {
                position->z +=
                    world->definitions.movementClasses[movementOf(world, index)->movementClass]
                        .altitude;
            }
        }
    }
}

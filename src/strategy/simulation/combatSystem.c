#include "strategy/simulation/systems.h"

/*
 * Combat works in two systems. The weapon system lets every armed entity
 * keep or pick a target, follow a target it was ordered to attack, and
 * fire when its weapon is ready. An entity with a turret aims the turret
 * and leaves its hull as it is. Shots without a projectile hit at once,
 * and those with one land later through projectileSystem.c; both only add
 * to the damage that waits for the damage system, so every shot of a tick lands,
 * whatever the order of the shooters. The damage system then lowers the
 * health and marks the entities that die, and the clean-up at the end of
 * the tick removes them. A defence that needs power holds its fire while
 * its owner is short of power, and takes up its targets again once the
 * power is back. A unit on an attack move searches for enemies while it
 * moves, stops to fight the first in range, and heads on to its goal once
 * none is left.
 */

enum {
    /* Idle entities look for a new target once in this many ticks. */
    TARGET_SEARCH_INTERVAL = 8,
};

/* A mobile hull or a turret fires only while it points at its target this closely. */
static const int32_t AIM_TOLERANCE = ANGLE_QUARTER_TURN / 4;

/* A followed target that has moved this far from the goal causes a new route. */
static const Fixed FOLLOW_DISTANCE = FIXED_ONE;

/*
 * A unit on an attack move that stands this close to its goal has arrived,
 * which is as close as a stalled unit counts as arrived.
 */
static const Fixed ATTACK_MOVE_ARRIVAL = 2 * FIXED_ONE;

static const EntityDefinition* typeOf(const World* world, uint32_t index) {
    return &world->definitions.entityTypes[world->entityTypes[index]];
}

static Fixed distanceBetween(WorldPosition from, WorldPosition to) {
    return fixedLength(to.x - from.x, to.y - from.y);
}

/* Tells whether the target's outline lies within the weapon's range. */
static bool isInRange(const World* world, uint32_t index, uint32_t target) {
    Fixed distance = distanceBetween(world->positions[index], world->positions[target]);
    return distance <= typeOf(world, index)->weapon.range + typeOf(world, target)->radius;
}

bool weaponReaches(const World* world, uint32_t shooter, uint32_t target) {
    const WeaponDefinition* weapon = &typeOf(world, shooter)->weapon;
    return entityFlies(world, target) ? weapon->hitsAir : !weapon->ignoresGround;
}

/*
 * An enemy is a target only while the shooter's side sees it, under the
 * fog of war, and only when the shooter's weapon reaches its layer.
 */
static bool isEnemyTarget(const World* world, uint32_t index, uint32_t other) {
    const EntityRecord* record = entityAtIndex(world, other);
    return record != NULL && !record->dying && (record->components & COMPONENT_HEALTH) &&
           world->owners[other] != world->owners[index] && weaponReaches(world, index, other) &&
           worldEntitySeen(world, world->owners[index], poolHandleAt(&world->entities, other));
}

/* Finds the closest enemy within range, preferring the lower index on a tie, or returns -1 when
 * there is none. */
static int32_t closestEnemyInRange(const World* world, uint32_t index) {
    const EntityDefinition* type = typeOf(world, index);
    Fixed largestRadius = 0;
    for (uint32_t number = 0; number < world->definitions.entityTypeCount; number++) {
        Fixed radius = world->definitions.entityTypes[number].radius;
        largestRadius = radius > largestRadius ? radius : largestRadius;
    }
    NeighbourWalk walk =
        beginNeighbourWalk(world, world->positions[index], type->weapon.range + largestRadius);
    int32_t closest = -1;
    Fixed closestDistance = FIXED_MAX;
    uint32_t other = 0;
    while (nextNeighbour(world, &walk, &other)) {
        if (!isEnemyTarget(world, index, other) || !isInRange(world, index, other)) {
            continue;
        }
        Fixed distance = distanceBetween(world->positions[index], world->positions[other]);
        if (distance < closestDistance ||
            (distance == closestDistance && (int32_t)other < closest)) {
            closest = (int32_t)other;
            closestDistance = distance;
        }
    }
    return closest;
}

static void dropTarget(Weapon* weapon) {
    weapon->target = HANDLE_NONE;
    weapon->ordered = false;
}

/* Returns the slot of the weapon's target after checking it, or -1 when there is none. */
static int32_t currentTarget(World* world, uint32_t index) {
    Weapon* weapon = &world->weapons[index];
    int32_t target = livingIndex(world, weapon->target);
    if (target >= 0 && !isEnemyTarget(world, index, (uint32_t)target)) {
        target = -1;
    }
    /* A target that was picked rather than ordered is given up once it leaves the range. */
    if (target >= 0 && !weapon->ordered && !isInRange(world, index, (uint32_t)target)) {
        target = -1;
    }
    if (target < 0) {
        dropTarget(weapon);
    }
    return target;
}

/* Picks the closest enemy in range for an entity that stands still or moves to attack. */
static int32_t pickTarget(World* world, uint32_t index, bool moving) {
    bool searching = !moving || world->orders[index].attackMove;
    if (!searching || (world->tick + index) % TARGET_SEARCH_INTERVAL != 0) {
        return -1;
    }
    int32_t target = closestEnemyInRange(world, index);
    if (target >= 0) {
        world->weapons[index].target = poolHandleAt(&world->entities, (uint32_t)target);
        world->weapons[index].ordered = false;
    }
    return target;
}

/* Sends an entity after the target it was ordered to attack. */
static void followTarget(World* world, uint32_t index, uint32_t target) {
    const Movement* movement = &world->movements[index];
    WorldPosition goal = world->positions[target];
    if (movement->state == MOVEMENT_IDLE ||
        distanceBetween(movement->goal, goal) > FOLLOW_DISTANCE) {
        requestRoute(world, index, goal);
    }
}

static void fireAt(World* world, uint32_t index, uint32_t target) {
    Weapon* weapon = &world->weapons[index];
    if (typeOf(world, index)->weapon.projectile.used) {
        launchProjectile(world, index, target);
    } else {
        world->pendingDamage[target] += typeOf(world, index)->weapon.damage;
    }
    weapon->cooldown = typeOf(world, index)->weapon.cooldownTicks;
    weapon->lastShotTick = world->tick;
    weapon->shotAt = world->positions[target];
    recordEvent(world, WORLD_EVENT_SHOT, index);
}

static Angle angleToTarget(const World* world, uint32_t index, uint32_t target) {
    WorldPosition from = world->positions[index];
    WorldPosition to = world->positions[target];
    return angleOfVector(to.x - from.x, to.y - from.y);
}

/* Turns an angle toward the wanted one and tells whether it then points there closely enough. */
static bool turnAndAim(Angle* facing, Angle wanted, Angle turnRate) {
    *facing = turnToward(*facing, wanted, turnRate);
    int32_t aimError = angleDifference(*facing, wanted);
    return aimError <= AIM_TOLERANCE && aimError >= -AIM_TOLERANCE;
}

/*
 * Turns a turret toward its target, or back over the hull when there is
 * none in range, and tells whether it aims at the target.
 */
static bool aimTurret(World* world, uint32_t index, int32_t target) {
    Angle wanted =
        target >= 0 ? angleToTarget(world, index, (uint32_t)target) : world->facings[index];
    bool aimed =
        turnAndAim(&world->turretFacings[index], wanted, typeOf(world, index)->turret.turnRate);
    return target >= 0 && aimed;
}

/*
 * Decides whether the weapon may fire at a target in range. A turret aims
 * on its own. Without one, a mobile entity turns its whole hull, and a
 * building fires in every direction.
 */
static bool aimWeapon(World* world, uint32_t index, uint32_t components, uint32_t target,
                      bool turretAimed) {
    if (components & COMPONENT_TURRET) {
        return turretAimed;
    }
    if ((components & COMPONENT_MOVEMENT) == 0) {
        return true;
    }
    Angle wanted = angleToTarget(world, index, target);
    return turnAndAim(&world->facings[index], wanted, typeOf(world, index)->movement.turnRate);
}

/*
 * Sends a unit on an attack move on toward its goal once it stands with no
 * enemy left to fight, and ends the attack move once it has arrived.
 */
static void resumeAttackMove(World* world, uint32_t index) {
    UnitOrder* order = &world->orders[index];
    if (!order->attackMove || world->movements[index].state != MOVEMENT_IDLE) {
        return;
    }
    if (distanceBetween(world->positions[index], order->attackGoal) <= ATTACK_MOVE_ARRIVAL) {
        order->attackMove = false;
        return;
    }
    requestRoute(world, index, order->attackGoal);
}

static void useWeapon(World* world, uint32_t index, uint32_t components) {
    Weapon* weapon = &world->weapons[index];
    if (weapon->cooldown > 0) {
        weapon->cooldown--;
    }
    bool mobile = (components & COMPONENT_MOVEMENT) != 0;
    bool moving = mobile && world->movements[index].state != MOVEMENT_IDLE;
    int32_t target = currentTarget(world, index);
    if (target < 0) {
        target = pickTarget(world, index, moving);
    }
    if (target >= 0 && !isInRange(world, index, (uint32_t)target)) {
        if (mobile) {
            followTarget(world, index, (uint32_t)target);
        } else {
            dropTarget(weapon);
        }
        target = -1;
    }
    /* A turret turns every tick, toward a target in range or back over the hull. */
    bool turretAimed = (components & COMPONENT_TURRET) && aimTurret(world, index, target);
    if (target < 0) {
        if (mobile && handleIsNone(weapon->target)) {
            resumeAttackMove(world, index);
        }
        return;
    }
    if (moving) {
        stopMoving(world, index);
    }
    bool aimed = aimWeapon(world, index, components, (uint32_t)target, turretAimed);
    if (aimed && weapon->cooldown == 0) {
        fireAt(world, index, (uint32_t)target);
    }
}

void fireWeapons(World* world) {
    rebuildNeighbours(world);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record != NULL && !record->dying && (record->components & COMPONENT_WEAPON) &&
            !isUnpowered(world, index)) {
            useWeapon(world, index, record->components);
        }
    }
}

void applyDamage(World* world) {
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || world->pendingDamage[index] == 0) {
            continue;
        }
        world->healths[index] -= world->pendingDamage[index];
        world->pendingDamage[index] = 0;
        if (world->healths[index] <= 0) {
            world->healths[index] = 0;
            record->dying = true;
        }
    }
}

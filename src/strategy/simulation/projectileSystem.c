#include "strategy/simulation/systems.h"

/*
 * Projectiles, as decision 47 settled. A weapon with a projectile fires
 * one at its target instead of hitting at once. Every tick each projectile
 * flies its speed toward its aim: the place its target stood when it was
 * fired, or, for a homing one, wherever its target stands now while it
 * lives. A projectile that reaches its aim lands there. Without a splash
 * it damages its target only if the target still stands within its own
 * radius of that place, so a shell can miss a unit that drove on; with a
 * splash it damages every entity whose outline lies within the radius,
 * fully in the middle and less toward the edge, and spares its owner's
 * entities unless its weapon allows friendly fire. The damage joins the
 * damage of the tick's instant shots, which the damage system applies.
 *
 * The flight is in fixed point and visits the projectiles in the order
 * they were fired, so every machine flies them alike. A ballistic arc flies
 * over everything between. A straight projectile is stopped on its way:
 * by ground that rises above its line of flight, such as a cliff or a
 * ridge, and by a building that is neither its own side's nor its target.
 * It lands where it was stopped, hits a building that stopped it, and
 * bursts there when it has a splash.
 */

/* A ballistic arc rises to this share of the length of its way. */
static const Fixed ARC_HEIGHT_SHARE = FIXED_ONE / 4;
/* A straight projectile flies this high over the ground. */
static const Fixed FLIGHT_HEIGHT = FIXED_ONE / 2;

static const WeaponDefinition* weaponOf(const World* world, const Projectile* projectile) {
    return &world->definitions.entityTypes[projectile->shooterType].weapon;
}

static Fixed distanceBetween(WorldPosition from, WorldPosition to) {
    return fixedLength(to.x - from.x, to.y - from.y);
}

void launchProjectile(World* world, uint32_t shooter, uint32_t target) {
    if (world->projectileCount == WORLD_MAX_PROJECTILES) {
        return;
    }
    WorldPosition origin = world->positions[shooter];
    origin.z += FLIGHT_HEIGHT;
    world->projectiles[world->projectileCount++] = (Projectile){
        .serial = world->nextProjectileSerial++,
        .position = origin,
        .origin = origin,
        .aim = world->positions[target],
        .target = poolHandleAt(&world->entities, target),
        .shooterType = world->entityTypes[shooter],
        .owner = world->owners[shooter],
    };
}

/* The height of a projectile, rising and falling along a ballistic arc, between its ends. */
static Fixed flightHeight(const Projectile* projectile, uint8_t arc, Fixed remaining) {
    Fixed whole = projectile->travelled + remaining;
    Fixed share = whole > 0 ? fixedDivide(projectile->travelled, whole) : FIXED_ONE;
    Fixed ground = projectile->origin.z +
                   fixedMultiply(projectile->aim.z + FLIGHT_HEIGHT - projectile->origin.z, share);
    if (arc != PROJECTILE_BALLISTIC) {
        return ground;
    }
    /* The arc 4 s (1 - s) is zero at both ends and one in the middle. */
    Fixed rise = fixedMultiply(4 * share, FIXED_ONE - share);
    return ground + fixedMultiply(fixedMultiply(whole, ARC_HEIGHT_SHARE), rise);
}

/*
 * A splash spares its owner's entities unless its weapon allows friendly
 * fire, and the layer that its weapon does not reach: a shell bursting on
 * the ground does not hurt what flies over it, nor a burst in the air what
 * stands below.
 */
static bool spares(const World* world, const Projectile* projectile, uint32_t index) {
    const WeaponDefinition* weapon = weaponOf(world, projectile);
    bool reached = entityFlies(world, index) ? weapon->hitsAir : !weapon->ignoresGround;
    return !reached ||
           (world->owners[index] == projectile->owner && !weapon->projectile.friendlyFire);
}

/* Damages everything whose outline lies within the splash, less toward its edge. */
static void splash(World* world, const Projectile* projectile, const WeaponDefinition* weapon) {
    Fixed radius = weapon->projectile.splashRadius;
    Fixed largest = 0;
    for (uint32_t type = 0; type < world->definitions.entityTypeCount; type++) {
        Fixed size = world->definitions.entityTypes[type].radius;
        largest = size > largest ? size : largest;
    }
    NeighbourWalk walk = beginNeighbourWalk(world, projectile->aim, radius + largest);
    uint32_t other = 0;
    while (nextNeighbour(world, &walk, &other)) {
        const EntityRecord* record = entityAtIndex(world, other);
        if (record == NULL || record->dying || !(record->components & COMPONENT_HEALTH) ||
            spares(world, projectile, other)) {
            continue;
        }
        const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[other]];
        Fixed apart = distanceBetween(projectile->aim, world->positions[other]) - type->radius;
        apart = apart < 0 ? 0 : apart;
        if (apart < radius) {
            world->pendingDamage[other] +=
                fixedMultiply(weapon->damage, fixedDivide(radius - apart, radius));
        }
    }
}

/* Lands a projectile at its aim and lets it do its damage. */
static void land(World* world, const Projectile* projectile) {
    const WeaponDefinition* weapon = weaponOf(world, projectile);
    recordImpact(world, projectile);
    if (weapon->projectile.splashRadius > 0) {
        splash(world, projectile, weapon);
        return;
    }
    int32_t target = livingIndex(world, projectile->target);
    if (target < 0) {
        return;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[target]];
    if (distanceBetween(projectile->aim, world->positions[target]) <= type->radius) {
        world->pendingDamage[target] += weapon->damage;
    }
}

/* A straight projectile's way is checked at least every half cell, so no cell is skipped. */
static const Fixed CHECK_STEP = FIXED_ONE / 2;

/* Returns the slot of the building that covers the cell, or -1 when none does. */
static int32_t buildingCovering(const World* world, uint32_t cell) {
    if (world->grid.buildingCover[cell] == 0) {
        return -1;
    }
    WorldPosition centre = cellCentre(&world->grid, cell, 0);
    int32_t x = (int32_t)(cell % world->grid.width);
    int32_t y = (int32_t)(cell / world->grid.width);
    NeighbourWalk walk = beginNeighbourWalk(world, centre, fixedFromInt(DEFINITIONS_MAX_FOOTPRINT));
    uint32_t other = 0;
    while (nextNeighbour(world, &walk, &other)) {
        const EntityRecord* record = entityAtIndex(world, other);
        if (record == NULL || !(record->components & COMPONENT_BUILDING)) {
            continue;
        }
        Footprint footprint = footprintOf(
            &world->definitions.entityTypes[world->entityTypes[other]], world->positions[other]);
        if (x >= footprint.x && x < footprint.x + footprint.width && y >= footprint.y &&
            y < footprint.y + footprint.height) {
            return (int32_t)other;
        }
    }
    return -1;
}

/*
 * Tells whether the place stops a straight projectile flying at the
 * height: the ground there rises above it, or a building covers it that
 * belongs neither to the projectile's side nor is its target. The building
 * that stops it, if any, is given back.
 */
static bool stopsProjectile(const World* world, const Projectile* projectile, WorldPosition place,
                            int32_t* building) {
    *building = -1;
    uint32_t cell = gridCellAt(&world->grid, place.x, place.y);
    if (cell == GRID_OUTSIDE) {
        return false;
    }
    if (world->hasHeights && gridHeightAt(&world->grid, place.x, place.y) > place.z) {
        return true;
    }
    int32_t covering = buildingCovering(world, cell);
    if (covering < 0 || world->owners[covering] == projectile->owner ||
        handleEquals(poolHandleAt(&world->entities, (uint32_t)covering), projectile->target)) {
        return false;
    }
    *building = covering;
    return true;
}

/*
 * Lands a straight projectile where something stopped it on its way from
 * the place it was to the place it would be. It returns false when its way
 * is clear.
 */
static bool landOnObstacle(World* world, Projectile* projectile, WorldPosition from,
                           WorldPosition to) {
    Fixed length = distanceBetween(from, to);
    int32_t steps = fixedFloor(fixedDivide(length, CHECK_STEP)) + 1;
    for (int32_t step = 1; step <= steps; step++) {
        Fixed share = fixedDivide(fixedFromInt(step), fixedFromInt(steps));
        WorldPosition place = {from.x + fixedMultiply(to.x - from.x, share),
                               from.y + fixedMultiply(to.y - from.y, share),
                               from.z + fixedMultiply(to.z - from.z, share)};
        int32_t building = -1;
        if (!stopsProjectile(world, projectile, place, &building)) {
            continue;
        }
        projectile->position = place;
        projectile->aim = place;
        const WeaponDefinition* weapon = weaponOf(world, projectile);
        recordImpact(world, projectile);
        if (weapon->projectile.splashRadius > 0) {
            splash(world, projectile, weapon);
        } else if (building >= 0 && !spares(world, projectile, (uint32_t)building)) {
            world->pendingDamage[building] += weapon->damage;
        }
        return true;
    }
    return false;
}

/* Flies a projectile one tick; it returns true when the projectile has landed. */
static bool fly(World* world, Projectile* projectile) {
    const WeaponDefinition* weapon = weaponOf(world, projectile);
    if (weapon->projectile.homing) {
        int32_t target = livingIndex(world, projectile->target);
        if (target >= 0) {
            projectile->aim = world->positions[target];
        }
    }
    Fixed remaining = distanceBetween(projectile->position, projectile->aim);
    Fixed speed = weapon->projectile.speed;
    bool straight = weapon->projectile.arc == PROJECTILE_STRAIGHT;
    if (remaining <= speed) {
        WorldPosition end = projectile->aim;
        end.z = flightHeight(projectile, weapon->projectile.arc, 0);
        if (straight && landOnObstacle(world, projectile, projectile->position, end)) {
            return true;
        }
        projectile->position = projectile->aim;
        land(world, projectile);
        return true;
    }
    WorldPosition from = projectile->position;
    Fixed share = fixedDivide(speed, remaining);
    projectile->position.x += fixedMultiply(projectile->aim.x - projectile->position.x, share);
    projectile->position.y += fixedMultiply(projectile->aim.y - projectile->position.y, share);
    projectile->travelled += speed;
    projectile->position.z = flightHeight(projectile, weapon->projectile.arc, remaining - speed);
    return straight && landOnObstacle(world, projectile, from, projectile->position);
}

void moveProjectiles(World* world) {
    uint32_t kept = 0;
    for (uint32_t number = 0; number < world->projectileCount; number++) {
        Projectile projectile = world->projectiles[number];
        if (!fly(world, &projectile)) {
            world->projectiles[kept++] = projectile;
        }
    }
    world->projectileCount = kept;
}

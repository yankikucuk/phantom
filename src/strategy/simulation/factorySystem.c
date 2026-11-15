#include "strategy/simulation/systems.h"

/*
 * The factory system runs production and repairs. It first counts what
 * every player's buildings make and use of power and which building types
 * every player has. Then each factory advances the order at the head of
 * its queue, paying the share of the cost that belongs to the progress of
 * the tick, as classic games do: an order stops while its owner cannot pay
 * the next step, and while a prerequisite is missing. The progress of a
 * player whose buildings use more power than they make advances at the
 * shortage speed of the rules. A finished unit leaves for a free cell
 * beside its factory, and a finished building waits for the place command.
 * Repairs work in the same way, paying for the health they restore.
 */

/* A stock never grows beyond this many units of one resource. */
static const uint32_t LARGEST_STOCK = 2000000000;

/* Units leave a factory through this many rings of cells around its footprint. */
static const int32_t EXIT_RINGS = 2;

static const EntityDefinition* typeOf(const World* world, uint32_t index) {
    return &world->definitions.entityTypes[world->entityTypes[index]];
}

/*
 * Returns the power that a standing building makes, or the negative power
 * it uses. A maker whose power follows its health makes the share of its
 * power that its health is of its maximum, rounded down in 64-bit integers,
 * so the result is the same on every machine and never exceeds the full
 * power; a type without a maximum health makes all of it.
 */
static int32_t powerOf(const World* world, uint32_t index) {
    const EntityDefinition* type = typeOf(world, index);
    int32_t power = type->building.power;
    Fixed maximum = type->health.maximum;
    if (power <= 0 || !type->building.powerFollowsHealth || maximum <= 0) {
        return power;
    }
    Fixed health = world->healths[index];
    if (health <= 0) {
        return 0;
    }
    if (health >= maximum) {
        return power;
    }
    return (int32_t)((int64_t)power * health / maximum);
}

void summarizePlayers(World* world) {
    for (uint32_t player = 0; player < world->playerCount; player++) {
        PlayerEconomy* economy = &world->players[player];
        economy->powerMade = 0;
        economy->powerUsed = 0;
        economy->buildings = 0;
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || record->dying || !(record->components & COMPONENT_BUILDING)) {
            continue;
        }
        PlayerEconomy* economy = &world->players[world->owners[index]];
        int32_t power = powerOf(world, index);
        if (power > 0) {
            economy->powerMade += power;
        } else {
            economy->powerUsed -= power;
        }
        economy->buildings |= (EntityTypeSet)1 << world->entityTypes[index];
    }
}

bool payTowards(World* world, uint8_t player, const uint32_t* cost, uint32_t* paid, uint64_t done,
                uint64_t total) {
    uint32_t* stock = world->players[player].stock;
    uint32_t due[DEFINITIONS_MAX_RESOURCES] = {0};
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        uint32_t target = (uint32_t)((uint64_t)cost[resource] * done / total);
        due[resource] = target > paid[resource] ? target - paid[resource] : 0;
        if (due[resource] > stock[resource]) {
            return false;
        }
    }
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        stock[resource] -= due[resource];
        paid[resource] += due[resource];
    }
    return true;
}

void creditPlayer(World* world, uint8_t player, const uint32_t* amounts) {
    uint32_t* stock = world->players[player].stock;
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        uint32_t room = LARGEST_STOCK - stock[resource];
        stock[resource] += amounts[resource] < room ? amounts[resource] : room;
    }
}

bool cellIsFreeOfUnits(const World* world, uint32_t cell, Fixed radius, bool flying) {
    WorldPosition centre = cellCentre(&world->grid, cell, 0);
    Fixed reach = radius + FIXED_ONE;
    NeighbourWalk walk = beginNeighbourWalk(world, centre, reach);
    uint32_t other = 0;
    while (nextNeighbour(world, &walk, &other)) {
        const EntityRecord* record = entityAtIndex(world, other);
        if (record == NULL || !(record->components & COMPONENT_MOVEMENT) ||
            entityFlies(world, other) != flying) {
            continue;
        }
        Fixed apart = radius + typeOf(world, other)->radius;
        WorldPosition position = world->positions[other];
        if (fixedLength(position.x - centre.x, position.y - centre.y) < apart) {
            return false;
        }
    }
    return true;
}

/* Tells whether units of the type fly. */
static bool typeFlies(const World* world, const EntityDefinition* unit) {
    return (unit->components & COMPONENT_MOVEMENT) &&
           world->definitions.movementClasses[unit->movement.movementClass].flying;
}

static int64_t squaredDistance(WorldPosition from, WorldPosition to) {
    int64_t deltaX = (int64_t)to.x - from.x;
    int64_t deltaY = (int64_t)to.y - from.y;
    return deltaX * deltaX + deltaY * deltaY;
}

/*
 * Finds the free cell around the footprint, within the exit rings, that
 * the unit's movement class can enter and that lies nearest to the target.
 * The rings are walked row by row, so ties go to the southern and western
 * cells first.
 */
static uint32_t exitCell(const World* world, Footprint footprint, const EntityDefinition* unit,
                         WorldPosition target) {
    uint32_t best = GRID_OUTSIDE;
    int64_t bestDistance = INT64_MAX;
    for (int32_t y = footprint.y - EXIT_RINGS; y < footprint.y + footprint.height + EXIT_RINGS;
         y++) {
        for (int32_t x = footprint.x - EXIT_RINGS; x < footprint.x + footprint.width + EXIT_RINGS;
             x++) {
            uint32_t cell = gridCell(&world->grid, x, y);
            if (cell == GRID_OUTSIDE ||
                gridMoveCost(&world->grid, unit->movement.movementClass, cell) == 0 ||
                !cellIsFreeOfUnits(world, cell, unit->radius, typeFlies(world, unit))) {
                continue;
            }
            int64_t distance = squaredDistance(target, cellCentre(&world->grid, cell, 0));
            if (distance < bestDistance) {
                best = cell;
                bestDistance = distance;
            }
        }
    }
    return best;
}

int32_t spawnBeside(World* world, uint32_t building, uint16_t unitType, WorldPosition target) {
    const EntityDefinition* unit = &world->definitions.entityTypes[unitType];
    WorldPosition position = world->positions[building];
    uint32_t cell = exitCell(world, footprintOf(typeOf(world, building), position), unit, target);
    if (cell == GRID_OUTSIDE) {
        return -1;
    }
    WorldPosition place = cellCentre(&world->grid, cell, 0);
    Angle facing = angleOfVector(place.x - position.x, place.y - position.y);
    Handle spawned = worldSpawn(world, unitType, world->owners[building], place, facing);
    return handleIsNone(spawned) ? -1 : (int32_t)handleIndex(spawned);
}

/* Tells whether a unit of the type could appear in the cell (x, y). */
static bool canSpawnAt(const World* world, const EntityDefinition* unit, int32_t x, int32_t y) {
    uint32_t cell = gridCell(&world->grid, x, y);
    return cell != GRID_OUTSIDE &&
           gridMoveCost(&world->grid, unit->movement.movementClass, cell) != 0 &&
           cellIsFreeOfUnits(world, cell, unit->radius, typeFlies(world, unit));
}

/* Finds the first cell of the ring around (x, y) where the unit could appear, or GRID_OUTSIDE. */
static uint32_t freeCellOfRing(const World* world, const EntityDefinition* unit, int32_t x,
                               int32_t y, int32_t ring) {
    for (int32_t row = y - ring; row <= y + ring; row++) {
        for (int32_t column = x - ring; column <= x + ring; column++) {
            bool onRing =
                row == y - ring || row == y + ring || column == x - ring || column == x + ring;
            if (onRing && canSpawnAt(world, unit, column, row)) {
                return gridCell(&world->grid, column, row);
            }
        }
    }
    return GRID_OUTSIDE;
}

Handle worldSpawnNear(World* world, uint16_t entityType, uint8_t owner, int32_t x, int32_t y,
                      Angle facing) {
    if (entityType >= world->definitions.entityTypeCount) {
        return HANDLE_NONE;
    }
    const EntityDefinition* unit = &world->definitions.entityTypes[entityType];
    if (!(unit->components & COMPONENT_MOVEMENT)) {
        return HANDLE_NONE;
    }
    /* Units spawned since the last tick must count as well, so the neighbours are fresh. */
    rebuildNeighbours(world);
    for (int32_t ring = 0; ring <= WORLD_SPAWN_RINGS; ring++) {
        uint32_t cell = freeCellOfRing(world, unit, x, y, ring);
        if (cell != GRID_OUTSIDE) {
            return worldSpawn(world, entityType, owner, cellCentre(&world->grid, cell, 0), facing);
        }
    }
    return HANDLE_NONE;
}

void factoryRemoveOrder(Factory* factory, uint32_t position) {
    for (uint32_t number = position + 1; number < factory->queueCount; number++) {
        factory->queue[number - 1] = factory->queue[number];
    }
    factory->queueCount--;
    factory->queue[factory->queueCount] = 0;
    if (position == 0) {
        factory->progress = 0;
        factory->ready = false;
        for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
            factory->paid[resource] = 0;
        }
    }
}

/*
 * Lets a finished unit leave its factory, toward the rally point when the
 * factory has one and otherwise out of the southern side. It stays ready
 * while no cell beside the factory is free.
 */
static void releaseUnit(World* world, uint32_t index) {
    Factory* factory = &world->factories[index];
    WorldPosition target = world->positions[index];
    target.y -= FIXED_ONE * DEFINITIONS_MAX_FOOTPRINT;
    if (factory->hasRally) {
        target = factory->rally;
    }
    int32_t unit = spawnBeside(world, index, factory->queue[0], target);
    if (unit < 0) {
        return;
    }
    if (factory->hasRally) {
        requestRoute(world, (uint32_t)unit, factory->rally);
    }
    factoryRemoveOrder(factory, 0);
    recordEvent(world, WORLD_EVENT_UNIT_PRODUCED, (uint32_t)unit);
}

/* Returns the steps that production advances per tick for the player, given its power. */
static uint32_t productionSpeed(const World* world, uint8_t player) {
    const PlayerEconomy* economy = &world->players[player];
    if (economy->powerUsed <= economy->powerMade) {
        return WORLD_PROGRESS_PER_TICK;
    }
    uint64_t share = (uint64_t)world->definitions.rules.shortageSpeed;
    return (uint32_t)((share * WORLD_PROGRESS_PER_TICK) >> FIXED_FRACTION_BITS);
}

static bool hasPrerequisites(const World* world, uint8_t player, const EntityDefinition* type) {
    EntityTypeSet needed = type->build.prerequisites;
    return (world->players[player].buildings & needed) == needed;
}

static void advanceFactory(World* world, uint32_t index) {
    Factory* factory = &world->factories[index];
    if (factory->queueCount == 0) {
        return;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[factory->queue[0]];
    bool isBuilding = (type->components & COMPONENT_BUILDING) != 0;
    if (factory->ready) {
        if (!isBuilding) {
            releaseUnit(world, index);
        }
        return;
    }
    uint8_t owner = world->owners[index];
    if (!hasPrerequisites(world, owner, type)) {
        return;
    }
    uint32_t total = type->build.ticks * WORLD_PROGRESS_PER_TICK;
    uint32_t next = factory->progress + productionSpeed(world, owner);
    next = next < total ? next : total;
    if (!payTowards(world, owner, type->build.cost, factory->paid, next, total)) {
        return;
    }
    factory->progress = next;
    if (next == total) {
        factory->ready = true;
        if (isBuilding) {
            recordEvent(world, WORLD_EVENT_BUILDING_READY, index);
        } else {
            releaseUnit(world, index);
        }
    }
}

/* Ends a repair, which happens when the building is whole again. */
static void endRepair(Repair* repair) {
    *repair = (Repair){0};
}

/*
 * Restores one step of health and pays for it. A full repair from nothing
 * costs the repair share of the building's cost, and each step pays the
 * part of that which belongs to the health it restores. Once the healed
 * health adds up to the maximum, the count starts over, so it never grows
 * without end on a building that keeps being hit.
 */
static void advanceRepair(World* world, uint32_t index) {
    Repair* repair = &world->repairs[index];
    const EntityDefinition* type = typeOf(world, index);
    Fixed maximum = type->health.maximum;
    Fixed missing = maximum - world->healths[index];
    if (missing <= 0) {
        endRepair(repair);
        return;
    }
    Fixed step = fixedMultiply(maximum, world->definitions.rules.repairPerTick);
    step = step < 1 ? 1 : step;
    step = step < missing ? step : missing;
    uint32_t fullCost[DEFINITIONS_MAX_RESOURCES] = {0};
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        uint64_t share = (uint64_t)world->definitions.rules.repairShare;
        fullCost[resource] =
            (uint32_t)(((uint64_t)type->build.cost[resource] * share) >> FIXED_FRACTION_BITS);
    }
    Fixed healed = repair->healed + step;
    if (!payTowards(world, world->owners[index], fullCost, repair->paid, (uint64_t)healed,
                    (uint64_t)maximum)) {
        return;
    }
    world->healths[index] += step;
    repair->healed = healed;
    if (repair->healed >= maximum) {
        repair->healed -= maximum;
        for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
            repair->paid[resource] -= fullCost[resource];
        }
    }
    if (world->healths[index] >= maximum) {
        endRepair(repair);
    }
}

void runFactories(World* world) {
    summarizePlayers(world);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || record->dying) {
            continue;
        }
        if (record->components & COMPONENT_FACTORY) {
            advanceFactory(world, index);
        }
        if (world->repairs[index].active) {
            advanceRepair(world, index);
        }
    }
}

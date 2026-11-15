#include "strategy/simulation/world.h"

#include "strategy/simulation/systems.h"

#include <string.h>

/*
 * The simulation section of a saved game, as fileFormats.md describes it.
 * It holds everything that a later tick reads, so a world restored from it
 * continues exactly like the world that was saved. All numbers are
 * little-endian, and positions are three Q16.16 numbers (i32 each).
 *
 *   shape       map width and height (u32 each), players (u32), entity
 *               capacity (u32), movement classes (u32), entity types (u32)
 *   clock       tick (u32), random state (u64) and increment (u64)
 *   economy     every player's stock, power and buildings, then the
 *               resource fields with their cells, types and amounts
 *   entities    the pool of entity slots, then the number of live entities
 *               (u32) and, in the order of their slots, each one's slot and
 *               record, its hot data and its components
 *   neighbours  the first entity of every square of the neighbour grid and
 *               the next entity of every slot (i32 each, -1 for none)
 *   grid        the number of buildings that cover each cell (u8 each)
 *   routes      the queued route requests, the request being planned, the
 *               planner, the flow fields, the marks of the cluster map and
 *               the finder for searches inside one cluster
 *   later       the projectiles in flight from the second version, the fog
 *               of war from the third and the sight rules from the fourth
 *   components  from the fifth version, the stride of the states of the
 *               game's own components (u32) and, when it is not zero, every
 *               live entity's block of states, in the order of the slots
 *   orders      from the sixth version, every live entity's standing order
 *               in the order of the slots: attack move (u8), its goal and
 *               the formation's speed limit (i32)
 *
 * The cluster map's graphs are not written. They follow from the grid, so a
 * restore rebuilds them, which saves tens of megabytes on the largest maps.
 * Neither are the events of the last tick, which the mission has already
 * handled, nor the arrays that a tick fills before it reads them: the
 * pending damage and the pushes of the avoidance.
 */

enum {
    /* A handle's slot and generation are written as its 32-bit value. */
    HANDLE_BYTES = 4,
};

static void writePosition(ByteWriter* writer, WorldPosition position) {
    byteWriteNumber(writer, (uint32_t)position.x, 4);
    byteWriteNumber(writer, (uint32_t)position.y, 4);
    byteWriteNumber(writer, (uint32_t)position.z, 4);
}

static WorldPosition readPosition(ByteReader* reader) {
    WorldPosition position;
    position.x = (Fixed)byteReadNumber(reader, 4);
    position.y = (Fixed)byteReadNumber(reader, 4);
    position.z = (Fixed)byteReadNumber(reader, 4);
    return position;
}

static void writeAmounts(ByteWriter* writer, const uint32_t* amounts) {
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        byteWriteNumber(writer, amounts[resource], 4);
    }
}

static void readAmounts(ByteReader* reader, uint32_t* amounts) {
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        amounts[resource] = (uint32_t)byteReadNumber(reader, 4);
    }
}

static Handle readHandle(ByteReader* reader) {
    return (Handle){(uint32_t)byteReadNumber(reader, HANDLE_BYTES)};
}

static uint32_t cellCountOf(const World* world) {
    return world->grid.width * world->grid.height;
}

/*
 * Commands and the movement keep every position that a tick turns into a
 * cell on the map, and a route search from a cell outside would read
 * outside its memory, so a restored position must lie on the map too.
 */
static bool isOnMap(const World* world, WorldPosition position) {
    return position.x >= 0 && position.y >= 0 &&
           position.x < fixedFromInt((int32_t)world->grid.width) &&
           position.y < fixedFromInt((int32_t)world->grid.height);
}

static void writeShape(const World* world, ByteWriter* writer) {
    byteWriteNumber(writer, world->grid.width, 4);
    byteWriteNumber(writer, world->grid.height, 4);
    byteWriteNumber(writer, world->playerCount, 4);
    byteWriteNumber(writer, WORLD_MAX_ENTITIES, 4);
    byteWriteNumber(writer, world->definitions.movementClassCount, 4);
    byteWriteNumber(writer, world->definitions.entityTypeCount, 4);
}

/* A saved world fits only a world created for the same map, players and definitions. */
static bool shapeMatches(const World* world, ByteReader* reader) {
    bool matches = byteReadNumber(reader, 4) == world->grid.width;
    matches &= byteReadNumber(reader, 4) == world->grid.height;
    matches &= byteReadNumber(reader, 4) == world->playerCount;
    matches &= byteReadNumber(reader, 4) == WORLD_MAX_ENTITIES;
    matches &= byteReadNumber(reader, 4) == world->definitions.movementClassCount;
    matches &= byteReadNumber(reader, 4) == world->definitions.entityTypeCount;
    return matches && !reader->broken;
}

static void writeMovement(ByteWriter* writer, const Movement* movement) {
    writePosition(writer, movement->goal);
    writePosition(writer, movement->routeEnd);
    byteWriteNumber(writer, movement->waypointCount, 1);
    for (uint32_t index = 0; index < movement->waypointCount; index++) {
        byteWriteNumber(writer, movement->waypoints[index], 4);
    }
    byteWriteNumber(writer, movement->nextWaypoint, 1);
    byteWriteNumber(writer, movement->state, 1);
    byteWriteNumber(writer, movement->routeComplete, 1);
    byteWriteNumber(writer, movement->routeRequested, 1);
    byteWriteNumber(writer, movement->flowField, 1);
    byteWriteNumber(writer, movement->stalledTicks, 2);
    byteWriteNumber(writer, (uint32_t)movement->closestDistance, 4);
}

static bool readMovement(ByteReader* reader, Movement* movement, uint32_t cellCount) {
    *movement = (Movement){0};
    movement->goal = readPosition(reader);
    movement->routeEnd = readPosition(reader);
    movement->waypointCount = (uint8_t)byteReadNumber(reader, 1);
    if (movement->waypointCount > WORLD_MAX_WAYPOINTS) {
        return false;
    }
    for (uint32_t index = 0; index < movement->waypointCount; index++) {
        movement->waypoints[index] = (uint32_t)byteReadNumber(reader, 4);
        if (movement->waypoints[index] >= cellCount) {
            return false;
        }
    }
    movement->nextWaypoint = (uint8_t)byteReadNumber(reader, 1);
    movement->state = (uint8_t)byteReadNumber(reader, 1);
    movement->routeComplete = byteReadNumber(reader, 1) != 0;
    movement->routeRequested = byteReadNumber(reader, 1) != 0;
    movement->flowField = (uint8_t)byteReadNumber(reader, 1);
    movement->stalledTicks = (uint16_t)byteReadNumber(reader, 2);
    movement->closestDistance = (Fixed)byteReadNumber(reader, 4);
    return movement->nextWaypoint <= movement->waypointCount &&
           movement->state <= MOVEMENT_FLOWING && movement->flowField <= FLOW_FIELD_COUNT;
}

static void writeWeapon(ByteWriter* writer, const Weapon* weapon) {
    byteWriteNumber(writer, weapon->target.value, HANDLE_BYTES);
    byteWriteNumber(writer, weapon->ordered, 1);
    byteWriteNumber(writer, weapon->cooldown, 4);
    byteWriteNumber(writer, weapon->lastShotTick, 4);
    writePosition(writer, weapon->shotAt);
}

static void readWeapon(ByteReader* reader, Weapon* weapon) {
    weapon->target = readHandle(reader);
    weapon->ordered = byteReadNumber(reader, 1) != 0;
    weapon->cooldown = (uint32_t)byteReadNumber(reader, 4);
    weapon->lastShotTick = (uint32_t)byteReadNumber(reader, 4);
    weapon->shotAt = readPosition(reader);
}

static void writeHarvester(ByteWriter* writer, const Harvester* harvester) {
    byteWriteNumber(writer, harvester->state, 1);
    byteWriteNumber(writer, harvester->cargo, 2);
    byteWriteNumber(writer, (uint32_t)harvester->progress, 4);
    byteWriteNumber(writer, (uint32_t)harvester->field, 4);
    writePosition(writer, harvester->searchPoint);
    byteWriteNumber(writer, harvester->refinery.value, HANDLE_BYTES);
    byteWriteNumber(writer, harvester->waitTicks, 2);
}

static bool readHarvester(ByteReader* reader, Harvester* harvester, uint32_t fieldCount) {
    harvester->state = (uint8_t)byteReadNumber(reader, 1);
    harvester->cargo = (uint16_t)byteReadNumber(reader, 2);
    harvester->progress = (Fixed)byteReadNumber(reader, 4);
    harvester->field = (int32_t)byteReadNumber(reader, 4);
    harvester->searchPoint = readPosition(reader);
    harvester->refinery = readHandle(reader);
    harvester->waitTicks = (uint16_t)byteReadNumber(reader, 2);
    return harvester->state <= HARVESTER_UNLOADING && harvester->field >= -1 &&
           harvester->field < (int32_t)fieldCount;
}

static void writeFactory(ByteWriter* writer, const Factory* factory) {
    byteWriteNumber(writer, factory->queueCount, 1);
    for (uint32_t number = 0; number < factory->queueCount; number++) {
        byteWriteNumber(writer, factory->queue[number], 2);
    }
    byteWriteNumber(writer, factory->progress, 4);
    writeAmounts(writer, factory->paid);
    byteWriteNumber(writer, factory->ready, 1);
    byteWriteNumber(writer, factory->hasRally, 1);
    writePosition(writer, factory->rally);
    byteWriteNumber(writer, factory->primary, 1);
}

static bool readFactory(ByteReader* reader, Factory* factory, uint32_t typeCount) {
    *factory = (Factory){0};
    factory->queueCount = (uint8_t)byteReadNumber(reader, 1);
    if (factory->queueCount > DEFINITIONS_MAX_QUEUE) {
        return false;
    }
    for (uint32_t number = 0; number < factory->queueCount; number++) {
        factory->queue[number] = (uint16_t)byteReadNumber(reader, 2);
        if (factory->queue[number] >= typeCount) {
            return false;
        }
    }
    factory->progress = (uint32_t)byteReadNumber(reader, 4);
    readAmounts(reader, factory->paid);
    factory->ready = byteReadNumber(reader, 1) != 0;
    factory->hasRally = byteReadNumber(reader, 1) != 0;
    factory->rally = readPosition(reader);
    factory->primary = byteReadNumber(reader, 1) != 0;
    return true;
}

static void writeRepair(ByteWriter* writer, const Repair* repair) {
    byteWriteNumber(writer, repair->active, 1);
    byteWriteNumber(writer, (uint32_t)repair->healed, 4);
    writeAmounts(writer, repair->paid);
}

static void readRepair(ByteReader* reader, Repair* repair) {
    repair->active = byteReadNumber(reader, 1) != 0;
    repair->healed = (Fixed)byteReadNumber(reader, 4);
    readAmounts(reader, repair->paid);
}

static void writeEntity(const World* world, uint32_t index, ByteWriter* writer) {
    const EntityRecord* record = entityAtIndex(world, index);
    byteWriteNumber(writer, index, 4);
    byteWriteNumber(writer, record->components, 4);
    byteWriteNumber(writer, record->dying, 1);
    byteWriteNumber(writer, record->sold, 1);
    writePosition(writer, world->positions[index]);
    byteWriteNumber(writer, world->facings[index], 2);
    byteWriteNumber(writer, world->turretFacings[index], 2);
    byteWriteNumber(writer, world->owners[index], 1);
    byteWriteNumber(writer, world->entityTypes[index], 2);
    byteWriteNumber(writer, (uint32_t)world->healths[index], 4);
    writeMovement(writer, &world->movements[index]);
    writeWeapon(writer, &world->weapons[index]);
    writeHarvester(writer, &world->harvesters[index]);
    writeFactory(writer, &world->factories[index]);
    writeRepair(writer, &world->repairs[index]);
}

/*
 * Reads one entity into its slot. The slot must be live in the restored
 * pool, and the entity's type, owner and components must fit the world,
 * because the systems index tables with them.
 */
static bool readEntity(World* world, ByteReader* reader, uint32_t index) {
    EntityRecord* record = entityAtIndex(world, index);
    if (record == NULL) {
        return false;
    }
    record->components = (uint32_t)byteReadNumber(reader, 4);
    record->dying = byteReadNumber(reader, 1) != 0;
    record->sold = byteReadNumber(reader, 1) != 0;
    world->positions[index] = readPosition(reader);
    world->facings[index] = (Angle)byteReadNumber(reader, 2);
    world->turretFacings[index] = (Angle)byteReadNumber(reader, 2);
    world->owners[index] = (uint8_t)byteReadNumber(reader, 1);
    world->entityTypes[index] = (uint16_t)byteReadNumber(reader, 2);
    world->healths[index] = (Fixed)byteReadNumber(reader, 4);
    uint16_t type = world->entityTypes[index];
    if (reader->broken || type >= world->definitions.entityTypeCount ||
        world->owners[index] >= world->playerCount ||
        record->components != world->definitions.entityTypes[type].components) {
        return false;
    }
    bool valid = readMovement(reader, &world->movements[index], cellCountOf(world));
    readWeapon(reader, &world->weapons[index]);
    valid &= readHarvester(reader, &world->harvesters[index], world->resources.count);
    valid &= readFactory(reader, &world->factories[index], world->definitions.entityTypeCount);
    readRepair(reader, &world->repairs[index]);
    const Factory* factory = &world->factories[index];
    valid &= isOnMap(world, world->positions[index]) &&
             isOnMap(world, world->movements[index].goal) &&
             isOnMap(world, world->movements[index].routeEnd) &&
             isOnMap(world, world->harvesters[index].searchPoint) &&
             (!factory->hasRally || isOnMap(world, factory->rally));
    return valid && !reader->broken;
}

static void writeEntities(const World* world, ByteWriter* writer) {
    poolSave(&world->entities, writer);
    uint32_t liveCount = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        liveCount += entityAtIndex(world, index) != NULL;
    }
    byteWriteNumber(writer, liveCount, 4);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) != NULL) {
            writeEntity(world, index, writer);
        }
    }
}

/* The live entities come in the order of their slots, and every live slot appears once. */
static bool readEntities(World* world, ByteReader* reader) {
    if (!poolRestore(&world->entities, reader)) {
        return false;
    }
    uint32_t liveSlots = WORLD_MAX_ENTITIES - world->entities.freeCount;
    uint64_t liveCount = byteReadNumber(reader, 4);
    if (reader->broken || liveCount != liveSlots) {
        return false;
    }
    int64_t previous = -1;
    for (uint32_t number = 0; number < liveCount; number++) {
        uint64_t index = byteReadNumber(reader, 4);
        if (reader->broken || (int64_t)index <= previous || index >= WORLD_MAX_ENTITIES ||
            !readEntity(world, reader, (uint32_t)index)) {
            return false;
        }
        previous = (int64_t)index;
    }
    return true;
}

static void writeNeighbours(const World* world, ByteWriter* writer) {
    const NeighbourGrid* neighbours = &world->neighbours;
    uint32_t squareCount = neighbours->width * neighbours->height;
    for (uint32_t square = 0; square < squareCount; square++) {
        byteWriteNumber(writer, (uint32_t)neighbours->first[square], 4);
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        byteWriteNumber(writer, (uint32_t)neighbours->next[index], 4);
    }
}

/*
 * The lists of the neighbour grid are disjoint, so walking all of them
 * visits at most one entry per slot. A walk that takes more steps has met
 * a list that loops or two lists that share entries, which a tick would
 * follow forever, so such a grid is refused. The next entries of slots
 * outside every list are stale but must still name a slot or none.
 */
static bool readNeighbours(World* world, ByteReader* reader) {
    NeighbourGrid* neighbours = &world->neighbours;
    uint32_t squareCount = neighbours->width * neighbours->height;
    bool valid = true;
    for (uint32_t square = 0; square < squareCount; square++) {
        int32_t first = (int32_t)byteReadNumber(reader, 4);
        valid &= first >= -1 && first < WORLD_MAX_ENTITIES;
        neighbours->first[square] = first;
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        int32_t next = (int32_t)byteReadNumber(reader, 4);
        valid &= next >= -1 && next < WORLD_MAX_ENTITIES;
        neighbours->next[index] = next;
    }
    uint32_t steps = 0;
    for (uint32_t square = 0; valid && square < squareCount; square++) {
        for (int32_t entry = neighbours->first[square]; entry >= 0 && valid;
             entry = neighbours->next[entry]) {
            valid = ++steps <= WORLD_MAX_ENTITIES;
        }
    }
    return valid && !reader->broken;
}

static void writeRoutes(const World* world, ByteWriter* writer) {
    byteWriteNumber(writer, world->routeRequestCount, 4);
    for (uint32_t offset = 0; offset < world->routeRequestCount; offset++) {
        uint32_t slot = (world->routeRequestFirst + offset) % WORLD_MAX_ENTITIES;
        byteWriteNumber(writer, world->routeRequests[slot].value, HANDLE_BYTES);
    }
    byteWriteNumber(writer, world->routeSearchEntity.value, HANDLE_BYTES);
    writePosition(writer, world->routeSearchGoal);
    RouteContext context = {&world->grid, &world->clusters, NULL};
    routePlannerSave(&world->planner, &world->clusters, writer);
    flowFieldsSave(&world->flowFields, &context, writer);
    clusterMapSaveMarks(&world->clusters, writer);
    routeFinderSave(&world->routeFinder, writer);
}

/*
 * The queued requests are read into the start of the ring. The cluster map
 * is rebuilt before the searches are restored, because the rebuild uses
 * the finder for searches inside one cluster, whose saved state must win.
 */
static bool readRoutes(World* world, ByteReader* reader) {
    uint64_t requestCount = byteReadNumber(reader, 4);
    if (reader->broken || requestCount > WORLD_MAX_ENTITIES) {
        return false;
    }
    world->routeRequestFirst = 0;
    world->routeRequestCount = (uint32_t)requestCount;
    for (uint32_t slot = 0; slot < world->routeRequestCount; slot++) {
        world->routeRequests[slot] = readHandle(reader);
    }
    world->routeSearchEntity = readHandle(reader);
    world->routeSearchGoal = readPosition(reader);
    if (!isOnMap(world, world->routeSearchGoal)) {
        return false;
    }
    clusterMapRebuild(&world->clusters, &world->grid, &world->routeFinder);
    RouteContext context = routeContextOf(world);
    return !reader->broken && routePlannerRestore(&world->planner, &context, reader) &&
           flowFieldsRestore(&world->flowFields, &context, reader) &&
           clusterMapRestoreMarks(&world->clusters, reader) &&
           routeFinderRestore(&world->routeFinder, &world->grid, reader, NULL, 0, 0);
}

static void writeEconomy(const World* world, ByteWriter* writer) {
    for (uint32_t player = 0; player < world->playerCount; player++) {
        const PlayerEconomy* economy = &world->players[player];
        writeAmounts(writer, economy->stock);
        byteWriteNumber(writer, (uint32_t)economy->powerMade, 4);
        byteWriteNumber(writer, (uint32_t)economy->powerUsed, 4);
        byteWriteNumber(writer, economy->buildings, 8);
    }
    const ResourceFields* fields = &world->resources;
    byteWriteNumber(writer, fields->count, 4);
    for (uint32_t slot = 0; slot < fields->count; slot++) {
        byteWriteNumber(writer, fields->cells[slot], 4);
        byteWriteNumber(writer, fields->types[slot], 1);
        byteWriteNumber(writer, fields->amounts[slot], 2);
    }
}

/* The fields keep the order of their cells, which the harvesters' field numbers depend on. */
static bool readEconomy(World* world, ByteReader* reader) {
    for (uint32_t player = 0; player < world->playerCount; player++) {
        PlayerEconomy* economy = &world->players[player];
        readAmounts(reader, economy->stock);
        economy->powerMade = (int32_t)byteReadNumber(reader, 4);
        economy->powerUsed = (int32_t)byteReadNumber(reader, 4);
        economy->buildings = byteReadNumber(reader, 8);
    }
    ResourceFields* fields = &world->resources;
    uint64_t count = byteReadNumber(reader, 4);
    if (reader->broken || count > fields->room) {
        return false;
    }
    fields->count = (uint32_t)count;
    for (uint32_t slot = 0; slot < fields->count; slot++) {
        fields->cells[slot] = (uint32_t)byteReadNumber(reader, 4);
        fields->types[slot] = (uint8_t)byteReadNumber(reader, 1);
        fields->amounts[slot] = (uint16_t)byteReadNumber(reader, 2);
        bool ordered = slot == 0 || fields->cells[slot] > fields->cells[slot - 1];
        if (!ordered || fields->cells[slot] >= cellCountOf(world) ||
            fields->types[slot] >= world->definitions.resourceCount) {
            return false;
        }
    }
    indexResourceFields(world);
    return !reader->broken;
}

/* The projectiles in flight, written since the second version of the section. */
static void writeProjectiles(const World* world, ByteWriter* writer) {
    byteWriteNumber(writer, world->nextProjectileSerial, 4);
    byteWriteNumber(writer, world->projectileCount, 4);
    for (uint32_t number = 0; number < world->projectileCount; number++) {
        const Projectile* projectile = &world->projectiles[number];
        byteWriteNumber(writer, projectile->serial, 4);
        writePosition(writer, projectile->position);
        writePosition(writer, projectile->origin);
        writePosition(writer, projectile->aim);
        byteWriteNumber(writer, projectile->target.value, 4);
        byteWriteNumber(writer, projectile->shooterType, 2);
        byteWriteNumber(writer, projectile->owner, 1);
        byteWriteNumber(writer, (uint32_t)projectile->travelled, 4);
    }
}

/* Reads the projectiles, refusing a shooter whose type or owner the world does not know. */
static bool readProjectiles(World* world, ByteReader* reader) {
    world->nextProjectileSerial = (uint32_t)byteReadNumber(reader, 4);
    uint64_t count = byteReadNumber(reader, 4);
    if (reader->broken || count > WORLD_MAX_PROJECTILES) {
        return false;
    }
    for (uint32_t number = 0; number < count; number++) {
        Projectile* projectile = &world->projectiles[number];
        projectile->serial = (uint32_t)byteReadNumber(reader, 4);
        projectile->position = readPosition(reader);
        projectile->origin = readPosition(reader);
        projectile->aim = readPosition(reader);
        projectile->target.value = (uint32_t)byteReadNumber(reader, 4);
        uint64_t shooterType = byteReadNumber(reader, 2);
        uint64_t owner = byteReadNumber(reader, 1);
        projectile->travelled = (Fixed)byteReadNumber(reader, 4);
        if (reader->broken || shooterType >= world->definitions.entityTypeCount ||
            owner >= world->playerCount ||
            !world->definitions.entityTypes[shooterType].weapon.projectile.used) {
            return false;
        }
        projectile->shooterType = (uint16_t)shooterType;
        projectile->owner = (uint8_t)owner;
    }
    world->projectileCount = (uint32_t)count;
    return true;
}

/* The fog of war and every player's view, written since the third version of the section. */
static void writeVisibility(const World* world, ByteWriter* writer) {
    byteWriteNumber(writer, world->fogOfWar, 1);
    if (!world->fogOfWar) {
        return;
    }
    for (uint32_t player = 0; player < world->playerCount; player++) {
        byteWriteNumber(writer, world->exploredCounts[player], 4);
    }
    byteWrite(writer, world->visibility, (size_t)cellCountOf(world) * world->playerCount);
}

static bool readVisibility(World* world, ByteReader* reader) {
    uint64_t fogOfWar = byteReadNumber(reader, 1);
    if (reader->broken || fogOfWar > 1) {
        return false;
    }
    world->fogOfWar = fogOfWar == 1;
    memset(world->exploredCounts, 0, sizeof world->exploredCounts);
    if (!world->fogOfWar) {
        return true;
    }
    for (uint32_t player = 0; player < world->playerCount; player++) {
        world->exploredCounts[player] = (uint32_t)byteReadNumber(reader, 4);
    }
    size_t size = (size_t)cellCountOf(world) * world->playerCount;
    const uint8_t* cells = byteRead(reader, size);
    if (cells == NULL) {
        return false;
    }
    memcpy(world->visibility, cells, size);
    return true;
}

/* Whether hills hide what lies behind them, written since the fourth version of the section. */
static void writeSightRules(const World* world, ByteWriter* writer) {
    byteWriteNumber(writer, world->heightsBlockSight, 1);
}

static bool readSightRules(World* world, ByteReader* reader) {
    uint64_t heightsBlockSight = byteReadNumber(reader, 1);
    if (reader->broken || heightsBlockSight > 1) {
        return false;
    }
    world->heightsBlockSight = heightsBlockSight == 1;
    return true;
}

/* The states of the game's own components, written since the fifth version of the section. */
static void writeGameStates(const World* world, ByteWriter* writer) {
    uint32_t stride = world->definitions.componentLayout.stateStride;
    byteWriteNumber(writer, stride, 4);
    for (uint32_t index = 0; stride > 0 && index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) != NULL) {
            byteWrite(writer, world->gameStates + (size_t)index * stride, stride);
        }
    }
}

/*
 * Reads the states of the game's components, whose stride must be the
 * game's; a section of an older version holds none, which fits only a
 * game without states.
 */
static bool readGameStates(World* world, uint32_t version, ByteReader* reader) {
    uint32_t stride = world->definitions.componentLayout.stateStride;
    if (version < 5) {
        return stride == 0;
    }
    if (byteReadNumber(reader, 4) != stride || reader->broken) {
        return false;
    }
    for (uint32_t index = 0; stride > 0 && index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) == NULL) {
            continue;
        }
        const uint8_t* block = byteRead(reader, stride);
        if (block == NULL) {
            return false;
        }
        memcpy(world->gameStates + (size_t)index * stride, block, stride);
    }
    return true;
}

/* The standing orders of the units, written since the sixth version of the section. */
static void writeOrders(const World* world, ByteWriter* writer) {
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) == NULL) {
            continue;
        }
        const UnitOrder* order = &world->orders[index];
        byteWriteNumber(writer, order->attackMove, 1);
        writePosition(writer, order->attackGoal);
        byteWriteNumber(writer, (uint32_t)order->speedLimit, 4);
    }
}

/* Reads the standing orders; a section of an older version holds none, so no unit has one. */
static bool readOrders(World* world, uint32_t version, ByteReader* reader) {
    memset(world->orders, 0, sizeof(UnitOrder) * WORLD_MAX_ENTITIES);
    if (version < 6) {
        return true;
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) == NULL) {
            continue;
        }
        UnitOrder* order = &world->orders[index];
        uint64_t attackMove = byteReadNumber(reader, 1);
        order->attackMove = attackMove == 1;
        order->attackGoal = readPosition(reader);
        order->speedLimit = (Fixed)byteReadNumber(reader, 4);
        if (reader->broken || attackMove > 1 || order->speedLimit < 0 ||
            (order->attackMove && !isOnMap(world, order->attackGoal))) {
            return false;
        }
    }
    return true;
}

/*
 * Whether waiting entities walk legs, and which of them wait in place,
 * written since the seventh version of the section.
 */
static void writeWaitingWalks(const World* world, ByteWriter* writer) {
    byteWriteNumber(writer, world->waitingUnitsWalk, 1);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) != NULL) {
            byteWriteNumber(writer, world->movements[index].waitsInPlace, 1);
        }
    }
}

/* Reads what writeWaitingWalks wrote; an older section was played with waiting entities standing.
 */
static bool readWaitingWalks(World* world, uint32_t version, ByteReader* reader) {
    world->waitingUnitsWalk = false;
    if (version < 7) {
        return true;
    }
    uint64_t walk = byteReadNumber(reader, 1);
    world->waitingUnitsWalk = walk == 1;
    bool valid = !reader->broken && walk <= 1;
    for (uint32_t index = 0; valid && index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) != NULL) {
            uint64_t waits = byteReadNumber(reader, 1);
            world->movements[index].waitsInPlace = waits == 1;
            valid = !reader->broken && waits <= 1;
        }
    }
    return valid;
}

void worldSave(const World* world, ByteWriter* writer) {
    writeShape(world, writer);
    byteWriteNumber(writer, world->tick, 4);
    byteWriteNumber(writer, world->random.state, 8);
    byteWriteNumber(writer, world->random.increment, 8);
    writeEconomy(world, writer);
    writeEntities(world, writer);
    writeNeighbours(world, writer);
    byteWrite(writer, world->grid.buildingCover, cellCountOf(world));
    writeRoutes(world, writer);
    writeProjectiles(world, writer);
    writeVisibility(world, writer);
    writeSightRules(world, writer);
    writeGameStates(world, writer);
    writeOrders(world, writer);
    writeWaitingWalks(world, writer);
}

bool worldRestore(World* world, uint32_t version, ByteReader* reader) {
    /*
     * The first version had no projectiles and is read with none in flight;
     * the first two had no fog of war and are read with it off, and the
     * first three let no hill hide anything, as they were played.
     */
    if (version < 1 || version > WORLD_STATE_VERSION || !shapeMatches(world, reader)) {
        return false;
    }
    world->tick = (uint32_t)byteReadNumber(reader, 4);
    world->random.state = byteReadNumber(reader, 8);
    world->random.increment = byteReadNumber(reader, 8);
    world->eventCount = 0;
    world->lostEventCount = 0;
    memset(world->pendingDamage, 0, sizeof(Fixed) * WORLD_MAX_ENTITIES);
    /* The economy comes first, because harvesters name their fields by number. */
    if (!readEconomy(world, reader) || !readEntities(world, reader) ||
        !readNeighbours(world, reader)) {
        return false;
    }
    const uint8_t* cover = byteRead(reader, cellCountOf(world));
    if (cover == NULL) {
        return false;
    }
    memcpy(world->grid.buildingCover, cover, cellCountOf(world));
    world->projectileCount = 0;
    world->nextProjectileSerial = 0;
    world->fogOfWar = false;
    world->heightsBlockSight = false;
    return readRoutes(world, reader) && (version < 2 || readProjectiles(world, reader)) &&
           (version < 3 || readVisibility(world, reader)) &&
           (version < 4 || readSightRules(world, reader)) &&
           readGameStates(world, version, reader) && readOrders(world, version, reader) &&
           readWaitingWalks(world, version, reader) && byteReaderRemaining(reader) == 0;
}

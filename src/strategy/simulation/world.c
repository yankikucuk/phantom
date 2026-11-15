#include "strategy/simulation/world.h"

#include "engine/core/stateHash.h"
#include "strategy/simulation/gameSystems.h"
#include "strategy/simulation/systems.h"

#include <stdalign.h>
#include <stddef.h>
#include <string.h>

enum {
    /* A neighbour cell covers this many grid cells along each edge. */
    NEIGHBOUR_CELL_EDGE = 2,
    /* The arena keeps this many alignments spare, one for every array. */
    SPARE_ALIGNMENTS = 96,
};

/* The generator stream of the world, so that later systems can use others. */
static const uint64_t WORLD_RANDOM_STREAM = 1;

typedef void (*System)(World* world);

/*
 * The fixed order of the systems, from commands through movement,
 * collision, combat, damage, the economy and production to the final
 * clean-up, as entityModel.md describes, and last the sight, so every
 * player's view shows the world as the tick left it.
 */
static void runSystemsAfterCommands(World* world) {
    runGameSystems(world, PHANTOM_AFTER_COMMANDS);
}

static void runSystemsAfterMovement(World* world) {
    runGameSystems(world, PHANTOM_AFTER_MOVEMENT);
}

static void runSystemsAfterCombat(World* world) {
    runGameSystems(world, PHANTOM_AFTER_COMBAT);
}

static void runSystemsBeforeRemoval(World* world) {
    runGameSystems(world, PHANTOM_BEFORE_REMOVAL);
}

/*
 * The game's own systems run at four slots among them, as gameComponents.h
 * describes; a game without systems leaves the slots empty.
 */
static const System SYSTEMS[] = {
    applyCommands,
    runSystemsAfterCommands,
    findRoutes,
    moveEntities,
    separateEntities,
    runSystemsAfterMovement,
    fireWeapons,
    moveProjectiles,
    applyDamage,
    runSystemsAfterCombat,
    harvestResources,
    runFactories,
    runSystemsBeforeRemoval,
    removeDeadEntities,
    updateSight,
};

/* Returns the bytes of every array that is sized by the number of entities. */
static size_t bytesPerEntity(void) {
    return sizeof(EntityRecord) + sizeof(uint16_t) + sizeof(bool) + sizeof(uint32_t) +
           sizeof(WorldPosition) + 2 * sizeof(Angle) + sizeof(uint8_t) + sizeof(uint16_t) +
           sizeof(Fixed) + sizeof(Movement) + sizeof(UnitOrder) + sizeof(Weapon) +
           sizeof(Harvester) + sizeof(Factory) + sizeof(Repair) + sizeof(Fixed) +
           sizeof(WorldPosition) + sizeof(Handle) + sizeof(int32_t) + sizeof(WorldEvent) +
           sizeof(Projectile);
}

/* Returns the number of squares of the fields' index along an edge of the given length. */
static uint32_t bucketsAlong(uint32_t cells) {
    return (cells + WORLD_FIELD_BUCKET_EDGE - 1) / WORLD_FIELD_BUCKET_EDGE;
}

/*
 * Returns the bytes of the list of resource fields and of its index. Any
 * cell of the map may hold resources, so the list has room for every cell.
 */
static size_t resourceFieldBytes(uint32_t width, uint32_t height) {
    size_t cellCount = (size_t)width * height;
    size_t bucketCount = (size_t)bucketsAlong(width) * bucketsAlong(height);
    return cellCount * (2 * sizeof(uint32_t) + sizeof(uint8_t) + 2 * sizeof(uint16_t)) +
           (bucketCount + 1) * sizeof(uint32_t) + cellCount / 8 + 1;
}

static size_t arenaCapacity(const GameDefinitions* definitions, uint32_t width, uint32_t height,
                            uint32_t neighbourCellCount) {
    uint32_t cellCount = width * height;
    uint32_t clusterCount =
        ((width + CLUSTER_EDGE - 1) / CLUSTER_EDGE) * ((height + CLUSTER_EDGE - 1) / CLUSTER_EDGE);
    return WORLD_MAX_ENTITIES * bytesPerEntity() + 2 * (size_t)cellCount +
           gridCornerBytes(width, height) + (size_t)cellCount * WORLD_MAX_PLAYERS +
           sizeof(Fixed) * (size_t)cellCount + routeFinderMemory(cellCount) +
           clusterMapMemory(width, height, definitions->movementClassCount) +
           routePlannerMemory(cellCount, clusterCount) + flowFieldsMemory(cellCount, clusterCount) +
           sizeof(int32_t) * neighbourCellCount + resourceFieldBytes(width, height) +
           (size_t)WORLD_MAX_ENTITIES * definitions->componentLayout.stateStride +
           SPARE_ALIGNMENTS * alignof(max_align_t);
}

/* Takes the zeroed memory for an array of entity values from the arena. */
#define ENTITY_ARRAY(world, type)                                                                  \
    ((type*)arenaAllocate(&(world)->arena, sizeof(type) * WORLD_MAX_ENTITIES, alignof(type)))

static bool createEntityArrays(World* world) {
    world->positions = ENTITY_ARRAY(world, WorldPosition);
    world->facings = ENTITY_ARRAY(world, Angle);
    world->turretFacings = ENTITY_ARRAY(world, Angle);
    world->owners = ENTITY_ARRAY(world, uint8_t);
    world->entityTypes = ENTITY_ARRAY(world, uint16_t);
    world->healths = ENTITY_ARRAY(world, Fixed);
    world->movements = ENTITY_ARRAY(world, Movement);
    world->orders = ENTITY_ARRAY(world, UnitOrder);
    world->weapons = ENTITY_ARRAY(world, Weapon);
    world->harvesters = ENTITY_ARRAY(world, Harvester);
    world->factories = ENTITY_ARRAY(world, Factory);
    world->repairs = ENTITY_ARRAY(world, Repair);
    world->pendingDamage = ENTITY_ARRAY(world, Fixed);
    world->pushes = ENTITY_ARRAY(world, WorldPosition);
    world->routeRequests = ENTITY_ARRAY(world, Handle);
    world->neighbours.next = ENTITY_ARRAY(world, int32_t);
    world->events = ENTITY_ARRAY(world, WorldEvent);
    /* The projectiles share the entities' capacity, WORLD_MAX_PROJECTILES. */
    world->projectiles = ENTITY_ARRAY(world, Projectile);
    return world->events != NULL && world->positions != NULL && world->facings != NULL &&
           world->turretFacings != NULL && world->owners != NULL && world->entityTypes != NULL &&
           world->healths != NULL && world->movements != NULL && world->orders != NULL &&
           world->weapons != NULL && world->harvesters != NULL && world->factories != NULL &&
           world->repairs != NULL && world->pendingDamage != NULL && world->pushes != NULL &&
           world->routeRequests != NULL && world->neighbours.next != NULL &&
           world->projectiles != NULL;
}

/* Takes the zeroed states of the game's components, when it has any. */
static bool createGameStates(World* world) {
    size_t size = (size_t)WORLD_MAX_ENTITIES * world->definitions.componentLayout.stateStride;
    if (size == 0) {
        return true;
    }
    world->gameStates = arenaAllocate(&world->arena, size, alignof(max_align_t));
    return world->gameStates != NULL;
}

static bool createNeighbourGrid(World* world, uint32_t width, uint32_t height) {
    NeighbourGrid* neighbours = &world->neighbours;
    neighbours->width = (width + NEIGHBOUR_CELL_EDGE - 1) / NEIGHBOUR_CELL_EDGE;
    neighbours->height = (height + NEIGHBOUR_CELL_EDGE - 1) / NEIGHBOUR_CELL_EDGE;
    size_t count = (size_t)neighbours->width * neighbours->height;
    neighbours->first = arenaAllocate(&world->arena, sizeof(int32_t) * count, alignof(int32_t));
    if (neighbours->first == NULL || neighbours->next == NULL) {
        return false;
    }
    /*
     * Every list starts empty, as -1, rather than as the zeroes of the
     * arena, which would read as entity 0 following itself; a world saved
     * before its first tick must restore.
     */
    memset(neighbours->first, 0xff, sizeof(int32_t) * count);
    memset(neighbours->next, 0xff, sizeof(int32_t) * WORLD_MAX_ENTITIES);
    return true;
}

static bool createVisibility(World* world, uint32_t cellCount) {
    world->visibility = arenaAllocate(&world->arena, (size_t)cellCount * WORLD_MAX_PLAYERS, 1);
    return world->visibility != NULL;
}

static bool createCellHeights(World* world, uint32_t cellCount) {
    world->cellHeights =
        arenaAllocate(&world->arena, sizeof(Fixed) * (size_t)cellCount, alignof(Fixed));
    return world->cellHeights != NULL;
}

static bool createResourceFields(World* world, uint32_t width, uint32_t height) {
    ResourceFields* fields = &world->resources;
    Arena* arena = &world->arena;
    uint32_t capacity = width * height;
    fields->room = capacity;
    fields->bucketColumns = bucketsAlong(width);
    fields->bucketRows = bucketsAlong(height);
    size_t bucketCount = (size_t)fields->bucketColumns * fields->bucketRows;
    fields->cells = arenaAllocate(arena, sizeof(uint32_t) * capacity, alignof(uint32_t));
    fields->types = arenaAllocate(arena, capacity, 1);
    fields->amounts = arenaAllocate(arena, sizeof(uint16_t) * capacity, alignof(uint16_t));
    fields->capacities = arenaAllocate(arena, sizeof(uint16_t) * capacity, alignof(uint16_t));
    fields->bucketStarts =
        arenaAllocate(arena, sizeof(uint32_t) * (bucketCount + 1), alignof(uint32_t));
    fields->bucketFields = arenaAllocate(arena, sizeof(uint32_t) * capacity, alignof(uint32_t));
    fields->claimMarks = arenaAllocate(arena, capacity / 8 + 1, 1);
    return fields->cells != NULL && fields->types != NULL && fields->amounts != NULL &&
           fields->capacities != NULL && fields->bucketStarts != NULL &&
           fields->bucketFields != NULL && fields->claimMarks != NULL;
}

/* Every player starts with the starting stock of every resource. */
static void startEconomies(World* world) {
    for (uint32_t player = 0; player < world->playerCount; player++) {
        for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
            world->players[player].stock[resource] =
                world->definitions.resources[resource].startingStock;
        }
    }
}

bool worldCreate(World* world, const GameDefinitions* definitions, uint32_t width, uint32_t height,
                 const uint8_t* terrain, uint32_t playerCount, uint64_t seed) {
    *world = (World){0};
    if (width == 0 || height == 0 || width > WORLD_MAX_EDGE || height > WORLD_MAX_EDGE ||
        playerCount == 0 || playerCount > WORLD_MAX_PLAYERS) {
        return false;
    }
    uint32_t cellCount = width * height;
    uint32_t neighbourCellCount = ((width + NEIGHBOUR_CELL_EDGE - 1) / NEIGHBOUR_CELL_EDGE) *
                                  ((height + NEIGHBOUR_CELL_EDGE - 1) / NEIGHBOUR_CELL_EDGE);
    if (!arenaCreate(&world->arena,
                     arenaCapacity(definitions, width, height, neighbourCellCount))) {
        return false;
    }
    world->definitions = *definitions;
    bool created =
        poolCreate(&world->entities, &world->arena, sizeof(EntityRecord), WORLD_MAX_ENTITIES) &&
        createEntityArrays(world) && createNeighbourGrid(world, width, height) &&
        createResourceFields(world, width, height) && createVisibility(world, cellCount) &&
        createCellHeights(world, cellCount) && createGameStates(world) &&
        gridCreate(&world->grid, &world->arena, definitions, width, height, terrain) &&
        routeFinderCreate(&world->routeFinder, &world->arena, cellCount) &&
        clusterMapCreate(&world->clusters, &world->arena, &world->grid, &world->routeFinder) &&
        routePlannerCreate(&world->planner, &world->arena, cellCount, world->clusters.count) &&
        flowFieldsCreate(&world->flowFields, &world->arena, cellCount, world->clusters.count);
    if (!created) {
        worldDestroy(world);
        return false;
    }
    world->playerCount = playerCount;
    world->heightsBlockSight = true;
    world->waitingUnitsWalk = true;
    startEconomies(world);
    randomSeed(&world->random, seed, WORLD_RANDOM_STREAM);
    return true;
}

bool worldSetResources(World* world, const uint8_t* types, const uint16_t* amounts) {
    uint32_t cellCount = world->grid.width * world->grid.height;
    ResourceFields* fields = &world->resources;
    fields->count = 0;
    for (uint32_t cell = 0; cell < cellCount; cell++) {
        if (amounts[cell] > 0) {
            fields->cells[fields->count] = cell;
            fields->types[fields->count] = types[cell];
            fields->amounts[fields->count] = amounts[cell];
            fields->capacities[fields->count] = amounts[cell];
            fields->count++;
        }
    }
    indexResourceFields(world);
    return true;
}

void worldSetHeights(World* world, const Fixed* cornerHeights) {
    memcpy(world->grid.cornerHeights, cornerHeights,
           gridCornerBytes(world->grid.width, world->grid.height));
    size_t cornerCount = ((size_t)world->grid.width + 1) * ((size_t)world->grid.height + 1);
    world->hasHeights = false;
    for (size_t corner = 0; corner < cornerCount; corner++) {
        world->hasHeights |= cornerHeights[corner] != 0;
    }
    for (uint32_t y = 0; y < world->grid.height; y++) {
        for (uint32_t x = 0; x < world->grid.width; x++) {
            Fixed middleX = fixedFromInt((int32_t)x) + FIXED_ONE / 2;
            Fixed middleY = fixedFromInt((int32_t)y) + FIXED_ONE / 2;
            world->cellHeights[(size_t)y * world->grid.width + x] =
                gridHeightAt(&world->grid, middleX, middleY);
        }
    }
}

void worldDestroy(World* world) {
    arenaDestroy(&world->arena);
    *world = (World){0};
}

Footprint footprintOf(const EntityDefinition* type, WorldPosition position) {
    return (Footprint){
        fixedFloor(position.x - fixedFromRatio(type->building.width, 2)),
        fixedFloor(position.y - fixedFromRatio(type->building.height, 2)),
        type->building.width,
        type->building.height,
    };
}

int32_t footprintGap(Footprint first, Footprint second) {
    int32_t gapX = first.x - (second.x + second.width);
    int32_t otherGapX = second.x - (first.x + first.width);
    int32_t gapY = first.y - (second.y + second.height);
    int32_t otherGapY = second.y - (first.y + first.height);
    int32_t gap = gapX > otherGapX ? gapX : otherGapX;
    gap = gapY > gap ? gapY : gap;
    gap = otherGapY > gap ? otherGapY : gap;
    return gap > 0 ? gap : 0;
}

Handle worldSpawn(World* world, uint16_t entityType, uint8_t owner, WorldPosition position,
                  Angle facing) {
    if (entityType >= world->definitions.entityTypeCount || owner >= world->playerCount) {
        return HANDLE_NONE;
    }
    Handle handle = poolAcquire(&world->entities);
    EntityRecord* record = poolGet(&world->entities, handle);
    if (record == NULL) {
        return HANDLE_NONE;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[entityType];
    uint32_t index = handleIndex(handle);
    record->components = type->components;
    position.z = gridHeightAt(&world->grid, position.x, position.y);
    const MovementClass* movementClass =
        &world->definitions.movementClasses[type->movement.movementClass];
    if ((type->components & COMPONENT_MOVEMENT) && movementClass->flying) {
        position.z += movementClass->altitude;
    }
    world->positions[index] = position;
    world->facings[index] = facing;
    world->turretFacings[index] = facing;
    world->owners[index] = owner;
    world->entityTypes[index] = entityType;
    world->healths[index] = type->health.maximum;
    world->movements[index] = (Movement){.goal = position};
    world->orders[index] = (UnitOrder){0};
    world->weapons[index] = (Weapon){0};
    /* A new harvester sets out for the field nearest to where it appears. */
    bool harvests = (type->components & COMPONENT_HARVESTER) != 0;
    world->harvesters[index] = (Harvester){
        .state = harvests ? HARVESTER_SEEKING : HARVESTER_IDLE,
        .field = -1,
        .searchPoint = position,
    };
    world->factories[index] = (Factory){0};
    world->repairs[index] = (Repair){0};
    world->pendingDamage[index] = 0;
    gameStartEntity(world, index);
    if (type->components & COMPONENT_BUILDING) {
        Footprint footprint = footprintOf(type, position);
        gridCoverCells(&world->grid, footprint.x, footprint.y, type->building.width,
                       type->building.height, 1);
        clusterMapMarkArea(&world->clusters, footprint.x, footprint.y, type->building.width,
                           type->building.height);
    }
    return handle;
}

EntityRecord* worldEntity(const World* world, Handle entity) {
    return poolGet(&world->entities, entity);
}

EntityRecord* entityAtIndex(const World* world, uint32_t index) {
    return poolGet(&world->entities, poolHandleAt(&world->entities, index));
}

bool isUnpowered(const World* world, uint32_t index) {
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
    const PlayerEconomy* economy = &world->players[world->owners[index]];
    return (type->components & COMPONENT_BUILDING) && type->building.needsPower &&
           economy->powerUsed > economy->powerMade;
}

int32_t livingIndex(const World* world, Handle entity) {
    const EntityRecord* record = poolGet(&world->entities, entity);
    if (record == NULL || record->dying) {
        return -1;
    }
    return (int32_t)handleIndex(entity);
}

void recordImpact(World* world, const Projectile* projectile) {
    if (world->eventCount == WORLD_MAX_EVENTS) {
        world->lostEventCount++;
        return;
    }
    world->events[world->eventCount++] = (WorldEvent){
        .kind = WORLD_EVENT_IMPACT,
        .entityType = projectile->shooterType,
        .owner = projectile->owner,
        .position = projectile->aim,
    };
}

void recordEvent(World* world, WorldEventKind kind, uint32_t index) {
    if (world->eventCount == WORLD_MAX_EVENTS) {
        world->lostEventCount++;
        return;
    }
    const EntityRecord* record = entityAtIndex(world, index);
    world->events[world->eventCount++] = (WorldEvent){
        .kind = (uint8_t)kind,
        .sold = record != NULL && record->sold,
        .entity = poolHandleAt(&world->entities, index),
        .entityType = world->entityTypes[index],
        .owner = world->owners[index],
        .position = world->positions[index],
    };
}

void removeDeadEntities(World* world) {
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || !record->dying) {
            continue;
        }
        recordEvent(world, WORLD_EVENT_REMOVED, index);
        const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
        if (type->components & COMPONENT_BUILDING) {
            Footprint footprint = footprintOf(type, world->positions[index]);
            gridCoverCells(&world->grid, footprint.x, footprint.y, type->building.width,
                           type->building.height, -1);
            clusterMapMarkArea(&world->clusters, footprint.x, footprint.y, type->building.width,
                               type->building.height);
        }
        if (type->components & COMPONENT_MOVEMENT) {
            leaveFlowField(world, index);
        }
        poolRelease(&world->entities, poolHandleAt(&world->entities, index));
    }
}

void worldTick(World* world, const Command* commands, uint32_t commandCount) {
    world->tick++;
    world->eventCount = 0;
    world->lostEventCount = 0;
    world->tickCommands = commands;
    world->tickCommandCount = commandCount;
    for (size_t index = 0; index < sizeof SYSTEMS / sizeof SYSTEMS[0]; index++) {
        SYSTEMS[index](world);
    }
    world->tickCommands = NULL;
    world->tickCommandCount = 0;
}

/* Clamps a neighbour cell coordinate to the range from zero to the limit. */
static int32_t clampToRange(int32_t value, int32_t limit) {
    if (value < 0) {
        return 0;
    }
    return value >= limit ? limit - 1 : value;
}

void rebuildNeighbours(World* world) {
    NeighbourGrid* neighbours = &world->neighbours;
    memset(neighbours->first, 0xff,
           sizeof(int32_t) * (size_t)neighbours->width * neighbours->height);
    /* Visiting the slots backwards leaves every list in rising index order. */
    for (uint32_t index = WORLD_MAX_ENTITIES; index-- > 0;) {
        if (entityAtIndex(world, index) == NULL) {
            continue;
        }
        int32_t column = fixedFloor(world->positions[index].x) / NEIGHBOUR_CELL_EDGE;
        int32_t row = fixedFloor(world->positions[index].y) / NEIGHBOUR_CELL_EDGE;
        column = clampToRange(column, (int32_t)neighbours->width);
        row = clampToRange(row, (int32_t)neighbours->height);
        int32_t* first = &neighbours->first[(uint32_t)row * neighbours->width + (uint32_t)column];
        neighbours->next[index] = *first;
        *first = (int32_t)index;
    }
}

NeighbourWalk beginNeighbourWalk(const World* world, WorldPosition point, Fixed reach) {
    const NeighbourGrid* neighbours = &world->neighbours;
    int32_t width = (int32_t)neighbours->width;
    int32_t height = (int32_t)neighbours->height;
    NeighbourWalk walk = {
        .firstColumn = clampToRange(fixedFloor(point.x - reach) / NEIGHBOUR_CELL_EDGE, width),
        .lastColumn = clampToRange(fixedFloor(point.x + reach) / NEIGHBOUR_CELL_EDGE, width),
        .row = clampToRange(fixedFloor(point.y - reach) / NEIGHBOUR_CELL_EDGE, height),
        .lastRow = clampToRange(fixedFloor(point.y + reach) / NEIGHBOUR_CELL_EDGE, height),
        .entity = -1,
    };
    walk.column = walk.firstColumn - 1;
    return walk;
}

bool nextNeighbour(const World* world, NeighbourWalk* walk, uint32_t* index) {
    const NeighbourGrid* neighbours = &world->neighbours;
    if (walk->entity >= 0) {
        walk->entity = neighbours->next[walk->entity];
    }
    while (walk->entity < 0) {
        walk->column++;
        if (walk->column > walk->lastColumn) {
            walk->column = walk->firstColumn;
            walk->row++;
        }
        if (walk->row > walk->lastRow) {
            return false;
        }
        walk->entity =
            neighbours->first[(uint32_t)walk->row * neighbours->width + (uint32_t)walk->column];
    }
    *index = (uint32_t)walk->entity;
    return true;
}

static void hashPosition(StateHash* hash, WorldPosition position) {
    stateHashUint32(hash, (uint32_t)position.x);
    stateHashUint32(hash, (uint32_t)position.y);
    stateHashUint32(hash, (uint32_t)position.z);
}

static void hashMovement(StateHash* hash, const Movement* movement) {
    hashPosition(hash, movement->goal);
    hashPosition(hash, movement->routeEnd);
    stateHashUint32(hash, movement->waypointCount);
    stateHashUint32(hash, movement->nextWaypoint);
    for (uint32_t index = 0; index < movement->waypointCount; index++) {
        stateHashUint32(hash, movement->waypoints[index]);
    }
    stateHashUint32(hash, movement->state);
    stateHashUint32(hash, movement->routeComplete);
    stateHashUint32(hash, movement->routeRequested);
    stateHashUint32(hash, movement->flowField);
    stateHashUint32(hash, movement->stalledTicks);
    stateHashUint32(hash, (uint32_t)movement->closestDistance);
}

static void hashWeapon(StateHash* hash, const Weapon* weapon) {
    stateHashUint32(hash, weapon->target.value);
    stateHashUint32(hash, weapon->ordered);
    stateHashUint32(hash, weapon->cooldown);
    stateHashUint32(hash, weapon->lastShotTick);
}

static void hashAmounts(StateHash* hash, const uint32_t* amounts) {
    for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
        stateHashUint32(hash, amounts[resource]);
    }
}

static void hashHarvester(StateHash* hash, const Harvester* harvester) {
    stateHashUint32(hash, harvester->state);
    stateHashUint32(hash, harvester->cargo);
    stateHashUint32(hash, (uint32_t)harvester->progress);
    stateHashUint32(hash, (uint32_t)harvester->field);
    hashPosition(hash, harvester->searchPoint);
    stateHashUint32(hash, harvester->refinery.value);
    stateHashUint32(hash, harvester->waitTicks);
}

static void hashFactory(StateHash* hash, const Factory* factory) {
    stateHashUint32(hash, factory->queueCount);
    for (uint32_t number = 0; number < factory->queueCount; number++) {
        stateHashUint32(hash, factory->queue[number]);
    }
    stateHashUint32(hash, factory->progress);
    hashAmounts(hash, factory->paid);
    stateHashUint32(hash, factory->ready);
    stateHashUint32(hash, factory->hasRally);
    hashPosition(hash, factory->rally);
    stateHashUint32(hash, factory->primary);
}

static void hashRepair(StateHash* hash, const Repair* repair) {
    stateHashUint32(hash, repair->active);
    stateHashUint32(hash, (uint32_t)repair->healed);
    hashAmounts(hash, repair->paid);
}

/* The economy of every player and the amounts left in every field enter the hash. */
static void hashEconomy(StateHash* hash, const World* world) {
    for (uint32_t player = 0; player < world->playerCount; player++) {
        hashAmounts(hash, world->players[player].stock);
    }
    const ResourceFields* fields = &world->resources;
    stateHashUint32(hash, fields->count);
    for (uint32_t slot = 0; slot < fields->count; slot++) {
        stateHashUint32(hash, fields->amounts[slot]);
    }
}

static void hashEntity(StateHash* hash, const World* world, uint32_t index) {
    stateHashUint32(hash, poolHandleAt(&world->entities, index).value);
    stateHashUint32(hash, world->entityTypes[index]);
    stateHashUint32(hash, world->owners[index]);
    hashPosition(hash, world->positions[index]);
    stateHashUint32(hash, world->facings[index]);
    stateHashUint32(hash, world->turretFacings[index]);
    stateHashUint32(hash, (uint32_t)world->healths[index]);
    hashMovement(hash, &world->movements[index]);
    /* A unit without a standing order hashes as before orders existed. */
    const UnitOrder* order = &world->orders[index];
    if (order->attackMove || order->speedLimit != 0) {
        stateHashUint32(hash, order->attackMove);
        hashPosition(hash, order->attackGoal);
        stateHashUint32(hash, (uint32_t)order->speedLimit);
    }
    hashWeapon(hash, &world->weapons[index]);
    hashHarvester(hash, &world->harvesters[index]);
    hashFactory(hash, &world->factories[index]);
    hashRepair(hash, &world->repairs[index]);
    hashGameStates(hash, world, index);
}

/* The fields' costs follow from their goals and the map, so their states are enough. */
static void hashFlowFields(StateHash* hash, const FlowFields* fields) {
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        const FlowField* field = &fields->fields[slot];
        stateHashUint32(hash, field->state);
        stateHashUint32(hash, field->movementClass);
        stateHashUint32(hash, field->goalCell);
        stateHashUint32(hash, field->memberCount);
    }
    stateHashUint32(hash, (uint32_t)fields->active);
}

/* Hashes the projectiles in flight; a world without any hashes as it did before projectiles. */
static void hashProjectiles(StateHash* hash, const World* world) {
    if (world->projectileCount == 0) {
        return;
    }
    stateHashUint32(hash, world->projectileCount);
    stateHashUint32(hash, world->nextProjectileSerial);
    for (uint32_t number = 0; number < world->projectileCount; number++) {
        const Projectile* projectile = &world->projectiles[number];
        stateHashUint32(hash, projectile->serial);
        stateHashUint32(hash, (uint32_t)projectile->position.x);
        stateHashUint32(hash, (uint32_t)projectile->position.y);
        stateHashUint32(hash, (uint32_t)projectile->position.z);
        stateHashUint32(hash, (uint32_t)projectile->aim.x);
        stateHashUint32(hash, (uint32_t)projectile->aim.y);
        stateHashUint32(hash, projectile->target.value);
        stateHashUint32(hash, projectile->owner);
        stateHashUint32(hash, (uint32_t)projectile->travelled);
    }
}

uint64_t worldHash(const World* world) {
    StateHash hash = stateHashBegin();
    stateHashUint32(&hash, world->tick);
    stateHashUint64(&hash, world->random.state);
    stateHashUint64(&hash, world->random.increment);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) != NULL) {
            hashEntity(&hash, world, index);
        }
    }
    stateHashUint32(&hash, world->routeSearchEntity.value);
    stateHashUint32(&hash, world->planner.phase);
    hashFlowFields(&hash, &world->flowFields);
    hashEconomy(&hash, world);
    hashProjectiles(&hash, world);
    if (world->fogOfWar) {
        for (uint32_t player = 0; player < world->playerCount; player++) {
            stateHashUint32(&hash, world->exploredCounts[player]);
        }
    }
    stateHashUint32(&hash, world->routeRequestCount);
    for (uint32_t offset = 0; offset < world->routeRequestCount; offset++) {
        uint32_t slot = (world->routeRequestFirst + offset) % WORLD_MAX_ENTITIES;
        stateHashUint32(&hash, world->routeRequests[slot].value);
    }
    return hash.value;
}

/*
 * Tells whether an entity is on its way: along its own route, along a leg
 * while it waits for one, or along its group's ready field.
 */
static bool isMoving(const World* world, uint32_t index) {
    const Movement* movement = &world->movements[index];
    if (movement->state == MOVEMENT_FOLLOWING ||
        (movement->state == MOVEMENT_WAITING && movement->waypointCount > 0)) {
        return true;
    }
    return movement->state == MOVEMENT_FLOWING && movement->flowField > 0 &&
           world->flowFields.fields[movement->flowField - 1].state == FLOW_FIELD_READY;
}

/* Describes a factory's queue and how far its head has come. */
static FactoryView viewFactory(const World* world, uint32_t index) {
    const Factory* factory = &world->factories[index];
    FactoryView view = {
        .entity = poolHandleAt(&world->entities, index),
        .queueCount = factory->queueCount,
        .ready = factory->ready,
        .hasRally = factory->hasRally,
        .rally = factory->rally,
        .primary = factory->primary,
    };
    for (uint32_t number = 0; number < factory->queueCount; number++) {
        view.queue[number] = factory->queue[number];
    }
    if (factory->queueCount > 0) {
        const EntityDefinition* type = &world->definitions.entityTypes[factory->queue[0]];
        uint64_t total = (uint64_t)type->build.ticks * WORLD_PROGRESS_PER_TICK;
        view.progress = (Fixed)(((uint64_t)factory->progress << FIXED_FRACTION_BITS) / total);
    }
    return view;
}

static void publishEconomy(const World* world, WorldSnapshot* snapshot) {
    snapshot->playerCount = world->playerCount;
    for (uint32_t player = 0; player < world->playerCount; player++) {
        snapshot->players[player] = world->players[player];
    }
    snapshot->resourceCount = world->resources.count;
    memcpy(snapshot->resourceAmounts, world->resources.amounts,
           sizeof(uint16_t) * world->resources.count);
}

/*
 * Tells every player whether it has the minimap. A providing building that
 * is dying or stopped for lack of power provides nothing.
 */
static void publishMinimaps(const World* world, WorldSnapshot* snapshot) {
    bool needed = world->definitions.minimapNeedsProvider;
    for (uint32_t player = 0; player < WORLD_MAX_PLAYERS; player++) {
        snapshot->minimapAvailable[player] = !needed;
    }
    for (uint32_t index = 0; needed && index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
        if (record != NULL && !record->dying && type->building.providesMinimap &&
            !isUnpowered(world, index)) {
            snapshot->minimapAvailable[world->owners[index]] = true;
        }
    }
}

void worldPublish(const World* world, WorldSnapshot* snapshot) {
    snapshot->tick = world->tick;
    snapshot->entityCount = 0;
    snapshot->factoryCount = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL) {
            continue;
        }
        bool hasTurret = (record->components & COMPONENT_TURRET) != 0;
        snapshot->entities[snapshot->entityCount++] = (EntityView){
            .entity = poolHandleAt(&world->entities, index),
            .position = world->positions[index],
            .facing = world->facings[index],
            .turretFacing = hasTurret ? world->turretFacings[index] : world->facings[index],
            .owner = world->owners[index],
            .entityType = world->entityTypes[index],
            .health = world->healths[index],
            .moving = isMoving(world, index),
            .lastShotTick = world->weapons[index].lastShotTick,
            .shotAt = world->weapons[index].shotAt,
            .cargo = world->harvesters[index].cargo,
            .repairing = world->repairs[index].active,
            .unpowered = isUnpowered(world, index),
        };
        if (record->components & COMPONENT_FACTORY) {
            snapshot->factories[snapshot->factoryCount++] = viewFactory(world, index);
        }
    }
    publishEconomy(world, snapshot);
    publishMinimaps(world, snapshot);
    snapshot->projectileCount = world->projectileCount;
    for (uint32_t number = 0; number < world->projectileCount; number++) {
        const Projectile* projectile = &world->projectiles[number];
        snapshot->projectiles[number] = (ProjectileView){
            projectile->serial, projectile->position, projectile->owner, projectile->shooterType};
    }
    snapshot->eventCount = world->eventCount;
    memcpy(snapshot->events, world->events, sizeof(WorldEvent) * world->eventCount);
}

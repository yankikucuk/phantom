#include "simulation/world.h"

#include "core/stateHash.h"
#include "simulation/systems.h"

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
 * collision, combat and damage to the final clean-up, as entityModel.md
 * describes. Economy, production and sight join this table later.
 */
static const System SYSTEMS[] = {
    applyCommands, findRoutes,  moveEntities,       separateEntities,
    fireWeapons,   applyDamage, removeDeadEntities,
};

/* Returns the bytes of every array that is sized by the number of entities. */
static size_t bytesPerEntity(void) {
    return sizeof(EntityRecord) + sizeof(uint16_t) + sizeof(bool) + sizeof(uint32_t) +
           sizeof(WorldPosition) + 2 * sizeof(Angle) + sizeof(uint8_t) + sizeof(uint16_t) +
           sizeof(Fixed) + sizeof(Movement) + sizeof(Weapon) + sizeof(Fixed) +
           sizeof(WorldPosition) + sizeof(Handle) + sizeof(int32_t);
}

static size_t arenaCapacity(const GameDefinitions* definitions, uint32_t width, uint32_t height,
                            uint32_t neighbourCellCount) {
    uint32_t cellCount = width * height;
    uint32_t clusterCount =
        ((width + CLUSTER_EDGE - 1) / CLUSTER_EDGE) * ((height + CLUSTER_EDGE - 1) / CLUSTER_EDGE);
    return WORLD_MAX_ENTITIES * bytesPerEntity() + 2 * (size_t)cellCount +
           routeFinderMemory(cellCount) +
           clusterMapMemory(width, height, definitions->movementClassCount) +
           routePlannerMemory(cellCount, clusterCount) + flowFieldsMemory(cellCount, clusterCount) +
           sizeof(int32_t) * neighbourCellCount + SPARE_ALIGNMENTS * alignof(max_align_t);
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
    world->weapons = ENTITY_ARRAY(world, Weapon);
    world->pendingDamage = ENTITY_ARRAY(world, Fixed);
    world->pushes = ENTITY_ARRAY(world, WorldPosition);
    world->routeRequests = ENTITY_ARRAY(world, Handle);
    world->neighbours.next = ENTITY_ARRAY(world, int32_t);
    return world->positions != NULL && world->facings != NULL && world->turretFacings != NULL &&
           world->owners != NULL && world->entityTypes != NULL && world->healths != NULL &&
           world->movements != NULL && world->weapons != NULL && world->pendingDamage != NULL &&
           world->pushes != NULL && world->routeRequests != NULL && world->neighbours.next != NULL;
}

static bool createNeighbourGrid(World* world, uint32_t width, uint32_t height) {
    NeighbourGrid* neighbours = &world->neighbours;
    neighbours->width = (width + NEIGHBOUR_CELL_EDGE - 1) / NEIGHBOUR_CELL_EDGE;
    neighbours->height = (height + NEIGHBOUR_CELL_EDGE - 1) / NEIGHBOUR_CELL_EDGE;
    size_t count = (size_t)neighbours->width * neighbours->height;
    neighbours->first = arenaAllocate(&world->arena, sizeof(int32_t) * count, alignof(int32_t));
    return neighbours->first != NULL;
}

bool worldCreate(World* world, const GameDefinitions* definitions, uint32_t width, uint32_t height,
                 const uint8_t* terrain, uint32_t playerCount, uint64_t seed) {
    *world = (World){0};
    if (width == 0 || height == 0 || playerCount == 0 || playerCount > WORLD_MAX_PLAYERS) {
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
    randomSeed(&world->random, seed, WORLD_RANDOM_STREAM);
    return true;
}

void worldDestroy(World* world) {
    arenaDestroy(&world->arena);
    *world = (World){0};
}

/* Finds the first cell of a building's footprint, which is centred on its position. */
static void footprintCorner(const EntityDefinition* type, WorldPosition position, int32_t* x,
                            int32_t* y) {
    *x = fixedFloor(position.x - fixedFromRatio(type->building.width, 2));
    *y = fixedFloor(position.y - fixedFromRatio(type->building.height, 2));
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
    world->positions[index] = position;
    world->facings[index] = facing;
    world->turretFacings[index] = facing;
    world->owners[index] = owner;
    world->entityTypes[index] = entityType;
    world->healths[index] = type->health.maximum;
    world->movements[index] = (Movement){.goal = position};
    world->weapons[index] = (Weapon){0};
    world->pendingDamage[index] = 0;
    if (type->components & COMPONENT_BUILDING) {
        int32_t x = 0;
        int32_t y = 0;
        footprintCorner(type, position, &x, &y);
        gridCoverCells(&world->grid, x, y, type->building.width, type->building.height, 1);
        clusterMapMarkArea(&world->clusters, x, y, type->building.width, type->building.height);
    }
    return handle;
}

EntityRecord* worldEntity(const World* world, Handle entity) {
    return poolGet(&world->entities, entity);
}

EntityRecord* entityAtIndex(const World* world, uint32_t index) {
    return poolGet(&world->entities, poolHandleAt(&world->entities, index));
}

int32_t livingIndex(const World* world, Handle entity) {
    const EntityRecord* record = poolGet(&world->entities, entity);
    if (record == NULL || record->dying) {
        return -1;
    }
    return (int32_t)handleIndex(entity);
}

void removeDeadEntities(World* world) {
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || !record->dying) {
            continue;
        }
        const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
        if (type->components & COMPONENT_BUILDING) {
            int32_t x = 0;
            int32_t y = 0;
            footprintCorner(type, world->positions[index], &x, &y);
            gridCoverCells(&world->grid, x, y, type->building.width, type->building.height, -1);
            clusterMapMarkArea(&world->clusters, x, y, type->building.width, type->building.height);
        }
        if (type->components & COMPONENT_MOVEMENT) {
            leaveFlowField(world, index);
        }
        poolRelease(&world->entities, poolHandleAt(&world->entities, index));
    }
}

void worldTick(World* world, const Command* commands, uint32_t commandCount) {
    world->tick++;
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

static void hashEntity(StateHash* hash, const World* world, uint32_t index) {
    stateHashUint32(hash, poolHandleAt(&world->entities, index).value);
    stateHashUint32(hash, world->entityTypes[index]);
    stateHashUint32(hash, world->owners[index]);
    hashPosition(hash, world->positions[index]);
    stateHashUint32(hash, world->facings[index]);
    stateHashUint32(hash, world->turretFacings[index]);
    stateHashUint32(hash, (uint32_t)world->healths[index]);
    hashMovement(hash, &world->movements[index]);
    hashWeapon(hash, &world->weapons[index]);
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
    stateHashUint32(&hash, world->routeRequestCount);
    for (uint32_t offset = 0; offset < world->routeRequestCount; offset++) {
        uint32_t slot = (world->routeRequestFirst + offset) % WORLD_MAX_ENTITIES;
        stateHashUint32(&hash, world->routeRequests[slot].value);
    }
    return hash.value;
}

/* Tells whether an entity is on its way: along its own route, or along its group's ready field. */
static bool isMoving(const World* world, uint32_t index) {
    const Movement* movement = &world->movements[index];
    if (movement->state == MOVEMENT_FOLLOWING) {
        return true;
    }
    return movement->state == MOVEMENT_FLOWING && movement->flowField > 0 &&
           world->flowFields.fields[movement->flowField - 1].state == FLOW_FIELD_READY;
}

void worldPublish(const World* world, WorldSnapshot* snapshot) {
    snapshot->tick = world->tick;
    snapshot->entityCount = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (entityAtIndex(world, index) == NULL) {
            continue;
        }
        bool hasTurret = (entityAtIndex(world, index)->components & COMPONENT_TURRET) != 0;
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
        };
    }
}

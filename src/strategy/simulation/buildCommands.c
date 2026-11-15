#include "strategy/simulation/systems.h"

/*
 * The commands of production and buildings: produce, cancel, place, sell,
 * repair, set a rally point and choose a primary factory. The command
 * system has already checked
 * that the player, the type and the target are valid and that the player
 * owns every named entity. The checks here concern what each command asks
 * for: a factory must be able to produce the type, its owner must have the
 * prerequisites and room in the queue, a building can only be placed where
 * the rules allow it, and an entity that cannot do what is asked is
 * dropped from the command, as inputAndCommands.md describes.
 */

static const EntityDefinition* typeOf(const World* world, uint32_t index) {
    return &world->definitions.entityTypes[world->entityTypes[index]];
}

/* Returns the slot of the command's only entity when it is a factory, and -1 otherwise. */
static int32_t onlyFactory(const World* world, const Command* command) {
    if (command->entityCount != 1) {
        return -1;
    }
    int32_t index = livingIndex(world, command->entities[0]);
    if (index < 0 || !(entityAtIndex(world, (uint32_t)index)->components & COMPONENT_FACTORY)) {
        return -1;
    }
    return index;
}

/* Returns the entity type of the command's parameter when it can be built, or NULL. */
static const EntityDefinition* buildableType(const World* world, const Command* command) {
    if (command->parameter >= world->definitions.entityTypeCount) {
        return NULL;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[command->parameter];
    return type->buildable ? type : NULL;
}

static void applyProduce(World* world, const Command* command) {
    int32_t index = onlyFactory(world, command);
    const EntityDefinition* type = buildableType(world, command);
    if (index < 0 || type == NULL) {
        return;
    }
    Factory* factory = &world->factories[index];
    EntityTypeSet factoryType = (EntityTypeSet)1 << world->entityTypes[index];
    EntityTypeSet needed = type->build.prerequisites;
    bool canProduce = (type->build.producers & factoryType) != 0;
    bool hasPrerequisites = (world->players[command->player].buildings & needed) == needed;
    bool hasRoom = factory->queueCount < typeOf(world, (uint32_t)index)->factory.queueLength;
    if (canProduce && hasPrerequisites && hasRoom) {
        factory->queue[factory->queueCount++] = command->parameter;
    }
}

/*
 * Takes the last order of the type out of the factory's queue. Only the
 * head has paid anything, and it gets back all that it paid, which is the
 * whole cost once it is finished.
 */
static void applyCancel(World* world, const Command* command) {
    int32_t index = onlyFactory(world, command);
    if (index < 0) {
        return;
    }
    Factory* factory = &world->factories[index];
    for (uint32_t position = factory->queueCount; position-- > 0;) {
        if (factory->queue[position] != command->parameter) {
            continue;
        }
        if (position == 0) {
            creditPlayer(world, command->player, factory->paid);
        }
        factoryRemoveOrder(factory, position);
        return;
    }
}

/* Returns the field in the cell, or -1, by a binary search of the fields' cells. */
static int32_t fieldInCell(const ResourceFields* fields, uint32_t cell) {
    uint32_t low = 0;
    uint32_t high = fields->count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (fields->cells[middle] < cell) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low < fields->count && fields->cells[low] == cell ? (int32_t)low : -1;
}

/*
 * Tells whether a cell lies on the map and holds no building and no
 * resource, which every building needs, whatever the rules of placement.
 */
static bool cellIsFree(const World* world, int32_t x, int32_t y) {
    const Grid* grid = &world->grid;
    uint32_t cell = gridCell(grid, x, y);
    if (cell == GRID_OUTSIDE || grid->buildingCover[cell] != 0) {
        return false;
    }
    int32_t field = fieldInCell(&world->resources, cell);
    return field < 0 || world->resources.amounts[field] == 0;
}

/* Tells whether a cell is free and its terrain may be built on. */
static bool cellIsBuildable(const World* world, int32_t x, int32_t y) {
    if (!cellIsFree(world, x, y)) {
        return false;
    }
    uint8_t terrainClass = world->grid.terrain[gridCell(&world->grid, x, y)];
    return world->definitions.terrainClasses[terrainClass].buildable;
}

/* Tells whether every cell of the footprint is free, and buildable when the rules are kept. */
static bool footprintIsOpen(const World* world, Footprint footprint, bool keepRules) {
    for (int32_t y = footprint.y; y < footprint.y + footprint.height; y++) {
        for (int32_t x = footprint.x; x < footprint.x + footprint.width; x++) {
            bool open = keepRules ? cellIsBuildable(world, x, y) : cellIsFree(world, x, y);
            if (!open) {
                return false;
            }
        }
    }
    return true;
}

static bool insideFootprint(Footprint footprint, WorldPosition position) {
    int32_t x = fixedFloor(position.x);
    int32_t y = fixedFloor(position.y);
    return x >= footprint.x && x < footprint.x + footprint.width && y >= footprint.y &&
           y < footprint.y + footprint.height;
}

/*
 * Tells whether no unit stands on the ground in the footprint, and, when
 * the rules are kept, whether a building of the player lies within the
 * placement distance of it.
 */
static bool isFreeAndNearOwnBuilding(const World* world, uint8_t player, Footprint footprint,
                                     bool keepRules) {
    bool near = !keepRules;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL) {
            continue;
        }
        /* Units in the air fly over a building, so they never keep one from being placed. */
        if ((record->components & COMPONENT_MOVEMENT) && !entityFlies(world, index) &&
            insideFootprint(footprint, world->positions[index])) {
            return false;
        }
        if (keepRules && (record->components & COMPONENT_BUILDING) && !record->dying &&
            world->owners[index] == player) {
            Footprint other = footprintOf(typeOf(world, index), world->positions[index]);
            near |= footprintGap(footprint, other) <=
                    (int32_t)world->definitions.rules.placementDistance;
        }
    }
    return near;
}

bool worldCanPlace(const World* world, uint8_t player, uint16_t entityType,
                   WorldPosition position) {
    if (entityType >= world->definitions.entityTypeCount || player >= world->playerCount) {
        return false;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[entityType];
    if (!(type->components & COMPONENT_BUILDING)) {
        return false;
    }
    Footprint footprint = footprintOf(type, position);
    return footprintIsOpen(world, footprint, true) &&
           isFreeAndNearOwnBuilding(world, player, footprint, true);
}

/* Returns the centre of a footprint, where the building that covers it stands. */
static WorldPosition centreOf(Footprint footprint) {
    return (WorldPosition){
        fixedFromInt(footprint.x) + fixedFromRatio(footprint.width, 2),
        fixedFromInt(footprint.y) + fixedFromRatio(footprint.height, 2),
        0,
    };
}

/*
 * Puts a building of the type on the footprint for the player. A building
 * that is placed, as opposed to one that stands from the start, reports
 * that it was finished, which lets the renderer raise it from the ground,
 * and brings its free unit along. Returns HANDLE_NONE when the world is full.
 */
static Handle putBuilding(World* world, uint16_t entityType, uint8_t player, Footprint footprint,
                          bool placed) {
    const EntityDefinition* type = &world->definitions.entityTypes[entityType];
    WorldPosition centre = centreOf(footprint);
    Handle building = worldSpawn(world, entityType, player, centre, 0);
    if (handleIsNone(building)) {
        return HANDLE_NONE;
    }
    if (placed) {
        recordEvent(world, WORLD_EVENT_BUILDING_FINISHED, handleIndex(building));
        if (type->building.hasFreeUnit) {
            spawnBeside(world, handleIndex(building), type->building.freeUnit, centre);
        }
    }
    summarizePlayers(world);
    return building;
}

/*
 * Places the finished building at the head of the factory's queue. The
 * building's position is the centre of its footprint on whole cells, and a
 * building with a free unit brings it along.
 */
static void applyPlace(World* world, const Command* command) {
    int32_t index = onlyFactory(world, command);
    if (index < 0) {
        return;
    }
    Factory* factory = &world->factories[index];
    bool waiting =
        factory->queueCount > 0 && factory->ready && factory->queue[0] == command->parameter;
    if (!waiting ||
        !worldCanPlace(world, command->player, command->parameter, command->targetPosition)) {
        return;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[command->parameter];
    Footprint footprint = footprintOf(type, command->targetPosition);
    if (!handleIsNone(putBuilding(world, command->parameter, command->player, footprint, true))) {
        factoryRemoveOrder(factory, 0);
    }
}

Handle worldCreateBuilding(World* world, uint16_t entityType, uint8_t owner, int32_t x, int32_t y,
                           BuildingCreation creation) {
    if (entityType >= world->definitions.entityTypeCount || owner >= world->playerCount) {
        return HANDLE_NONE;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[entityType];
    if (!(type->components & COMPONENT_BUILDING)) {
        return HANDLE_NONE;
    }
    Footprint footprint = {x, y, type->building.width, type->building.height};
    if (!footprintIsOpen(world, footprint, creation.keepRules) ||
        !isFreeAndNearOwnBuilding(world, owner, footprint, creation.keepRules)) {
        return HANDLE_NONE;
    }
    return putBuilding(world, entityType, owner, footprint, creation.underConstruction);
}

/* Returns the slot of a numbered entity of the command when it is a building that can be built. */
static int32_t buildingOfCommand(const World* world, const Command* command, uint16_t number) {
    int32_t index = livingIndex(world, command->entities[number]);
    if (index < 0 || !(entityAtIndex(world, (uint32_t)index)->components & COMPONENT_BUILDING) ||
        !typeOf(world, (uint32_t)index)->buildable) {
        return -1;
    }
    return index;
}

/*
 * Sells the buildings. Each returns the sell share of its cost, and a
 * factory also returns what the head of its queue has paid so far.
 */
static void applySell(World* world, const Command* command) {
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = buildingOfCommand(world, command, number);
        if (index < 0) {
            continue;
        }
        const EntityDefinition* type = typeOf(world, (uint32_t)index);
        uint32_t refund[DEFINITIONS_MAX_RESOURCES] = {0};
        for (uint32_t resource = 0; resource < DEFINITIONS_MAX_RESOURCES; resource++) {
            uint64_t share = (uint64_t)world->definitions.rules.sellShare;
            refund[resource] =
                (uint32_t)(((uint64_t)type->build.cost[resource] * share) >> FIXED_FRACTION_BITS);
        }
        creditPlayer(world, command->player, refund);
        creditPlayer(world, command->player, world->factories[index].paid);
        EntityRecord* record = entityAtIndex(world, (uint32_t)index);
        record->dying = true;
        record->sold = true;
    }
    summarizePlayers(world);
}

/* Starts repairing the damaged buildings, and stops the buildings already under repair. */
static void applyRepair(World* world, const Command* command) {
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = buildingOfCommand(world, command, number);
        if (index < 0) {
            continue;
        }
        Repair* repair = &world->repairs[index];
        bool damaged = world->healths[index] < typeOf(world, (uint32_t)index)->health.maximum;
        if (repair->active) {
            *repair = (Repair){0};
        } else if (damaged) {
            repair->active = true;
        }
    }
}

static void applyRally(World* world, const Command* command) {
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        if (index >= 0 && (entityAtIndex(world, (uint32_t)index)->components & COMPONENT_FACTORY)) {
            world->factories[index].hasRally = true;
            world->factories[index].rally = command->targetPosition;
        }
    }
}

/*
 * Makes every named factory the primary one of its entity type, and takes
 * that mark from the player's other factories of the type. When a command
 * names two factories of one type, the later one stays primary.
 */
static void applyPrimary(World* world, const Command* command) {
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t chosen = livingIndex(world, command->entities[number]);
        if (chosen < 0 ||
            !(entityAtIndex(world, (uint32_t)chosen)->components & COMPONENT_FACTORY)) {
            continue;
        }
        for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
            const EntityRecord* record = entityAtIndex(world, index);
            if (record != NULL && (record->components & COMPONENT_FACTORY) &&
                world->owners[index] == command->player &&
                world->entityTypes[index] == world->entityTypes[chosen]) {
                world->factories[index].primary = false;
            }
        }
        world->factories[chosen].primary = true;
    }
}

void applyBuildCommand(World* world, const Command* command) {
    switch (command->type) {
    case COMMAND_PRODUCE:
        applyProduce(world, command);
        break;
    case COMMAND_CANCEL:
        applyCancel(world, command);
        break;
    case COMMAND_PLACE:
        applyPlace(world, command);
        break;
    case COMMAND_SELL:
        applySell(world, command);
        break;
    case COMMAND_REPAIR:
        applyRepair(world, command);
        break;
    case COMMAND_RALLY:
        applyRally(world, command);
        break;
    case COMMAND_PRIMARY:
        applyPrimary(world, command);
        break;
    default:
        break;
    }
}

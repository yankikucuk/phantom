#include "strategy/simulation/systems.h"

/*
 * The command system checks every command before it applies it, as
 * inputAndCommands.md demands. A command is ignored as a whole when its
 * player, type, flags or target are invalid, or when it names an entity
 * that belongs to another player. A handle that has gone stale, because
 * its entity died after the player selected it, only drops that entity,
 * and so does an entity that lacks the component the command needs. The
 * commands of production and buildings continue in buildCommands.c.
 */

/* This gap of an eighth of a cell is kept between the goals of a group. */
static const Fixed GROUP_GAP = FIXED_ONE / 8;

/* Only a move command takes flags, and only those that CommandFlag knows. */
static bool hasKnownFlags(const Command* command) {
    uint16_t moveFlags = COMMAND_FLAG_ATTACK_MOVE | COMMAND_FLAG_FORMATION;
    uint16_t allowed = command->type == COMMAND_MOVE ? moveFlags : 0;
    return (command->flags & ~allowed) == 0;
}

static bool isWellFormed(const World* world, const Command* command) {
    bool knownType = command->type >= COMMAND_MOVE && command->type <= COMMAND_PRIMARY;
    return knownType && command->player < world->playerCount && hasKnownFlags(command) &&
           command->entityCount > 0 && command->entityCount <= COMMAND_MAX_ENTITIES;
}

static bool playerOwnsEntities(const World* world, const Command* command) {
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        if (index >= 0 && world->owners[index] != command->player) {
            return false;
        }
    }
    return true;
}

static bool isInsideMap(const World* world, WorldPosition position) {
    return position.x >= 0 && position.y >= 0 &&
           position.x < fixedFromInt((int32_t)world->grid.width) &&
           position.y < fixedFromInt((int32_t)world->grid.height);
}

/*
 * Checks the target of the commands that have one: a position on the map,
 * an enemy that can be hit, or an ability that the engine knows.
 */
static bool hasTarget(const World* world, const Command* command) {
    switch (command->type) {
    case COMMAND_MOVE:
    case COMMAND_PLACE:
    case COMMAND_RALLY:
        return isInsideMap(world, command->targetPosition);
    case COMMAND_USE_ABILITY:
        return command->parameter == ABILITY_HARVEST && isInsideMap(world, command->targetPosition);
    case COMMAND_ATTACK: {
        int32_t target = livingIndex(world, command->targetEntity);
        return target >= 0 && world->owners[target] != command->player &&
               (entityAtIndex(world, (uint32_t)target)->components & COMPONENT_HEALTH);
    }
    default:
        return true;
    }
}

/*
 * Returns the offset, in whole steps, of the goal of the numbered member
 * of a group. The members fill square rings around the target: the first
 * stands on it, the next eight around it, the next sixteen around those,
 * and so on, so a group arrives spread out instead of fighting for one
 * point.
 */
static void groupOffset(uint32_t number, int32_t* x, int32_t* y) {
    *x = 0;
    *y = 0;
    if (number == 0) {
        return;
    }
    int32_t ring = 1;
    while ((uint32_t)((2 * ring + 1) * (2 * ring + 1)) <= number) {
        ring++;
    }
    int32_t position = (int32_t)number - (2 * ring - 1) * (2 * ring - 1);
    int32_t side = position / (2 * ring);
    int32_t step = position % (2 * ring);
    if (side == 0) {
        *x = ring;
        *y = 1 - ring + step;
    } else if (side == 1) {
        *x = ring - 1 - step;
        *y = ring;
    } else if (side == 2) {
        *x = -ring;
        *y = ring - 1 - step;
    } else {
        *x = 1 - ring + step;
        *y = -ring;
    }
}

static Fixed clampInside(Fixed value, uint32_t edge) {
    Fixed largest = fixedFromInt((int32_t)edge) - 1;
    if (value < 0) {
        return 0;
    }
    return value > largest ? largest : value;
}

/* The goals of a group are as far apart as its widest member is wide. */
static Fixed groupSpacing(const World* world, const Command* command) {
    Fixed widest = 0;
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        if (index >= 0) {
            Fixed radius = world->definitions.entityTypes[world->entityTypes[index]].radius;
            widest = radius > widest ? radius : widest;
        }
    }
    return 2 * widest + GROUP_GAP;
}

/*
 * Finds a flow field for every movement class of which the command moves
 * enough members, so that they share one search. A class without a field
 * gets -1, and its members search their routes alone. The members leave
 * their old fields first, so that a field they leave is never the one that
 * the new order shares.
 */
static void requestGroupFields(World* world, const Command* command, int32_t* fields) {
    uint32_t members[DEFINITIONS_MAX_MOVEMENT_CLASSES] = {0};
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        /* Flying members fly straight and never share a field. */
        if (index >= 0 &&
            (entityAtIndex(world, (uint32_t)index)->components & COMPONENT_MOVEMENT) &&
            !entityFlies(world, (uint32_t)index)) {
            leaveFlowField(world, (uint32_t)index);
            members[movementClassOf(world, (uint32_t)index)]++;
        }
    }
    uint32_t goalCell =
        gridCellAt(&world->grid, command->targetPosition.x, command->targetPosition.y);
    for (uint32_t movementClass = 0; movementClass < DEFINITIONS_MAX_MOVEMENT_CLASSES;
         movementClass++) {
        fields[movementClass] = -1;
        if (members[movementClass] >= FLOW_FIELD_MIN_GROUP) {
            fields[movementClass] =
                flowFieldsRequest(&world->flowFields, (uint8_t)movementClass, goalCell);
        }
    }
}

/* Returns the slot of the command's entity if it lives and moves, and otherwise minus one. */
static int32_t movingMember(const World* world, const Command* command, uint16_t number) {
    int32_t index = livingIndex(world, command->entities[number]);
    if (index < 0 || !(entityAtIndex(world, (uint32_t)index)->components & COMPONENT_MOVEMENT)) {
        return -1;
    }
    return index;
}

/*
 * The shape of a formation: the middle of the moving members, and the
 * speed of the slowest of them, which every member keeps to.
 */
typedef struct Formation {
    WorldPosition middle;
    Fixed slowestSpeed;
} Formation;

static Formation formationOf(const World* world, const Command* command) {
    int64_t sumX = 0;
    int64_t sumY = 0;
    int64_t count = 0;
    Fixed slowest = FIXED_MAX;
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = movingMember(world, command, number);
        if (index < 0) {
            continue;
        }
        sumX += world->positions[index].x;
        sumY += world->positions[index].y;
        count++;
        Fixed speed = world->definitions.entityTypes[world->entityTypes[index]].movement.speed;
        slowest = speed < slowest ? speed : slowest;
    }
    if (count == 0) {
        return (Formation){0};
    }
    return (Formation){{(Fixed)(sumX / count), (Fixed)(sumY / count), 0}, slowest};
}

/*
 * Returns the goal of a member: in formation, the target moved by the
 * member's offset from the group's middle; otherwise the next place of the
 * square rings around the target.
 */
static WorldPosition memberGoal(const World* world, const Command* command, uint32_t index,
                                uint32_t member, Fixed spacing, const Formation* formation) {
    WorldPosition goal = command->targetPosition;
    if (command->flags & COMMAND_FLAG_FORMATION) {
        goal.x += world->positions[index].x - formation->middle.x;
        goal.y += world->positions[index].y - formation->middle.y;
    } else {
        int32_t stepsX = 0;
        int32_t stepsY = 0;
        groupOffset(member, &stepsX, &stepsY);
        goal.x += fixedMultiply(fixedFromInt(stepsX), spacing);
        goal.y += fixedMultiply(fixedFromInt(stepsY), spacing);
    }
    goal.x = clampInside(goal.x, world->grid.width);
    goal.y = clampInside(goal.y, world->grid.height);
    return goal;
}

/*
 * Gives a member its standing order: an attack move for an armed member
 * when the command asks for one, and the formation's speed limit.
 */
static void setOrder(World* world, const Command* command, uint32_t index, WorldPosition goal,
                     const Formation* formation) {
    bool armed = (entityAtIndex(world, index)->components & COMPONENT_WEAPON) != 0;
    world->orders[index] = (UnitOrder){
        .attackMove = armed && (command->flags & COMMAND_FLAG_ATTACK_MOVE) != 0,
        .attackGoal = goal,
        .speedLimit = (command->flags & COMMAND_FLAG_FORMATION) ? formation->slowestSpeed : 0,
    };
}

static void applyMove(World* world, const Command* command) {
    Fixed spacing = groupSpacing(world, command);
    Formation formation = formationOf(world, command);
    int32_t fields[DEFINITIONS_MAX_MOVEMENT_CLASSES];
    requestGroupFields(world, command, fields);
    uint32_t member = 0;
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = movingMember(world, command, number);
        if (index < 0) {
            continue;
        }
        WorldPosition goal =
            memberGoal(world, command, (uint32_t)index, member++, spacing, &formation);
        setOrder(world, command, (uint32_t)index, goal, &formation);
        /* A move order ends any attack, so the units do not turn back to fight. */
        world->weapons[index].target = HANDLE_NONE;
        world->weapons[index].ordered = false;
        /* A harvester that its player moves stops harvesting until it is told to again. */
        world->harvesters[index].state = HARVESTER_IDLE;
        int32_t field = fields[movementClassOf(world, (uint32_t)index)];
        if (field >= 0) {
            joinFlowField(world, (uint32_t)index, field, goal);
        } else {
            requestRoute(world, (uint32_t)index, goal);
        }
    }
}

static void applyAttack(World* world, const Command* command) {
    int32_t target = livingIndex(world, command->targetEntity);
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        if (index < 0) {
            continue;
        }
        /* An entity whose weapon cannot reach the target's layer ignores the order. */
        uint32_t components = entityAtIndex(world, (uint32_t)index)->components;
        if (!(components & COMPONENT_WEAPON) ||
            !weaponReaches(world, (uint32_t)index, (uint32_t)target)) {
            continue;
        }
        world->weapons[index].target = command->targetEntity;
        world->weapons[index].ordered = true;
        world->orders[index] = (UnitOrder){0};
        if (components & COMPONENT_MOVEMENT) {
            requestRoute(world, (uint32_t)index, world->positions[target]);
        }
    }
}

/*
 * Sends the harvesters among the entities to gather from the field nearest
 * to the target. What they carry stays on board, so a full one unloads
 * first.
 */
static void applyHarvest(World* world, const Command* command) {
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        if (index < 0 ||
            !(entityAtIndex(world, (uint32_t)index)->components & COMPONENT_HARVESTER)) {
            continue;
        }
        world->orders[index] = (UnitOrder){0};
        world->harvesters[index] = (Harvester){
            .state = HARVESTER_SEEKING,
            .cargo = world->harvesters[index].cargo,
            .field = -1,
            .searchPoint = command->targetPosition,
        };
    }
}

static void applyCommand(World* world, const Command* command) {
    switch (command->type) {
    case COMMAND_MOVE:
        applyMove(world, command);
        break;
    case COMMAND_ATTACK:
        applyAttack(world, command);
        break;
    case COMMAND_USE_ABILITY:
        applyHarvest(world, command);
        break;
    default:
        applyBuildCommand(world, command);
        break;
    }
}

bool checkAndApplyCommand(World* world, const Command* command) {
    if (!isWellFormed(world, command) || !playerOwnsEntities(world, command) ||
        !hasTarget(world, command)) {
        return false;
    }
    applyCommand(world, command);
    return true;
}

void applyCommands(World* world) {
    /* The commands check prerequisites against the buildings that stand now. */
    summarizePlayers(world);
    for (uint32_t number = 0; number < world->tickCommandCount; number++) {
        checkAndApplyCommand(world, &world->tickCommands[number]);
    }
}

bool worldApplyCommand(World* world, const Command* command) {
    summarizePlayers(world);
    return checkAndApplyCommand(world, command);
}

#include "simulation/systems.h"

/*
 * The command system checks every command before it applies it, as
 * inputAndCommands.md demands. A command is ignored as a whole when its
 * player, type, flags or target are invalid, or when it names an entity
 * that belongs to another player. A handle that has gone stale, because
 * its entity died after the player selected it, only drops that entity,
 * and so does an entity that lacks the component the command needs.
 */

/* This gap of an eighth of a cell is kept between the goals of a group. */
static const Fixed GROUP_GAP = FIXED_ONE / 8;

static bool isWellFormed(const World* world, const Command* command) {
    bool knownType = command->type == COMMAND_MOVE || command->type == COMMAND_ATTACK;
    return knownType && command->player < world->playerCount && command->flags == 0 &&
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

static bool hasTarget(const World* world, const Command* command) {
    if (command->type == COMMAND_MOVE) {
        return isInsideMap(world, command->targetPosition);
    }
    int32_t target = livingIndex(world, command->targetEntity);
    return target >= 0 && world->owners[target] != command->player &&
           (entityAtIndex(world, (uint32_t)target)->components & COMPONENT_HEALTH);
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
        if (index >= 0 &&
            (entityAtIndex(world, (uint32_t)index)->components & COMPONENT_MOVEMENT)) {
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

static void applyMove(World* world, const Command* command) {
    Fixed spacing = groupSpacing(world, command);
    int32_t fields[DEFINITIONS_MAX_MOVEMENT_CLASSES];
    requestGroupFields(world, command, fields);
    uint32_t member = 0;
    for (uint16_t number = 0; number < command->entityCount; number++) {
        int32_t index = livingIndex(world, command->entities[number]);
        if (index < 0 ||
            !(entityAtIndex(world, (uint32_t)index)->components & COMPONENT_MOVEMENT)) {
            continue;
        }
        int32_t stepsX = 0;
        int32_t stepsY = 0;
        groupOffset(member++, &stepsX, &stepsY);
        WorldPosition goal = command->targetPosition;
        goal.x =
            clampInside(goal.x + fixedMultiply(fixedFromInt(stepsX), spacing), world->grid.width);
        goal.y =
            clampInside(goal.y + fixedMultiply(fixedFromInt(stepsY), spacing), world->grid.height);
        /* A move order ends any attack, so the units do not turn back to fight. */
        world->weapons[index].target = HANDLE_NONE;
        world->weapons[index].ordered = false;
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
        uint32_t components = entityAtIndex(world, (uint32_t)index)->components;
        if (!(components & COMPONENT_WEAPON)) {
            continue;
        }
        world->weapons[index].target = command->targetEntity;
        world->weapons[index].ordered = true;
        if (components & COMPONENT_MOVEMENT) {
            requestRoute(world, (uint32_t)index, world->positions[target]);
        }
    }
}

void applyCommands(World* world) {
    for (uint32_t number = 0; number < world->tickCommandCount; number++) {
        const Command* command = &world->tickCommands[number];
        if (!isWellFormed(world, command) || !playerOwnsEntities(world, command) ||
            !hasTarget(world, command)) {
            continue;
        }
        if (command->type == COMMAND_MOVE) {
            applyMove(world, command);
        } else {
            applyAttack(world, command);
        }
    }
}

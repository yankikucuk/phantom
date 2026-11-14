/*
 * Sends a group of 100 units through the gap of a long wall to a goal on
 * the far side. The order arrives as two commands, of 64 and 36 units,
 * and the units must follow shared flow fields instead of searching a
 * hundred routes. While they march, two buildings narrow the gap, which
 * must make the fields start over. Every unit must arrive, and a second
 * run of the same game must produce the same state hash on every tick.
 */

#include "check.h"
#include "simulation/world.h"
#include "testDefinitions.h"

#include <stdio.h>
#include <string.h>

enum {
    MAP_EDGE = 64,
    GROUP_SIZE = 100,
    BLOCK_WIDTH = 10,
    WALL_X = 30,
    GAP_BOTTOM = 26,
    GAP_TOP = 37,
    GOAL_X = 52,
    GOAL_Y = 32,
    BUILDING_TICK = 90,
    TICK_LIMIT = 3000,
    CLIFF = 1,
};

/* A member of the group counts as arrived within this many cells of the goal. */
static const Fixed ARRIVAL_RADIUS = 7 * FIXED_ONE;

typedef struct Run {
    uint64_t hashes[TICK_LIMIT];
    uint32_t ticks;
    uint32_t mostFlowing;
    bool fieldWasReady;
    bool fieldStartedOver;
} Run;

/* The test definitions with a second terrain class, cliff, that nothing can enter. */
static GameDefinitions groupDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.terrainClassCount = 2;
    strcpy(definitions.terrainClasses[CLIFF].name, "cliff");
    return definitions;
}

/* A wall of cliff two cells thick runs from south to north, with a gap in the middle. */
static void createWorld(World* world) {
    static uint8_t terrain[MAP_EDGE * MAP_EDGE];
    for (uint32_t y = 0; y < MAP_EDGE; y++) {
        for (uint32_t x = 0; x < MAP_EDGE; x++) {
            bool wall = (x == WALL_X || x == WALL_X + 1) && (y < GAP_BOTTOM || y > GAP_TOP);
            terrain[y * MAP_EDGE + x] = wall ? CLIFF : 0;
        }
    }
    GameDefinitions definitions = groupDefinitions();
    CHECK(worldCreate(world, &definitions, MAP_EDGE, MAP_EDGE, terrain, 1, 11));
}

static void spawnGroup(World* world, Handle* group) {
    for (uint32_t number = 0; number < GROUP_SIZE; number++) {
        int32_t x = 4 + (int32_t)(number % BLOCK_WIDTH);
        int32_t y = 27 + (int32_t)(number / BLOCK_WIDTH);
        WorldPosition position = testPosition(x, y);
        position.x += FIXED_ONE / 2;
        position.y += FIXED_ONE / 2;
        group[number] = worldSpawn(world, TEST_DUMMY, 0, position, 0);
        CHECK(!handleIsNone(group[number]));
    }
}

/* Splits the order into commands of at most COMMAND_MAX_ENTITIES units, as the interface does. */
static uint32_t orderGroup(const Handle* group, Command* commands) {
    uint32_t count = 0;
    for (uint32_t first = 0; first < GROUP_SIZE; first += COMMAND_MAX_ENTITIES) {
        Command* command = &commands[count];
        *command = (Command){
            .tick = 1,
            .sequence = count,
            .type = COMMAND_MOVE,
            .targetPosition = testPosition(GOAL_X, GOAL_Y),
        };
        uint32_t remaining = GROUP_SIZE - first;
        command->entityCount =
            (uint16_t)(remaining < COMMAND_MAX_ENTITIES ? remaining : COMMAND_MAX_ENTITIES);
        for (uint16_t number = 0; number < command->entityCount; number++) {
            command->entities[number] = group[first + number];
        }
        count++;
    }
    return count;
}

static void observeFields(const World* world, Run* run) {
    uint32_t flowing = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        flowing += world->movements[index].state == MOVEMENT_FLOWING;
    }
    run->mostFlowing = flowing > run->mostFlowing ? flowing : run->mostFlowing;
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        uint8_t state = world->flowFields.fields[slot].state;
        run->fieldWasReady |= state == FLOW_FIELD_READY;
    }
}

static bool everyoneArrived(const World* world, const Handle* group) {
    WorldPosition goal = testPosition(GOAL_X, GOAL_Y);
    for (uint32_t number = 0; number < GROUP_SIZE; number++) {
        int32_t index = (int32_t)handleIndex(group[number]);
        const WorldPosition* position = &world->positions[index];
        if (world->movements[index].state != MOVEMENT_IDLE ||
            fixedLength(position->x - goal.x, position->y - goal.y) > ARRIVAL_RADIUS) {
            return false;
        }
    }
    return true;
}

/* Two buildings of one cell each narrow the gap, which changes the clusters around it. */
static void narrowGap(World* world) {
    for (int32_t x = WALL_X; x <= WALL_X + 1; x++) {
        WorldPosition position = testPosition(x, GAP_BOTTOM + 3);
        position.x += FIXED_ONE / 2;
        position.y += FIXED_ONE / 2;
        CHECK(!handleIsNone(worldSpawn(world, TEST_TOWER, 0, position, 0)));
    }
}

/*
 * Tells whether the group's field measures a cost for the cell where the
 * first building stands. Before the building, the cell is open ground in
 * the gap; once the field has started over, it cannot be entered.
 */
static bool fieldCoversBuildingCell(const World* world) {
    const FlowField* field = &world->flowFields.fields[0];
    uint32_t cell = gridCell(&world->grid, WALL_X, GAP_BOTTOM + 3);
    return field->state == FLOW_FIELD_READY && field->integration[cell] != ROUTE_NO_PATH;
}

static void playGroup(Run* run) {
    static World world;
    static Handle group[GROUP_SIZE];
    static Command commands[2];
    createWorld(&world);
    spawnGroup(&world, group);
    uint32_t commandCount = orderGroup(group, commands);
    *run = (Run){0};
    while (run->ticks < TICK_LIMIT) {
        bool building = world.tick == BUILDING_TICK;
        if (building) {
            CHECK(fieldCoversBuildingCell(&world));
            narrowGap(&world);
        }
        worldTick(&world, commands, world.tick == 0 ? commandCount : 0);
        if (building) {
            run->fieldStartedOver = world.flowFields.fields[0].state == FLOW_FIELD_READY &&
                                    !fieldCoversBuildingCell(&world);
        }
        run->hashes[run->ticks++] = worldHash(&world);
        observeFields(&world, run);
        if (everyoneArrived(&world, group)) {
            break;
        }
    }
    CHECK(everyoneArrived(&world, group));
    worldDestroy(&world);
}

int main(void) {
    static Run first;
    static Run second;
    playGroup(&first);
    printf("%d units arrived after %u ticks; at most %u followed flow fields at once\n", GROUP_SIZE,
           first.ticks, first.mostFlowing);
    CHECK(first.fieldWasReady && first.mostFlowing >= GROUP_SIZE * 9 / 10);
    CHECK(first.fieldStartedOver);
    playGroup(&second);
    CHECK(first.ticks == second.ticks);
    CHECK(memcmp(first.hashes, second.hashes, sizeof(uint64_t) * first.ticks) == 0);
    return EXIT_SUCCESS;
}

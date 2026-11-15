/*
 * Tests the units that walk while they wait for their route. A field of
 * 192 by 64 cells is split by a wall of rock with a single gap in the
 * north, and 1152 units ordered one by one into a closed box of rock
 * beyond it keep the route planner busy for many ticks. A unit ordered then starts moving at once
 * along a leg toward its goal, stops at the wall, which a leg cannot pass,
 * and still arrives once its own route comes; a unit whose goal lies on
 * its own side walks there before its route is even planned. A world that
 * keeps the old rule, as an older saved game or replay does, leaves the
 * unit standing. A world saved while units walk their legs and restored
 * into another plays on to the same hash on every tick, and a section of
 * the sixth version reads as one played before units walked.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdio.h>
#include <string.h>

enum {
    WIDTH = 192,
    HEIGHT = 64,
    ROCK = 1,
    WALL_LEFT = 96,
    WALL_RIGHT = 97,
    GAP_BOTTOM = 56,
    GAP_TOP = 59,
    /* A box of rock in the east closes in the cells that the crowd is sent to. */
    BOX_LEFT = 150,
    BOX_BOTTOM = 30,
    BOX_EDGE = 11,
    CROWD = 1152,
    CROWD_TICKS = CROWD / WORLD_MAX_COMMANDS_PER_TICK,
    ARRIVAL_LIMIT = 6000,
    REPLAY_TICKS = 600,
};

static uint8_t terrain[WIDTH * HEIGHT];

static GameDefinitions walkingDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.terrainClassCount = 2;
    strcpy(definitions.terrainClasses[ROCK].name, "rock");
    return definitions;
}

/*
 * Builds the wall of rock, which foot soldiers cannot cross but through
 * its gap, and the closed box, whose inside no route reaches, so every
 * route of the crowd searches far and the planner stays busy.
 */
static void paintRock(void) {
    for (uint32_t y = 0; y < HEIGHT; y++) {
        bool gap = y >= GAP_BOTTOM && y <= GAP_TOP;
        for (uint32_t x = WALL_LEFT; x <= WALL_RIGHT && !gap; x++) {
            terrain[y * WIDTH + x] = ROCK;
        }
    }
    for (uint32_t y = BOX_BOTTOM; y < BOX_BOTTOM + BOX_EDGE; y++) {
        for (uint32_t x = BOX_LEFT; x < BOX_LEFT + BOX_EDGE; x++) {
            bool ring = y == BOX_BOTTOM || y == BOX_BOTTOM + BOX_EDGE - 1 || x == BOX_LEFT ||
                        x == BOX_LEFT + BOX_EDGE - 1;
            terrain[y * WIDTH + x] = ring ? ROCK : 0;
        }
    }
}

static WorldPosition cellMiddle(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}

static Command moveOne(const World* world, Handle unit, WorldPosition goal, uint32_t sequence) {
    Command command = {
        .tick = world->tick + 1,
        .sequence = sequence,
        .type = COMMAND_MOVE,
        .targetPosition = goal,
        .entityCount = 1,
    };
    command.entities[0] = unit;
    return command;
}

/*
 * The stage: the crowd on the west side, each unit later sent alone to a
 * cell on the east side, and the two units that the tests watch.
 */
typedef struct Stage {
    World world;
    Handle crowd[CROWD];
    Handle blocked;
    Handle open;
} Stage;

static WorldPosition blockedGoal(void) {
    return cellMiddle(170, 8);
}

static WorldPosition openGoal(void) {
    return cellMiddle(72, 30);
}

/*
 * Creates the world and orders the crowd over the first ticks, sixty-four
 * units a tick, so the queue is long when the watched units get theirs.
 * The crowd stands in a block in the west, two cells apart.
 */
static void createStage(Stage* stage, bool waitingUnitsWalk) {
    GameDefinitions definitions = walkingDefinitions();
    CHECK(worldCreate(&stage->world, &definitions, WIDTH, HEIGHT, terrain, 1, 9));
    World* world = &stage->world;
    world->waitingUnitsWalk = waitingUnitsWalk;
    for (uint32_t number = 0; number < CROWD; number++) {
        int32_t x = 2 + (int32_t)(number % 40) * 2;
        int32_t y = 2 + (int32_t)(number / 40) * 2;
        stage->crowd[number] = worldSpawn(world, TEST_DUMMY, 0, cellMiddle(x, y), 0);
        CHECK(!handleIsNone(stage->crowd[number]));
    }
    stage->blocked = worldSpawn(world, TEST_DUMMY, 0, cellMiddle(84, 8), 0);
    stage->open = worldSpawn(world, TEST_DUMMY, 0, cellMiddle(84, 30), 0);
    Command commands[WORLD_MAX_COMMANDS_PER_TICK];
    for (uint32_t tick = 0; tick < CROWD_TICKS; tick++) {
        for (uint32_t slot = 0; slot < WORLD_MAX_COMMANDS_PER_TICK; slot++) {
            uint32_t number = tick * WORLD_MAX_COMMANDS_PER_TICK + slot;
            WorldPosition goal = cellMiddle(BOX_LEFT + 1 + (int32_t)(number % 9),
                                            BOX_BOTTOM + 1 + (int32_t)(number % 7));
            commands[slot] = moveOne(world, stage->crowd[number], goal, slot);
        }
        worldTick(world, commands, WORLD_MAX_COMMANDS_PER_TICK);
    }
    Command watched[2] = {moveOne(world, stage->blocked, blockedGoal(), 0),
                          moveOne(world, stage->open, openGoal(), 1)};
    worldTick(world, watched, 2);
}

static const Movement* movementOf(const World* world, Handle unit) {
    CHECK(worldEntity(world, unit) != NULL);
    return &world->movements[handleIndex(unit)];
}

static Fixed distanceTo(const World* world, Handle unit, WorldPosition goal) {
    WorldPosition position = world->positions[handleIndex(unit)];
    return fixedLength(goal.x - position.x, goal.y - position.y);
}

/*
 * Notes the tick on which the unit first stands still and checks that it
 * stood within reach of its goal then. Idle units are pushed aside by the
 * crowd later, so only that moment counts.
 */
static void noteArrival(const World* world, Handle unit, WorldPosition goal, uint32_t* tick) {
    if (*tick == 0 && movementOf(world, unit)->state == MOVEMENT_IDLE) {
        *tick = world->tick;
        CHECK(distanceTo(world, unit, goal) < 2 * FIXED_ONE);
    }
}

/*
 * The planner is busy, so both watched units wait; they walk at once all
 * the same. The blocked one stops at the wall and waits in place, and both
 * arrive, the open one before its route was planned.
 */
static void testWaitingUnitsWalk(void) {
    static Stage stage;
    createStage(&stage, true);
    World* world = &stage.world;
    uint32_t ordered = world->tick;
    CHECK(world->routeRequestCount > CROWD / 2);
    const Movement* blocked = movementOf(world, stage.blocked);
    CHECK(blocked->state == MOVEMENT_WAITING && blocked->routeRequested);
    CHECK(blocked->waypointCount > 0);
    WorldPosition start = world->positions[handleIndex(stage.blocked)];
    for (uint32_t tick = 0; tick < 15; tick++) {
        worldTick(world, NULL, 0);
    }
    blocked = movementOf(world, stage.blocked);
    CHECK(blocked->state == MOVEMENT_WAITING);
    CHECK(world->positions[handleIndex(stage.blocked)].x > start.x + FIXED_ONE / 2);
    bool stoodAtTheWall = false;
    bool openArrivedWaiting = false;
    uint32_t planned = 0;
    uint32_t arrived = 0;
    uint32_t openArrived = 0;
    while (arrived == 0 || openArrived == 0) {
        worldTick(world, NULL, 0);
        CHECK(world->tick < ARRIVAL_LIMIT);
        blocked = movementOf(world, stage.blocked);
        stoodAtTheWall |= blocked->waitsInPlace && world->positions[handleIndex(stage.blocked)].x >
                                                       fixedFromInt(WALL_LEFT - 3);
        if (planned == 0 && blocked->state != MOVEMENT_WAITING) {
            planned = world->tick;
        }
        const Movement* open = movementOf(world, stage.open);
        openArrivedWaiting |= open->state == MOVEMENT_WAITING &&
                              distanceTo(world, stage.open, openGoal()) < FIXED_ONE;
        noteArrival(world, stage.blocked, blockedGoal(), &arrived);
        noteArrival(world, stage.open, openGoal(), &openArrived);
    }
    printf("ordered on tick %u, route planned on tick %u, arrived on tick %u\n", ordered, planned,
           arrived);
    CHECK(stoodAtTheWall && openArrivedWaiting && planned > ordered + 30);
    worldDestroy(world);
}

/* A world of the old rule leaves a waiting unit where it stands, as games before it played. */
static void testOldRuleStands(void) {
    static Stage stage;
    createStage(&stage, false);
    World* world = &stage.world;
    WorldPosition start = world->positions[handleIndex(stage.blocked)];
    for (uint32_t tick = 0; tick < 30; tick++) {
        worldTick(world, NULL, 0);
    }
    const Movement* blocked = movementOf(world, stage.blocked);
    CHECK(blocked->state == MOVEMENT_WAITING && blocked->waypointCount == 0);
    CHECK(world->positions[handleIndex(stage.blocked)].x == start.x);
    worldDestroy(world);
}

static bool restoreBytes(World* world, uint32_t version, const uint8_t* bytes, size_t size) {
    ByteReader reader = byteReaderOf(bytes, size);
    return worldRestore(world, version, &reader);
}

/* Counts the units that walk a leg while they wait. */
static uint32_t walkingLegs(const World* world) {
    uint32_t walking = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const Movement* movement = &world->movements[index];
        walking += movement->state == MOVEMENT_WAITING && movement->waypointCount > 0;
    }
    return walking;
}

/*
 * A world saved while units walk their legs, restored into a second world,
 * saves the same bytes and plays on to the same hash on every tick; the
 * same section without its last block reads as the sixth version, in which
 * waiting units stood.
 */
static void testSaveWhileWalking(void) {
    static Stage stage;
    createStage(&stage, true);
    World* world = &stage.world;
    worldTick(world, NULL, 0);
    CHECK(walkingLegs(world) > 0);
    ByteWriter saved = {0};
    worldSave(world, &saved);
    CHECK(!saved.failed);
    size_t living = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        living += worldEntity(world, poolHandleAt(&world->entities, index)) != NULL;
    }
    static World restored;
    GameDefinitions definitions = walkingDefinitions();
    CHECK(worldCreate(&restored, &definitions, WIDTH, HEIGHT, terrain, 1, 9));
    CHECK(restoreBytes(&restored, WORLD_STATE_VERSION, saved.bytes, saved.size));
    CHECK(restored.waitingUnitsWalk && walkingLegs(&restored) == walkingLegs(world));
    ByteWriter again = {0};
    worldSave(&restored, &again);
    CHECK(again.size == saved.size && memcmp(again.bytes, saved.bytes, saved.size) == 0);
    byteWriterRelease(&again);
    bool same = true;
    for (uint32_t tick = 0; tick < REPLAY_TICKS && same; tick++) {
        worldTick(world, NULL, 0);
        worldTick(&restored, NULL, 0);
        same = worldHash(world) == worldHash(&restored);
    }
    CHECK(same);

    /* The block of the seventh version holds the rule and a byte for every living entity. */
    size_t olderSize = saved.size - 1 - living;
    static World older;
    CHECK(worldCreate(&older, &definitions, WIDTH, HEIGHT, terrain, 1, 9));
    CHECK(restoreBytes(&older, 6, saved.bytes, olderSize));
    CHECK(!older.waitingUnitsWalk);
    CHECK(!restoreBytes(&older, WORLD_STATE_VERSION, saved.bytes, olderSize));
    byteWriterRelease(&saved);
    worldDestroy(&older);
    worldDestroy(&restored);
    worldDestroy(world);
}

int main(void) {
    paintRock();
    testWaitingUnitsWalk();
    testOldRuleStands();
    testSaveWhileWalking();
    return EXIT_SUCCESS;
}

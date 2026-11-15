/*
 * Tests the standing orders of move commands: an attack move that stops to
 * fight what it meets and then heads on, a plain move that drives past, a
 * formation that keeps its shape at the pace of its slowest member, and a
 * saved game that keeps the orders of its units.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <stdlib.h>

enum {
    FIELD_EDGE = 24,
    /* A dummy twice as fast as the others, which a formation holds back. */
    RUNNER = 4,
};

static GameDefinitions orderDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.entityTypeCount = 5;
    definitions.entityTypes[RUNNER] = definitions.entityTypes[TEST_DUMMY];
    strcpy(definitions.entityTypes[RUNNER].name, "runner");
    definitions.entityTypes[RUNNER].movement.speed *= 2;
    return definitions;
}

static World* createField(void) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    World* world = malloc(sizeof *world);
    CHECK(world != NULL);
    GameDefinitions definitions = orderDefinitions();
    CHECK(worldCreate(world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 5));
    return world;
}

static void destroyField(World* world) {
    worldDestroy(world);
    free(world);
}

static WorldPosition cellMiddle(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}

static Command moveCommand(uint16_t flags, WorldPosition target) {
    return (Command){
        .tick = 1, .type = COMMAND_MOVE, .player = 0, .flags = flags, .targetPosition = target};
}

static void addEntity(Command* command, Handle entity) {
    command->entities[command->entityCount++] = entity;
}

static Fixed healthOf(const World* world, Handle entity) {
    return worldEntity(world, entity) != NULL ? world->healths[handleIndex(entity)] : 0;
}

/*
 * A shooter on an attack move meets an enemy beside its way, stops, kills
 * it and drives on to its goal, where the attack move ends. On a plain
 * move it drives past and leaves the enemy alone.
 */
static void testAttackMoveFightsOnTheWay(void) {
    for (int plain = 0; plain <= 1; plain++) {
        World* world = createField();
        Handle shooter = worldSpawn(world, TEST_SHOOTER, 0, cellMiddle(2, 10), 0);
        Handle enemy = worldSpawn(world, TEST_DUMMY, 1, cellMiddle(11, 12), 0);
        WorldPosition goal = cellMiddle(20, 10);
        Command command = moveCommand(plain ? 0 : COMMAND_FLAG_ATTACK_MOVE, goal);
        addEntity(&command, shooter);
        worldTick(world, &command, 1);
        CHECK(world->orders[handleIndex(shooter)].attackMove == !plain);
        bool stoppedToFight = false;
        for (uint32_t tick = 0; tick < 600; tick++) {
            worldTick(world, NULL, 0);
            WorldPosition now = world->positions[handleIndex(shooter)];
            bool farFromGoal = fixedLength(now.x - goal.x, now.y - goal.y) > 4 * FIXED_ONE;
            stoppedToFight |=
                world->movements[handleIndex(shooter)].state == MOVEMENT_IDLE && farFromGoal;
        }
        WorldPosition arrived = world->positions[handleIndex(shooter)];
        CHECK(fixedLength(arrived.x - goal.x, arrived.y - goal.y) < FIXED_ONE);
        CHECK(!world->orders[handleIndex(shooter)].attackMove);
        if (plain) {
            CHECK(!stoppedToFight && healthOf(world, enemy) == 40 * FIXED_ONE);
        } else {
            CHECK(stoppedToFight && worldEntity(world, enemy) == NULL);
        }
        destroyField(world);
    }
}

/*
 * A formation of a runner between two slower dummies moves with the
 * dummies' pace and arrives with every member at the target plus its
 * offset from the group's middle.
 */
static void testFormationKeepsItsShape(void) {
    World* world = createField();
    Handle members[3] = {
        worldSpawn(world, TEST_DUMMY, 0, cellMiddle(3, 4), 0),
        worldSpawn(world, RUNNER, 0, cellMiddle(5, 4), 0),
        worldSpawn(world, TEST_DUMMY, 0, cellMiddle(7, 4), 0),
    };
    Command command = moveCommand(COMMAND_FLAG_FORMATION, cellMiddle(5, 16));
    for (uint32_t number = 0; number < 3; number++) {
        addEntity(&command, members[number]);
    }
    worldTick(world, &command, 1);
    Fixed slowest = world->definitions.entityTypes[TEST_DUMMY].movement.speed;
    CHECK(world->orders[handleIndex(members[1])].speedLimit == slowest);
    Fixed runnerBefore = world->positions[handleIndex(members[1])].y;
    for (uint32_t tick = 0; tick < 400; tick++) {
        worldTick(world, NULL, 0);
        Fixed runnerNow = world->positions[handleIndex(members[1])].y;
        CHECK(runnerNow - runnerBefore <= slowest);
        runnerBefore = runnerNow;
    }
    for (uint32_t number = 0; number < 3; number++) {
        WorldPosition arrived = world->positions[handleIndex(members[number])];
        WorldPosition wanted = cellMiddle(3 + 2 * (int32_t)number, 16);
        CHECK(fixedLength(arrived.x - wanted.x, arrived.y - wanted.y) < FIXED_ONE / 2);
        CHECK(world->orders[handleIndex(members[number])].speedLimit == 0);
    }
    destroyField(world);
}

/*
 * A world saved during an attack move restores with the order, and the
 * restored world plays on exactly like the saved one.
 */
static void testOrdersAreSaved(void) {
    World* world = createField();
    Handle shooter = worldSpawn(world, TEST_SHOOTER, 0, cellMiddle(2, 10), 0);
    worldSpawn(world, TEST_DUMMY, 1, cellMiddle(11, 12), 0);
    Command command = moveCommand(COMMAND_FLAG_ATTACK_MOVE, cellMiddle(20, 10));
    addEntity(&command, shooter);
    worldTick(world, &command, 1);
    for (uint32_t tick = 0; tick < 40; tick++) {
        worldTick(world, NULL, 0);
    }
    ByteWriter saved = {0};
    worldSave(world, &saved);
    CHECK(!saved.failed);
    World* copy = createField();
    ByteReader reader = byteReaderOf(saved.bytes, saved.size);
    CHECK(worldRestore(copy, WORLD_STATE_VERSION, &reader));
    byteWriterRelease(&saved);
    CHECK(copy->orders[handleIndex(shooter)].attackMove);
    CHECK(worldHash(copy) == worldHash(world));
    for (uint32_t tick = 0; tick < 300; tick++) {
        worldTick(world, NULL, 0);
        worldTick(copy, NULL, 0);
    }
    CHECK(worldHash(copy) == worldHash(world));
    destroyField(copy);
    destroyField(world);
}

int main(void) {
    testAttackMoveFightsOnTheWay();
    testFormationKeepsItsShape();
    testOrdersAreSaved();
    return EXIT_SUCCESS;
}

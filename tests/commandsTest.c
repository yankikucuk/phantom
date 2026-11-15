/*
 * Tests the binary form of commands, the order in which the queue hands
 * them out, and the checks with which the simulation ignores invalid
 * commands.
 */

#include "check.h"
#include "strategy/simulation/world.h"
#include "testDefinitions.h"

#include <string.h>

enum {
    FIELD_EDGE = 16,
};

static Command moveCommand(uint8_t player, uint32_t sequence, int32_t x, int32_t y) {
    return (Command){
        .tick = 1,
        .sequence = sequence,
        .type = COMMAND_MOVE,
        .player = player,
        .targetPosition = testPosition(x, y),
    };
}

static void testBinaryForm(void) {
    Command command = moveCommand(3, 77, 5, -6);
    command.tick = 123456;
    command.parameter = 0x1234;
    command.targetEntity = handleMake(9, 2);
    command.targetPosition.z = -1;
    command.entityCount = 3;
    for (uint16_t index = 0; index < 3; index++) {
        command.entities[index] = handleMake(index + 1, 1);
    }
    uint8_t bytes[COMMAND_MAX_ENCODED_SIZE];
    size_t size = commandEncode(&command, bytes);
    CHECK(size == COMMAND_HEADER_SIZE + 3 * 4);
    /* The tick is stored little-endian, right after the type, player, flags and parameter. */
    CHECK(bytes[6] == 0x40 && bytes[7] == 0xe2 && bytes[8] == 0x01 && bytes[9] == 0x00);
    CHECK(bytes[4] == 0x34 && bytes[5] == 0x12);

    Command decoded;
    CHECK(commandDecode(bytes, size, &decoded) == size);
    CHECK(decoded.tick == command.tick && decoded.sequence == 77 && decoded.player == 3);
    CHECK(decoded.type == COMMAND_MOVE && decoded.flags == 0 && decoded.parameter == 0x1234);
    CHECK(handleEquals(decoded.targetEntity, command.targetEntity));
    CHECK(decoded.targetPosition.x == command.targetPosition.x);
    CHECK(decoded.targetPosition.y == command.targetPosition.y);
    CHECK(decoded.targetPosition.z == -1);
    CHECK(decoded.entityCount == 3 && handleEquals(decoded.entities[2], handleMake(3, 1)));

    CHECK(commandDecode(bytes, size - 1, &decoded) == 0);
    CHECK(commandDecode(bytes, 10, &decoded) == 0);
    bytes[30] = COMMAND_MAX_ENTITIES + 1;
    CHECK(commandDecode(bytes, sizeof bytes, &decoded) == 0);
}

static void testQueueOrder(void) {
    static CommandQueue queue;
    queue.count = 0;
    Command later = moveCommand(0, 1, 0, 0);
    later.tick = 5;
    CHECK(commandQueuePush(&queue, &later));
    Command playerOneFirst = moveCommand(1, 0, 0, 0);
    Command playerZeroLate = moveCommand(0, 9, 0, 0);
    Command playerZeroEarly = moveCommand(0, 4, 0, 0);
    CHECK(commandQueuePush(&queue, &playerOneFirst));
    CHECK(commandQueuePush(&queue, &playerZeroLate));
    CHECK(commandQueuePush(&queue, &playerZeroEarly));

    Command taken[8];
    CHECK(commandQueueTake(&queue, 1, taken, 2) == 2);
    CHECK(taken[0].player == 0 && taken[0].sequence == 4);
    CHECK(taken[1].player == 0 && taken[1].sequence == 9);
    /* The command that did not fit is due on the next tick as well. */
    CHECK(commandQueueTake(&queue, 2, taken, 8) == 1);
    CHECK(taken[0].player == 1);
    CHECK(commandQueueTake(&queue, 4, taken, 8) == 0);
    CHECK(commandQueueTake(&queue, 5, taken, 8) == 1 && taken[0].tick == 5);
    CHECK(queue.count == 0);

    for (uint32_t index = 0; index < COMMAND_QUEUE_CAPACITY; index++) {
        CHECK(commandQueuePush(&queue, &later));
    }
    CHECK(!commandQueuePush(&queue, &later));
}

typedef struct Scene {
    World world;
    Handle ownUnit;
    Handle otherUnit;
} Scene;

static void createScene(Scene* scene) {
    static uint8_t terrain[FIELD_EDGE * FIELD_EDGE];
    GameDefinitions definitions = testDefinitions();
    CHECK(worldCreate(&scene->world, &definitions, FIELD_EDGE, FIELD_EDGE, terrain, 2, 3));
    /* The units stand far apart, so nothing fights unless it is told to. */
    scene->ownUnit = worldSpawn(&scene->world, TEST_DUMMY, 0, testPosition(2, 2), 0);
    scene->otherUnit = worldSpawn(&scene->world, TEST_SHOOTER, 1, testPosition(13, 13), 0);
}

/* Applies a command to one scene and nothing to another, and tells whether they still match. */
static bool isIgnored(const Command* command) {
    Scene withCommand;
    Scene without;
    createScene(&withCommand);
    createScene(&without);
    worldTick(&withCommand.world, command, 1);
    worldTick(&without.world, NULL, 0);
    bool ignored = worldHash(&withCommand.world) == worldHash(&without.world);
    worldDestroy(&withCommand.world);
    worldDestroy(&without.world);
    return ignored;
}

static void testValidation(void) {
    Scene scene;
    createScene(&scene);
    Command valid = moveCommand(0, 0, 8, 8);
    valid.entityCount = 1;
    valid.entities[0] = scene.ownUnit;
    worldDestroy(&scene.world);
    CHECK(!isIgnored(&valid));

    Command foreignUnit = valid;
    foreignUnit.entities[foreignUnit.entityCount++] = scene.otherUnit;
    CHECK(isIgnored(&foreignUnit));

    Command unknownPlayer = valid;
    unknownPlayer.player = 2;
    CHECK(isIgnored(&unknownPlayer));

    Command unknownType = valid;
    unknownType.type = 99;
    CHECK(isIgnored(&unknownType));

    /* A move takes the flags of attack moves and formations, and no others. */
    Command withFlags = valid;
    withFlags.flags = COMMAND_FLAG_ATTACK_MOVE | COMMAND_FLAG_FORMATION;
    CHECK(!isIgnored(&withFlags));
    withFlags.flags = 1 << 2;
    CHECK(isIgnored(&withFlags));
    Command flaggedRally = valid;
    flaggedRally.type = COMMAND_RALLY;
    flaggedRally.flags = COMMAND_FLAG_ATTACK_MOVE;
    CHECK(isIgnored(&flaggedRally));

    Command outsideMap = valid;
    outsideMap.targetPosition = testPosition(FIELD_EDGE, 3);
    CHECK(isIgnored(&outsideMap));

    Command noEntities = valid;
    noEntities.entityCount = 0;
    CHECK(isIgnored(&noEntities));

    /* A dummy has no weapon, so its attack does nothing, and nobody attacks its own side. */
    Command unarmedAttack = valid;
    unarmedAttack.type = COMMAND_ATTACK;
    unarmedAttack.targetEntity = scene.otherUnit;
    CHECK(isIgnored(&unarmedAttack));
    Command ownTarget = {.tick = 1, .type = COMMAND_ATTACK, .player = 1, .entityCount = 1};
    ownTarget.entities[0] = scene.otherUnit;
    ownTarget.targetEntity = scene.otherUnit;
    CHECK(isIgnored(&ownTarget));

    /* A stale handle only drops that entity, and the rest of the command still applies. */
    Command staleAndValid = valid;
    staleAndValid.entities[0] = handleMake(handleIndex(scene.ownUnit), 7);
    staleAndValid.entities[1] = scene.ownUnit;
    staleAndValid.entityCount = 2;
    CHECK(!isIgnored(&staleAndValid));
    staleAndValid.entityCount = 1;
    CHECK(isIgnored(&staleAndValid));
}

/* A valid move command brings the unit to its goal. */
static void testMoveArrives(void) {
    Scene scene;
    createScene(&scene);
    Command move = moveCommand(0, 0, 9, 5);
    move.entityCount = 1;
    move.entities[0] = scene.ownUnit;
    worldTick(&scene.world, &move, 1);
    while (scene.world.tick < 300) {
        worldTick(&scene.world, NULL, 0);
    }
    WorldPosition position = scene.world.positions[handleIndex(scene.ownUnit)];
    CHECK(position.x == fixedFromInt(9) && position.y == fixedFromInt(5));
    CHECK(scene.world.movements[handleIndex(scene.ownUnit)].state == MOVEMENT_IDLE);
    worldDestroy(&scene.world);
}

int main(void) {
    testBinaryForm();
    testQueueOrder();
    testValidation();
    testMoveArrives();
    return EXIT_SUCCESS;
}

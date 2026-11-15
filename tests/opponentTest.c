/*
 * Runs small opponent scripts against the test map and covers the Lua
 * interface of computer opponents: what a script sees of its own player
 * and of the enemy, the questions answered in C, and the orders that become
 * commands for the next tick, but only for the player's own entities and
 * never more than a thought may give. A script that never ends, makes a
 * floating-point number or fails is stopped and counted, the opponent
 * thinks only on its own ticks, and opponent.state survives a save.
 */

#include "strategy/opponent/opponent.h"
#include "check.h"
#include "scriptedGame.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    RED = 1,
    /* Red thinks on the ticks whose remainder by fifteen is its player number from zero. */
    RED_TICK = 1,
};

/* Starts the crossing; the questions about every enemy need the fog of war off. */
static Match* startCrossing(bool fogOfWar) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER,
                              .mapName = "crossing",
                              .seed = 3,
                              .fogDisabled = !fogOfWar};
    CHECK(matchStart(match, &settings));
    return match;
}

static Opponent* createRed(const Match* match, const char* source) {
    char error[256];
    Opponent* opponent =
        opponentCreate(&match->world, RED, OPPONENT_HARD, "=test", source, 9, error, sizeof error);
    if (opponent == NULL) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(opponent != NULL);
    return opponent;
}

/* Lets the opponent think once on its own tick and returns the commands it gave. */
static uint32_t thinkOnce(Match* match, Opponent* opponent, Command* commands) {
    while (match->world.tick % 15 != RED_TICK) {
        matchStep(match);
    }
    return opponentThink(opponent, commands, OPPONENT_MAX_COMMANDS);
}

/* The script checks what it sees itself and raises an error when something is wrong. */
static const char* const QUESTIONS =
    "function opponent.onThink()\n"
    "  assert(opponent.player == 2 and opponent.difficulty == 'hard')\n"
    "  assert(opponent.ticksPerSecond == 30 and opponent.tick() % 15 == 1)\n"
    "  local width, height = world.mapSize()\n"
    "  assert(width == 48 and height == 32)\n"
    "  local mine, enemies = world.myUnits(), world.enemies()\n"
    "  assert(#mine == 17 and #enemies == 17)\n"
    "  for _, unit in ipairs(mine) do assert(unit.owner == 2 and unit.moving ~= nil) end\n"
    "  for _, unit in ipairs(enemies) do assert(unit.owner == 1 and unit.moving == nil) end\n"
    "  assert(world.unit(enemies[1].id).id == enemies[1].id)\n"
    "  assert(world.unit(123456789) == nil)\n"
    "  local tank = world.typeInfo('tank')\n"
    "  assert(tank.armed and tank.moves and not tank.building and tank.cost.ore == 800)\n"
    "  assert(tank.producedBy[1] == 'vehicleFactory' and tank.requires[1] == 'barracks')\n"
    "  assert(world.typeInfo('powerPlant').power == 100)\n"
    "  assert(world.resources().ore == 5000)\n"
    "  local made, used = world.power()\n"
    "  assert(made == 50 and used == 50)\n"
    "  local factories = world.factories()\n"
    "  assert(#factories == 1 and factories[1].type == 'constructionYard')\n"
    "  assert(world.canProduce('powerPlant') and not world.canProduce('barracks'))\n"
    "  local x, y = world.findPlacement('powerPlant', 42, 5, 14)\n"
    "  assert(x ~= nil and y ~= nil)\n"
    "  local rx, ry, amount = world.nearestResource(0, 0, 'ore')\n"
    "  assert(rx <= 6 and ry <= 6 and amount > 0)\n"
    "  assert(world.threat(38, 16, 2) == 0 and world.threat(10, 16, 2) > 0)\n"
    "  assert(world.routeDistance('rifleman', 38, 15, 10, 15) >= 28)\n"
    "  assert(world.routeDistance('rifleman', 38, 15, 23, 26) == nil)\n"
    "  assert(not pcall(world.typeInfo, 'dragon'))\n"
    "  assert(not pcall(world.findPlacement, 'powerPlant', 99, 5))\n"
    "end\n";

static void testQuestions(Match* match) {
    Opponent* opponent = createRed(match, QUESTIONS);
    Command commands[OPPONENT_MAX_COMMANDS];
    CHECK(thinkOnce(match, opponent, commands) == 0);
    if (opponentErrorCount(opponent) > 0) {
        fprintf(stderr, "%s\n", opponentLastError(opponent));
    }
    CHECK(opponentErrorCount(opponent) == 0);
    opponentDestroy(opponent);
}

/* Orders become commands for the next tick; orders for blue's units are left out. */
static const char* const ORDERS =
    "function opponent.onThink()\n"
    "  assert(world.produce('powerPlant'))\n"
    "  assert(not world.produce('barracks'))\n"
    "  assert(not world.place('powerPlant', 40, 4))\n"
    "  local mine, enemies = world.myUnits(), world.enemies()\n"
    "  local riflemen = {}\n"
    "  for _, unit in ipairs(mine) do\n"
    "    if unit.type == 'rifleman' then riflemen[#riflemen + 1] = unit.id end\n"
    "  end\n"
    "  riflemen[#riflemen + 1] = enemies[2].id\n"
    "  world.move(riflemen, 30, 16)\n"
    "  world.attack(riflemen, enemies[1].id)\n"
    "  world.attackMove(riflemen, 32, 18)\n"
    "  world.move({ enemies[2].id }, 1, 1)\n"
    "  world.sell(enemies[1].id)\n"
    "end\n";

static void testOrders(Match* match) {
    Opponent* opponent = createRed(match, ORDERS);
    Command commands[OPPONENT_MAX_COMMANDS];
    uint32_t count = thinkOnce(match, opponent, commands);
    CHECK(opponentErrorCount(opponent) == 0);
    CHECK(count == 4);
    CHECK(commands[0].type == COMMAND_PRODUCE && commands[0].entityCount == 1);
    CHECK(commands[1].type == COMMAND_MOVE && commands[1].entityCount == 8);
    CHECK(commands[1].flags == 0);
    CHECK(commands[2].type == COMMAND_ATTACK && commands[2].entityCount == 8);
    CHECK(commands[3].type == COMMAND_MOVE && commands[3].flags == COMMAND_FLAG_ATTACK_MOVE);
    CHECK(commands[3].targetPosition.y == fixedFromInt(18) + FIXED_ONE / 2);
    for (uint32_t number = 0; number < count; number++) {
        CHECK(commands[number].player == RED && commands[number].tick == match->world.tick + 1);
        CHECK(commands[number].sequence == number);
        for (uint32_t entity = 0; entity < commands[number].entityCount; entity++) {
            CHECK(match->world.owners[handleIndex(commands[number].entities[entity])] == RED);
        }
    }
    CHECK(commands[1].targetPosition.x == fixedFromInt(30) + FIXED_ONE / 2);
    opponentDestroy(opponent);
}

/* A thought gives at most its share of commands, and the rest are dropped. */
static const char* const FLOOD = "function opponent.onThink()\n"
                                 "  for number = 1, 100 do world.produce('powerPlant') end\n"
                                 "end\n";

/* The opponent thinks every half second, on its own ticks only. */
static void testCadenceAndLimit(Match* match) {
    Opponent* opponent = createRed(match, FLOOD);
    Command commands[OPPONENT_MAX_COMMANDS];
    CHECK(thinkOnce(match, opponent, commands) == OPPONENT_MAX_COMMANDS);
    matchStep(match);
    CHECK(opponentThink(opponent, commands, OPPONENT_MAX_COMMANDS) == 0);
    CHECK(thinkOnce(match, opponent, commands) == OPPONENT_MAX_COMMANDS);
    CHECK(commands[0].sequence == OPPONENT_MAX_COMMANDS);
    opponentDestroy(opponent);
}

/* Failing handlers are stopped and counted, and the next thought runs again. */
static void testFailures(Match* match) {
    const char* sources[] = {
        "function opponent.onThink() while true do end end",
        "function opponent.onThink() local half = 1 / 2 end",
        "function opponent.onThink() error('broken') end",
        "function opponent.onThink() world.attack({}, 'nobody') end",
    };
    for (size_t number = 0; number < sizeof sources / sizeof sources[0]; number++) {
        Opponent* opponent = createRed(match, sources[number]);
        Command commands[OPPONENT_MAX_COMMANDS];
        thinkOnce(match, opponent, commands);
        matchStep(match);
        thinkOnce(match, opponent, commands);
        CHECK(opponentErrorCount(opponent) == 2);
        opponentDestroy(opponent);
    }
    char error[256];
    CHECK(opponentCreate(&match->world, RED, OPPONENT_EASY, "=broken", "this is not lua", 1, error,
                         sizeof error) == NULL);
}

static const char* const KEEPER =
    "function opponent.onStart()\n"
    "  opponent.state = { name = 'keeper', count = 0, nested = { [3] = true, list = { 1, 2 } } }\n"
    "  assert(not pcall(opponent.random, -9223372036854775807 - 1, 9223372036854775807))\n"
    "end\n"
    "function opponent.onThink()\n"
    "  opponent.state.count = opponent.state.count + opponent.random(1, 6)\n"
    "end\n";

/*
 * A restored opponent holds the same state and draws the same random
 * numbers; a range so wide that its span overflows is refused.
 */
static void testSaveAndRestore(Match* match) {
    Opponent* original = createRed(match, KEEPER);
    Command commands[OPPONENT_MAX_COMMANDS];
    CHECK(opponentStart(original, commands, OPPONENT_MAX_COMMANDS) == 0);
    CHECK(opponentErrorCount(original) == 0);
    thinkOnce(match, original, commands);
    ByteWriter saved = {0};
    char error[256];
    CHECK(opponentSave(original, &saved, error, sizeof error));

    Opponent* restored = createRed(match, KEEPER);
    CHECK(opponentRestore(restored, saved.bytes, saved.size, error, sizeof error));
    matchStep(match);
    thinkOnce(match, original, commands);
    thinkOnce(match, restored, commands);
    ByteWriter first = {0};
    ByteWriter second = {0};
    CHECK(opponentSave(original, &first, error, sizeof error));
    CHECK(opponentSave(restored, &second, error, sizeof error));
    CHECK(first.size == second.size && memcmp(first.bytes, second.bytes, first.size) == 0);
    CHECK(!opponentRestore(restored, saved.bytes, saved.size - 1, error, sizeof error));
    byteWriterRelease(&first);
    byteWriterRelease(&second);
    byteWriterRelease(&saved);
    opponentDestroy(restored);
    opponentDestroy(original);

    Opponent* unsaveable =
        createRed(match, "function opponent.onStart() opponent.state.f = print end");
    opponentStart(unsaveable, commands, OPPONENT_MAX_COMMANDS);
    ByteWriter refused = {0};
    CHECK(!opponentSave(unsaveable, &refused, error, sizeof error));
    byteWriterRelease(&refused);
    opponentDestroy(unsaveable);
}

/*
 * Under the fog of war red sees only the enemies near its own units, has
 * explored its own corner but not blue's, and cannot ask about an enemy it
 * does not see. A cell 2^32 columns beyond one it sees lies off the map,
 * so it is neither seen nor explored.
 */
static const char* const FOGGY_QUESTIONS =
    "function opponent.onThink()\n"
    "  local enemies = world.enemies()\n"
    "  assert(#enemies < 17)\n"
    "  local mine = world.myUnits()\n"
    "  assert(world.explored(mine[1].x, mine[1].y) and world.seen(mine[1].x, mine[1].y))\n"
    "  assert(not world.explored(2, 16) and not world.seen(2, 16))\n"
    "  local far = mine[1].x + 4294967296\n"
    "  assert(not world.explored(far, mine[1].y) and not world.seen(far, mine[1].y))\n"
    "end\n";

static void testFog(void) {
    Match* match = startCrossing(true);
    CHECK(match->world.fogOfWar);
    Opponent* opponent = createRed(match, FOGGY_QUESTIONS);
    Command commands[OPPONENT_MAX_COMMANDS];
    thinkOnce(match, opponent, commands);
    if (opponentErrorCount(opponent) > 0) {
        fprintf(stderr, "%s\n", opponentLastError(opponent));
    }
    CHECK(opponentErrorCount(opponent) == 0);
    opponentDestroy(opponent);
    matchEnd(match);
    free(match);
}

int main(void) {
    testFog();
    Match* match = startCrossing(false);
    testQuestions(match);
    testOrders(match);
    testCadenceAndLimit(match);
    testFailures(match);
    testSaveAndRestore(match);
    matchEnd(match);
    free(match);
    return EXIT_SUCCESS;
}

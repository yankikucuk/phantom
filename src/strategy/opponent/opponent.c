#include "strategy/opponent/opponentInternal.h"

#include "engine/script/scriptState.h"
#include "engine/script/stateValue.h"

#include <lauxlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * An opponent may hold this much memory and spend this many instructions
 * on one thought. It thinks only every half second, so its budget is four
 * times a mission's budget for one tick, which still stops a script that
 * never ends within a few milliseconds.
 */
static const ScriptLimits OPPONENT_LIMITS = {
    .memoryBytes = (size_t)32 * 1024 * 1024,
    .instructions = 2000000,
};

/* Each opponent draws its random numbers from its own stream, after the world's and the mission's.
 */
static const uint64_t FIRST_OPPONENT_STREAM = 16;

enum {
    SECTION_VERSION = 1,
    /* Only this many errors are printed, so a handler that fails every time cannot flood the log.
     */
    PRINTED_ERRORS = 8,
};

static const char* const DIFFICULTY_NAMES[] = {"easy", "normal", "hard"};

bool opponentParseDifficulty(const char* text, OpponentDifficulty* difficulty) {
    for (uint32_t level = 0; level < sizeof DIFFICULTY_NAMES / sizeof DIFFICULTY_NAMES[0];
         level++) {
        if (strcmp(text, DIFFICULTY_NAMES[level]) == 0) {
            *difficulty = (OpponentDifficulty)level;
            return true;
        }
    }
    return false;
}

const char* opponentDifficultyName(OpponentDifficulty difficulty) {
    return DIFFICULTY_NAMES[difficulty];
}

/* Creates the finder of route distances and the threat map. */
static bool createHelpers(Opponent* opponent) {
    const World* world = opponent->world;
    uint32_t cellCount = world->grid.width * world->grid.height;
    return arenaCreate(&opponent->arena, routeFinderMemory(cellCount) + 64 * sizeof(max_align_t)) &&
           routeFinderCreate(&opponent->finder, &opponent->arena, cellCount) &&
           threatMapCreate(&opponent->threats, world);
}

Opponent* opponentCreate(const World* world, uint8_t player, OpponentDifficulty difficulty,
                         const char* chunkName, const char* source, uint64_t seed, char* error,
                         size_t errorCapacity) {
    Opponent* opponent = calloc(1, sizeof *opponent);
    if (opponent == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the opponent");
        return NULL;
    }
    opponent->world = world;
    opponent->player = player;
    opponent->difficulty = difficulty;
    randomSeed(&opponent->random, seed, FIRST_OPPONENT_STREAM + player);
    opponent->script = scriptCreate(SCRIPT_FOR_SIMULATION, OPPONENT_LIMITS);
    if (opponent->script == NULL || !createHelpers(opponent)) {
        snprintf(error, errorCapacity, "the state of the opponent could not be created");
        opponentDestroy(opponent);
        return NULL;
    }
    opponentOpenInterface(opponent);
    if (!scriptRunText(opponent->script, chunkName, source)) {
        snprintf(error, errorCapacity, "%s", scriptError(opponent->script));
        opponentDestroy(opponent);
        return NULL;
    }
    return opponent;
}

void opponentDestroy(Opponent* opponent) {
    if (opponent != NULL) {
        scriptDestroy(opponent->script);
        threatMapDestroy(&opponent->threats);
        arenaDestroy(&opponent->arena);
        free(opponent);
    }
}

void opponentGive(Opponent* opponent, Command command) {
    if (opponent->commandCount == OPPONENT_MAX_COMMANDS) {
        return;
    }
    command.tick = opponent->world->tick + 1;
    command.player = opponent->player;
    command.sequence = opponent->nextSequence++;
    opponent->commands[opponent->commandCount++] = command;
}

/* Calls the handler of the given name, if the script defines one, in protected mode. */
static int runHandler(lua_State* state) {
    const Opponent* opponent = lua_touserdata(state, 1);
    const char* name = lua_tostring(state, 2);
    lua_rawgeti(state, LUA_REGISTRYINDEX, opponent->opponentTable);
    if (lua_getfield(state, -1, name) == LUA_TFUNCTION) {
        lua_call(state, 0, 0);
    }
    return 0;
}

static void recordError(Opponent* opponent, const char* message) {
    opponent->errorCount++;
    snprintf(opponent->lastError, sizeof opponent->lastError, "%s", message);
    if (opponent->errorCount <= PRINTED_ERRORS) {
        fprintf(stderr, "phantom: the opponent of player %u failed at tick %u: %s\n",
                opponent->player + 1, opponent->world->tick, message);
    }
}

/*
 * Prepares a thought: a full budget, no commands yet, the entities that the
 * player sees and a threat map to be built when it is first asked for.
 * Under the fog of war the player sees only what its entities see, so a
 * computer opponent plays as fairly as a human; without it, everything.
 */
static void prepare(Opponent* opponent) {
    scriptRefillBudget(opponent->script);
    opponent->commandCount = 0;
    opponent->threatsBuilt = false;
    const World* world = opponent->world;
    memset(&opponent->visible, 0, sizeof opponent->visible);
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&world->entities, index);
        /* An empty slot gives a handle of no living entity, which no player sees. */
        if (worldEntitySeen(world, opponent->player, entity)) {
            entitySetAdd(&opponent->visible, index);
        }
    }
}

static void dispatch(Opponent* opponent, const char* handler) {
    prepare(opponent);
    lua_State* state = scriptLuaState(opponent->script);
    lua_pushcfunction(state, runHandler);
    lua_pushlightuserdata(state, opponent);
    lua_pushstring(state, handler);
    if (!scriptCallProtected(opponent->script, 2, 0)) {
        recordError(opponent, scriptError(opponent->script));
    }
}

/* An opponent thinks every half second, and each player on a tick of its own within it. */
static uint32_t thinkInterval(const World* world) {
    uint32_t interval = world->definitions.ticksPerSecond / 2;
    return interval > 0 ? interval : 1;
}

/* Runs a handler and hands its commands over. */
static uint32_t runAndCollect(Opponent* opponent, const char* handler, Command* commands,
                              uint32_t capacity) {
    dispatch(opponent, handler);
    uint32_t count = opponent->commandCount < capacity ? opponent->commandCount : capacity;
    memcpy(commands, opponent->commands, sizeof(Command) * count);
    opponent->commandCount = 0;
    return count;
}

uint32_t opponentStart(Opponent* opponent, Command* commands, uint32_t capacity) {
    return runAndCollect(opponent, "onStart", commands, capacity);
}

uint32_t opponentThink(Opponent* opponent, Command* commands, uint32_t capacity) {
    uint32_t interval = thinkInterval(opponent->world);
    if (opponent->world->tick % interval != opponent->player % interval) {
        return 0;
    }
    return runAndCollect(opponent, "onThink", commands, capacity);
}

uint8_t opponentPlayer(const Opponent* opponent) {
    return opponent->player;
}

const char* opponentLastError(const Opponent* opponent) {
    return opponent->lastError;
}

uint32_t opponentErrorCount(const Opponent* opponent) {
    return opponent->errorCount;
}

/* The opponent and the stream that a protected save or restore works on. */
typedef struct StateWork {
    Opponent* opponent;
    ByteWriter* writer;
    ByteReader* reader;
} StateWork;

static int saveState(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    lua_rawgeti(state, LUA_REGISTRYINDEX, work->opponent->opponentTable);
    lua_getfield(state, -1, "state");
    stateValueWrite(state, -1, work->writer, "opponent.state");
    return 0;
}

bool opponentSave(Opponent* opponent, ByteWriter* writer, char* error, size_t errorCapacity) {
    byteWriteNumber(writer, SECTION_VERSION, 4);
    byteWriteNumber(writer, opponent->random.state, 8);
    byteWriteNumber(writer, opponent->random.increment, 8);
    byteWriteNumber(writer, opponent->nextSequence, 4);
    StateWork work = {opponent, writer, NULL};
    lua_State* state = scriptLuaState(opponent->script);
    lua_pushcfunction(state, saveState);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(opponent->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(opponent->script));
        return false;
    }
    return true;
}

static int restoreState(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    lua_rawgeti(state, LUA_REGISTRYINDEX, work->opponent->opponentTable);
    stateValueRead(state, work->reader, "opponent.state");
    if (byteReaderRemaining(work->reader) != 0) {
        luaL_error(state, "the saved opponent has bytes left over");
    }
    lua_setfield(state, -2, "state");
    return 0;
}

bool opponentRestore(Opponent* opponent, const uint8_t* bytes, size_t size, char* error,
                     size_t errorCapacity) {
    ByteReader reader = byteReaderOf(bytes, size);
    uint64_t version = byteReadNumber(&reader, 4);
    Random random = {byteReadNumber(&reader, 8), byteReadNumber(&reader, 8)};
    uint32_t nextSequence = (uint32_t)byteReadNumber(&reader, 4);
    if (reader.broken || version != SECTION_VERSION) {
        snprintf(error, errorCapacity, "the saved opponent is malformed");
        return false;
    }
    opponent->random = random;
    opponent->nextSequence = nextSequence;
    StateWork work = {opponent, NULL, &reader};
    lua_State* state = scriptLuaState(opponent->script);
    lua_pushcfunction(state, restoreState);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(opponent->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(opponent->script));
        return false;
    }
    return true;
}

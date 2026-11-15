#include "strategy/behaviour/behaviours.h"

#include "engine/core/random.h"
#include "engine/script/script.h"
#include "engine/script/scriptState.h"
#include "engine/script/stateValue.h"
#include "strategy/data/componentParameters.h"
#include "strategy/data/luaInterface.h"
#include "strategy/simulation/gameSystems.h"
#include "strategy/simulation/systems.h"

#include <lauxlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The behaviours share one state, with the memory and the instructions per
 * tick of a mission, since their updates run inside every tick.
 */
static const ScriptLimits BEHAVIOUR_LIMITS = {
    .memoryBytes = (size_t)16 * 1024 * 1024,
    .instructions = 500000,
};

/* The behaviours draw their random numbers from a stream of their own. */
static const uint64_t BEHAVIOUR_RANDOM_STREAM = 3;

enum {
    MAX_BEHAVIOURS = 8,
    NAME_CAPACITY = 32,
    ERROR_CAPACITY = 256,
    /* A type's parameters of one behaviour fit this many bytes, their size included. */
    PARAMETER_BYTES = 64,
    /* world.near lists at most this many entities. */
    MAX_NEAR = 256,
    /* The states of entities that are gone are dropped once in this many ticks. */
    PRUNE_INTERVAL = 30,
    PRINTED_ERRORS = 8,
    SECTION_VERSION = 1,
};

typedef struct Behaviour {
    char name[NAME_CAPACITY];
    PhantomSlot slot;
    uint32_t interval;
    /* The update function, kept in the registry under this reference. */
    int update;
} Behaviour;

struct Behaviours {
    Script* script;
    World* world;
    Random random;
    /* Declarations are taken only while the behaviour files run. */
    bool declaring;
    uint32_t count;
    Behaviour behaviours[MAX_BEHAVIOURS];
    /* The registry's tables of the states, by behaviour and entity, and of the parameters. */
    int states;
    int parameterCache;
    /* The tick whose budget the updates spend, and whether its states still wait for pruning. */
    uint32_t budgetTick;
    bool pruneDue;
    PhantomComponentDefinition components[PHANTOM_MAX_COMPONENTS];
    PhantomSystemDefinition systems[PHANTOM_MAX_SYSTEMS];
    SimulationCode code;
    uint32_t errorCount;
    char lastError[ERROR_CAPACITY];
};

static Behaviours* behavioursOf(lua_State* state) {
    return lua_touserdata(state, lua_upvalueindex(1));
}

static void recordError(Behaviours* behaviours, const char* message) {
    behaviours->errorCount++;
    snprintf(behaviours->lastError, sizeof behaviours->lastError, "%s", message);
    if (behaviours->errorCount <= PRINTED_ERRORS) {
        fprintf(stderr, "phantom: a behaviour failed at tick %u: %s\n",
                behaviours->world != NULL ? behaviours->world->tick : 0, message);
    }
}

/* Tells whether a name holds from 1 to 31 letters and digits and starts with a small letter. */
static bool isComponentName(const char* name) {
    size_t length = strlen(name);
    if (length == 0 || length >= NAME_CAPACITY || name[0] < 'a' || name[0] > 'z') {
        return false;
    }
    for (const char* letter = name; *letter != '\0'; letter++) {
        bool plain = (*letter >= 'a' && *letter <= 'z') || (*letter >= 'A' && *letter <= 'Z') ||
                     (*letter >= '0' && *letter <= '9');
        if (!plain) {
            return false;
        }
    }
    return true;
}

static const char* const SLOT_NAMES[] = {"afterCommands", "afterMovement", "afterCombat",
                                         "beforeRemoval"};

/* Reads the slot of a declaration by its name, raising an error for an unknown one. */
static PhantomSlot readSlot(lua_State* state) {
    const char* name = lua_getfield(state, 2, "slot") == LUA_TSTRING ? lua_tostring(state, -1) : "";
    for (int slot = 0; slot < (int)(sizeof SLOT_NAMES / sizeof SLOT_NAMES[0]); slot++) {
        if (strcmp(name, SLOT_NAMES[slot]) == 0) {
            lua_pop(state, 1);
            return (PhantomSlot)slot;
        }
    }
    luaL_error(state, "slot must be afterCommands, afterMovement, afterCombat or beforeRemoval");
    return PHANTOM_AFTER_COMMANDS;
}

/* behaviour.component(name, { slot = ..., interval = ..., update = function }) */
static int declareComponent(lua_State* state) {
    Behaviours* behaviours = behavioursOf(state);
    const char* name = luaL_checkstring(state, 1);
    luaL_checktype(state, 2, LUA_TTABLE);
    if (!behaviours->declaring) {
        return luaL_error(state, "components are declared only while the behaviour files run");
    }
    luaL_argcheck(state, isComponentName(name), 1,
                  "a name holds 1 to 31 letters and digits and starts with a small letter");
    for (uint32_t number = 0; number < behaviours->count; number++) {
        luaL_argcheck(state, strcmp(behaviours->behaviours[number].name, name) != 0, 1,
                      "the component is declared twice");
    }
    if (behaviours->count == MAX_BEHAVIOURS) {
        return luaL_error(state, "the mods declare at most %d behaviours", MAX_BEHAVIOURS);
    }
    Behaviour* behaviour = &behaviours->behaviours[behaviours->count];
    *behaviour = (Behaviour){.slot = readSlot(state), .interval = 1};
    snprintf(behaviour->name, sizeof behaviour->name, "%s", name);
    if (lua_getfield(state, 2, "interval") != LUA_TNIL) {
        lua_Integer interval = luaL_checkinteger(state, -1);
        luaL_argcheck(state, interval >= 1 && interval <= 86400, 2,
                      "interval must lie between 1 and 86400 ticks");
        behaviour->interval = (uint32_t)interval;
    }
    lua_pop(state, 1);
    luaL_argcheck(state, lua_getfield(state, 2, "update") == LUA_TFUNCTION, 2,
                  "update must be a function");
    behaviour->update = luaL_ref(state, LUA_REGISTRYINDEX);
    behaviours->count++;
    return 0;
}

/* Returns the slot of the living entity of the id, or raises nothing and returns -1. */
static int32_t livingSlot(const Behaviours* behaviours, lua_Integer id) {
    if (id <= 0 || id > (lua_Integer)UINT32_MAX) {
        return -1;
    }
    return livingIndex(behaviours->world, (Handle){(uint32_t)id});
}

static int worldTickNumber(lua_State* state) {
    lua_pushinteger(state, behavioursOf(state)->world->tick);
    return 1;
}

static int worldRandom(lua_State* state) {
    Behaviours* behaviours = behavioursOf(state);
    lua_Integer low = luaL_checkinteger(state, 1);
    lua_Integer high = luaL_checkinteger(state, 2);
    /* The span is taken unsigned, because high - low overflows for the widest ranges. */
    uint64_t span = (uint64_t)high - (uint64_t)low;
    luaL_argcheck(state, low <= high && span < UINT32_MAX, 2,
                  "the range must hold from 1 to 4294967295 numbers");
    lua_pushinteger(state, low + (lua_Integer)randomBelow(&behaviours->random, (uint32_t)span + 1));
    return 1;
}

static void setField(lua_State* state, const char* key, lua_Integer value) {
    lua_pushinteger(state, value);
    lua_setfield(state, -2, key);
}

static int worldUnit(lua_State* state) {
    const Behaviours* behaviours = behavioursOf(state);
    int32_t index = livingSlot(behaviours, luaL_checkinteger(state, 1));
    if (index < 0) {
        lua_pushnil(state);
        return 1;
    }
    const World* world = behaviours->world;
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
    lua_createtable(state, 0, 8);
    lua_pushstring(state, type->name);
    lua_setfield(state, -2, "type");
    setField(state, "owner", world->owners[index] + 1);
    setField(state, "x", fixedFloor(world->positions[index].x));
    setField(state, "y", fixedFloor(world->positions[index].y));
    setField(state, "health", fixedFloor(world->healths[index]));
    setField(state, "maxHealth", fixedFloor(type->health.maximum));
    lua_pushboolean(state, (type->components & COMPONENT_BUILDING) != 0);
    lua_setfield(state, -2, "building");
    return 1;
}

static int worldNear(lua_State* state) {
    const Behaviours* behaviours = behavioursOf(state);
    lua_Integer x = luaL_checkinteger(state, 1);
    lua_Integer y = luaL_checkinteger(state, 2);
    lua_Integer radius = luaL_checkinteger(state, 3);
    luaL_argcheck(state, x >= -32768 && x < 32768 && y >= -32768 && y < 32768, 1,
                  "the cell lies far outside any map");
    luaL_argcheck(state, radius >= 0 && radius <= 1024, 3, "the radius is from 0 to 1024 cells");
    uint32_t ids[MAX_NEAR];
    size_t count = gameEntitiesNear(behaviours->world, fixedFromInt((int32_t)x) + FIXED_ONE / 2,
                                    fixedFromInt((int32_t)y) + FIXED_ONE / 2,
                                    fixedFromInt((int32_t)radius), ids, MAX_NEAR);
    count = count < MAX_NEAR ? count : MAX_NEAR;
    lua_createtable(state, (int)count, 0);
    for (size_t number = 0; number < count; number++) {
        lua_pushinteger(state, ids[number]);
        lua_rawseti(state, -2, (lua_Integer)number + 1);
    }
    return 1;
}

/* Reads the id and the whole points of a heal or a damage. */
static Fixed readPoints(lua_State* state, Handle* entity) {
    lua_Integer id = luaL_checkinteger(state, 1);
    lua_Integer points = luaL_checkinteger(state, 2);
    luaL_argcheck(state, points >= 0 && points <= 32767, 2, "points are from 0 to 32767");
    *entity = (Handle){id > 0 && id <= (lua_Integer)UINT32_MAX ? (uint32_t)id : 0};
    return fixedFromInt((int32_t)points);
}

static int worldHeal(lua_State* state) {
    Handle entity;
    Fixed amount = readPoints(state, &entity);
    lua_pushboolean(state, gameEntityHeal(behavioursOf(state)->world, entity, amount));
    return 1;
}

static int worldDamage(lua_State* state) {
    Handle entity;
    Fixed amount = readPoints(state, &entity);
    lua_pushboolean(state, gameEntityDamage(behavioursOf(state)->world, entity, amount));
    return 1;
}

static void setFunctions(Behaviours* behaviours, const luaL_Reg* functions) {
    lua_State* state = scriptLuaState(behaviours->script);
    for (const luaL_Reg* entry = functions; entry->name != NULL; entry++) {
        lua_pushlightuserdata(state, behaviours);
        lua_pushcclosure(state, entry->func, 1);
        lua_setfield(state, -2, entry->name);
    }
}

static const luaL_Reg BEHAVIOUR_FUNCTIONS[] = {
    {"component", declareComponent},
    {NULL, NULL},
};

static const luaL_Reg WORLD_FUNCTIONS[] = {
    {"tick", worldTickNumber}, {"random", worldRandom}, {"unit", worldUnit}, {"near", worldNear},
    {"heal", worldHeal},       {"damage", worldDamage}, {NULL, NULL},
};

/* Creates the tables behaviour and world and the registry's tables of states and parameters. */
static void openInterface(Behaviours* behaviours) {
    lua_State* state = scriptLuaState(behaviours->script);
    lua_newtable(state);
    setFunctions(behaviours, BEHAVIOUR_FUNCTIONS);
    setField(state, "interfaceVersion", LUA_INTERFACE_VERSION);
    lua_setglobal(state, "behaviour");
    lua_newtable(state);
    setFunctions(behaviours, WORLD_FUNCTIONS);
    lua_setglobal(state, "world");
    lua_newtable(state);
    behaviours->states = luaL_ref(state, LUA_REGISTRYINDEX);
    lua_newtable(state);
    behaviours->parameterCache = luaL_ref(state, LUA_REGISTRYINDEX);
}

bool behavioursWanted(const ModSet* mods) {
    for (uint32_t number = 0; mods != NULL && number < mods->count; number++) {
        if (mods->mods[number].behaviourCount > 0) {
            return true;
        }
    }
    return false;
}

/* Reads a whole text file into memory that the caller frees, or returns NULL. */
static char* readText(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    char* text = NULL;
    if (length >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        text = calloc((size_t)length + 1, 1);
    }
    if (text != NULL && fread(text, 1, (size_t)length, file) != (size_t)length) {
        free(text);
        text = NULL;
    }
    fclose(file);
    return text;
}

/* Runs one behaviour file of a mod, which declares its components. */
static bool runFile(Behaviours* behaviours, const Mod* mod, const char* file, char* error,
                    size_t errorCapacity) {
    char path[MOD_PATH_CAPACITY + MOD_FILE_CAPACITY + 16];
    snprintf(path, sizeof path, "%s/behaviours/%s", mod->folder, file);
    char* source = readText(path);
    if (source == NULL) {
        snprintf(error, errorCapacity, "%s cannot be read", path);
        return false;
    }
    char chunkName[sizeof path + 1];
    snprintf(chunkName, sizeof chunkName, "@%s", path);
    scriptRefillBudget(behaviours->script);
    bool ran = scriptRunText(behaviours->script, chunkName, source);
    free(source);
    if (!ran) {
        snprintf(error, errorCapacity, "%s", scriptError(behaviours->script));
    }
    return ran;
}

Behaviours* behavioursCreate(const ModSet* mods, uint64_t seed, char* error, size_t errorCapacity) {
    Behaviours* behaviours = calloc(1, sizeof *behaviours);
    if (behaviours == NULL) {
        snprintf(error, errorCapacity, "there is not enough memory for the behaviours");
        return NULL;
    }
    randomSeed(&behaviours->random, seed, BEHAVIOUR_RANDOM_STREAM);
    behaviours->script = scriptCreate(SCRIPT_FOR_SIMULATION, BEHAVIOUR_LIMITS);
    if (behaviours->script == NULL) {
        snprintf(error, errorCapacity, "the state of the behaviours could not be created");
        behavioursDestroy(behaviours);
        return NULL;
    }
    openInterface(behaviours);
    behaviours->declaring = true;
    bool ran = true;
    for (uint32_t number = 0; ran && mods != NULL && number < mods->count; number++) {
        const Mod* mod = &mods->mods[number];
        for (uint32_t file = 0; ran && file < mod->behaviourCount; file++) {
            ran = runFile(behaviours, mod, mod->behaviours[file], error, errorCapacity);
        }
    }
    behaviours->declaring = false;
    if (!ran) {
        behavioursDestroy(behaviours);
        return NULL;
    }
    return behaviours;
}

void behavioursDestroy(Behaviours* behaviours) {
    if (behaviours != NULL) {
        scriptDestroy(behaviours->script);
        free(behaviours);
    }
}

/* Writes the table on the top of the loading state into the writer, in protected mode. */
static int writeParameters(lua_State* state) {
    ByteWriter* writer = lua_touserdata(state, 2);
    stateValueWrite(state, 1, writer, "the behaviour's parameters");
    return 0;
}

/*
 * Reads a behaviour's table of a definition into the type's block: the
 * size of the written table (u16) and its bytes, as stateValue.c writes
 * them, so the update gets the same table back.
 */
static bool readLuaParameters(PhantomParameters* reader, void* parameters) {
    lua_State* state = scriptLuaState(reader->loader->script);
    ByteWriter writer = {0};
    lua_pushcfunction(state, writeParameters);
    lua_pushvalue(state, -2);
    lua_pushlightuserdata(state, &writer);
    if (lua_pcall(state, 2, 0, 0) != LUA_OK) {
        loaderFail(reader->loader, "%s: %s", reader->place, lua_tostring(state, -1));
        lua_pop(state, 1);
        byteWriterRelease(&writer);
        return false;
    }
    bool fits = !writer.failed && writer.size <= PARAMETER_BYTES - 2;
    if (fits) {
        uint8_t* block = parameters;
        block[0] = (uint8_t)(writer.size & 0xFF);
        block[1] = (uint8_t)(writer.size >> 8);
        memcpy(block + 2, writer.bytes, writer.size);
    } else {
        loaderFail(reader->loader, "%s: the parameters need more than %d bytes", reader->place,
                   PARAMETER_BYTES - 2);
    }
    byteWriterRelease(&writer);
    return fits;
}

static void runUpdate(PhantomWorld* world, uint32_t number, uint32_t entity,
                      const void* parameters);

/* One update function for every behaviour, which tells the runtime which behaviour runs. */
#define BEHAVIOUR_UPDATE(number)                                                                   \
    static void updateBehaviour##number(PhantomWorld* world, uint32_t entity,                      \
                                        const void* parameters, void* state) {                     \
        (void)state;                                                                               \
        runUpdate(world, number, entity, parameters);                                              \
    }
BEHAVIOUR_UPDATE(0)
BEHAVIOUR_UPDATE(1)
BEHAVIOUR_UPDATE(2)
BEHAVIOUR_UPDATE(3)
BEHAVIOUR_UPDATE(4)
BEHAVIOUR_UPDATE(5)
BEHAVIOUR_UPDATE(6)
BEHAVIOUR_UPDATE(7)

typedef void (*BehaviourUpdate)(PhantomWorld*, uint32_t, const void*, void*);

static const BehaviourUpdate UPDATES[MAX_BEHAVIOURS] = {
    updateBehaviour0, updateBehaviour1, updateBehaviour2, updateBehaviour3,
    updateBehaviour4, updateBehaviour5, updateBehaviour6, updateBehaviour7,
};

const SimulationCode* behavioursCode(Behaviours* behaviours, const SimulationCode* game,
                                     char* error, size_t errorCapacity) {
    uint32_t gameComponents = game != NULL ? game->componentCount : 0;
    uint32_t gameSystems = game != NULL ? game->systemCount : 0;
    if (gameComponents + behaviours->count > PHANTOM_MAX_COMPONENTS ||
        gameSystems + behaviours->count > PHANTOM_MAX_SYSTEMS) {
        snprintf(error, errorCapacity,
                 "the game's components and the mods' behaviours are more than %d",
                 PHANTOM_MAX_COMPONENTS);
        return NULL;
    }
    for (uint32_t number = 0; number < gameComponents; number++) {
        behaviours->components[number] = game->components[number];
    }
    for (uint32_t number = 0; number < gameSystems; number++) {
        behaviours->systems[number] = game->systems[number];
    }
    for (uint32_t number = 0; number < behaviours->count; number++) {
        const Behaviour* behaviour = &behaviours->behaviours[number];
        behaviours->components[gameComponents + number] = (PhantomComponentDefinition){
            .name = behaviour->name,
            .parametersSize = PARAMETER_BYTES,
            .readParameters = readLuaParameters,
        };
        behaviours->systems[gameSystems + number] = (PhantomSystemDefinition){
            .name = behaviour->name,
            .component = behaviour->name,
            .slot = behaviour->slot,
            .interval = behaviour->interval,
            .update = UPDATES[number],
        };
    }
    behaviours->code = (SimulationCode){
        .components = behaviours->components,
        .componentCount = gameComponents + behaviours->count,
        .systems = behaviours->systems,
        .systemCount = gameSystems + behaviours->count,
        .context = behaviours,
    };
    return &behaviours->code;
}

void behavioursAttach(Behaviours* behaviours, World* world) {
    behaviours->world = world;
}

uint32_t behavioursErrorCount(const Behaviours* behaviours) {
    return behaviours->errorCount;
}

const char* behavioursLastError(const Behaviours* behaviours) {
    return behaviours->lastError;
}

/* Pushes the registry's table of the key in the table at the index, making it when it is missing.
 */
static void pushInnerTable(lua_State* state, int table, lua_Integer key) {
    if (lua_rawgeti(state, table, key) != LUA_TTABLE) {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_rawseti(state, table, key);
    }
}

/* Drops the states of the entities that are gone, so the table does not grow without end. */
static void pruneStates(lua_State* state, const Behaviours* behaviours) {
    lua_rawgeti(state, LUA_REGISTRYINDEX, behaviours->states);
    int states = lua_gettop(state);
    for (uint32_t number = 0; number < behaviours->count; number++) {
        if (lua_rawgeti(state, states, (lua_Integer)number + 1) != LUA_TTABLE) {
            lua_pop(state, 1);
            continue;
        }
        int table = lua_gettop(state);
        lua_pushnil(state);
        while (lua_next(state, table) != 0) {
            lua_pop(state, 1);
            lua_Integer id = lua_tointeger(state, -1);
            if (livingSlot(behaviours, id) < 0) {
                lua_pushvalue(state, -1);
                lua_pushnil(state);
                lua_rawset(state, table);
            }
        }
        lua_pop(state, 1);
    }
    lua_pop(state, 1);
}

/* What one update works on. */
typedef struct UpdateCall {
    Behaviours* behaviours;
    uint32_t number;
    uint32_t entity;
    const uint8_t* parameters;
} UpdateCall;

/* Pushes the parameters of the entity's type, read once per type and kept in the registry. */
static void pushParameters(lua_State* state, const UpdateCall* call) {
    const World* world = call->behaviours->world;
    uint16_t type = world->entityTypes[handleIndex((Handle){call->entity})];
    lua_rawgeti(state, LUA_REGISTRYINDEX, call->behaviours->parameterCache);
    pushInnerTable(state, lua_gettop(state), (lua_Integer)call->number + 1);
    if (lua_rawgeti(state, -1, (lua_Integer)type + 1) == LUA_TTABLE) {
        lua_replace(state, -3);
        lua_pop(state, 1);
        return;
    }
    lua_pop(state, 1);
    size_t size = (size_t)call->parameters[0] | (size_t)call->parameters[1] << 8;
    ByteReader reader = byteReaderOf(call->parameters + 2, size);
    stateValueRead(state, &reader, "the behaviour's parameters");
    lua_pushvalue(state, -1);
    lua_rawseti(state, -3, (lua_Integer)type + 1);
    lua_replace(state, -3);
    lua_pop(state, 1);
}

/* Calls the behaviour's update with the entity's id, its type's parameters and its state. */
static int callUpdate(lua_State* state) {
    const UpdateCall* call = lua_touserdata(state, 1);
    Behaviours* behaviours = call->behaviours;
    if (behaviours->pruneDue) {
        behaviours->pruneDue = false;
        pruneStates(state, behaviours);
    }
    lua_rawgeti(state, LUA_REGISTRYINDEX, behaviours->behaviours[call->number].update);
    lua_pushinteger(state, call->entity);
    pushParameters(state, call);
    lua_rawgeti(state, LUA_REGISTRYINDEX, behaviours->states);
    pushInnerTable(state, lua_gettop(state), (lua_Integer)call->number + 1);
    pushInnerTable(state, lua_gettop(state), call->entity);
    lua_replace(state, -3);
    lua_pop(state, 1);
    lua_call(state, 3, 0);
    return 0;
}

static void runUpdate(PhantomWorld* world, uint32_t number, uint32_t entity,
                      const void* parameters) {
    World* runtime = (World*)world;
    Behaviours* behaviours = runtime->definitions.code->context;
    /* The first update of a tick gives the behaviours a fresh budget for the whole tick. */
    if (behaviours->budgetTick != runtime->tick) {
        scriptRefillBudget(behaviours->script);
        behaviours->budgetTick = runtime->tick;
        behaviours->pruneDue = runtime->tick % PRUNE_INTERVAL == 0;
    }
    UpdateCall call = {behaviours, number, entity, parameters};
    lua_State* state = scriptLuaState(behaviours->script);
    lua_pushcfunction(state, callUpdate);
    lua_pushlightuserdata(state, &call);
    if (!scriptCallProtected(behaviours->script, 1, 0)) {
        char message[ERROR_CAPACITY];
        snprintf(message, sizeof message, "%s: %s", behaviours->behaviours[number].name,
                 scriptError(behaviours->script));
        recordError(behaviours, message);
    }
}

/* The behaviours and the stream that a protected save or restore works on. */
typedef struct StateWork {
    Behaviours* behaviours;
    ByteWriter* writer;
    ByteReader* reader;
} StateWork;

static int saveStates(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    pruneStates(state, work->behaviours);
    lua_rawgeti(state, LUA_REGISTRYINDEX, work->behaviours->states);
    stateValueWrite(state, lua_gettop(state), work->writer, "the behaviours' states");
    return 0;
}

bool behavioursSave(Behaviours* behaviours, ByteWriter* writer, char* error, size_t errorCapacity) {
    byteWriteNumber(writer, SECTION_VERSION, 4);
    byteWriteNumber(writer, behaviours->random.state, 8);
    byteWriteNumber(writer, behaviours->random.increment, 8);
    StateWork work = {behaviours, writer, NULL};
    lua_State* state = scriptLuaState(behaviours->script);
    lua_pushcfunction(state, saveStates);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(behaviours->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(behaviours->script));
        return false;
    }
    return true;
}

static int restoreStates(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    stateValueRead(state, work->reader, "the behaviours' states");
    if (!lua_istable(state, -1) || byteReaderRemaining(work->reader) != 0) {
        luaL_error(state, "the saved behaviours are malformed");
    }
    lua_rawseti(state, LUA_REGISTRYINDEX, work->behaviours->states);
    return 0;
}

bool behavioursRestore(Behaviours* behaviours, const uint8_t* bytes, size_t size, char* error,
                       size_t errorCapacity) {
    ByteReader reader = byteReaderOf(bytes, size);
    uint64_t version = byteReadNumber(&reader, 4);
    Random random = {byteReadNumber(&reader, 8), byteReadNumber(&reader, 8)};
    if (reader.broken || version != SECTION_VERSION) {
        snprintf(error, errorCapacity, "the saved behaviours are malformed");
        return false;
    }
    behaviours->random = random;
    StateWork work = {behaviours, NULL, &reader};
    lua_State* state = scriptLuaState(behaviours->script);
    lua_pushcfunction(state, restoreStates);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(behaviours->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(behaviours->script));
        return false;
    }
    return true;
}

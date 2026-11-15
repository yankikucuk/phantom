#include "engine/script/script.h"

#include "engine/script/scriptState.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    ERROR_CAPACITY = 512,
    /*
     * The count hook runs after this many instructions. A larger interval
     * costs less, while a smaller one stops a runaway script sooner.
     */
    HOOK_INTERVAL = 1000,
    /*
     * Reading tables happens outside a protected call, where a failed
     * allocation would end the program. Reads therefore get this many
     * bytes beyond the cap, which is far more than a few keys need.
     */
    READING_RESERVE = 64 * 1024,
};

/* A fixed hash seed keeps the order of table traversal reproducible. */
static const unsigned HASH_SEED = 1;

/* Lua numbers must stay below this magnitude to fit into Fixed. */
static const lua_Integer FIXED_WHOLE_LIMIT = 32768;

struct Script {
    lua_State* state;
    size_t memoryUsed;
    size_t memoryLimit;
    bool running;
    uint64_t instructionBudget;
    int64_t instructionsLeft;
    char error[ERROR_CAPACITY];
};

/*
 * The allocator counts every byte and refuses growth beyond the cap, which
 * Lua reports to the script as a memory error. Shrinking never fails,
 * because Lua relies on that.
 */
static void* limitedAllocate(void* userData, void* block, size_t oldSize, size_t newSize) {
    Script* script = userData;
    size_t previous = block != NULL ? oldSize : 0;
    if (newSize == 0) {
        free(block);
        script->memoryUsed -= previous;
        return NULL;
    }
    size_t limit = script->memoryLimit + (script->running ? 0 : READING_RESERVE);
    if (newSize > previous && newSize - previous > limit - script->memoryUsed) {
        return NULL;
    }
    void* resized = realloc(block, newSize);
    if (resized != NULL) {
        script->memoryUsed = script->memoryUsed - previous + newSize;
    }
    return resized;
}

/*
 * Charges the instructions since the last call. Once the budget is gone,
 * the hook runs after every instruction and raises the error each time,
 * so a script cannot keep going by catching the error with pcall.
 */
static void countInstructions(lua_State* state, lua_Debug* debug) {
    (void)debug;
    void* userData = NULL;
    lua_getallocf(state, &userData);
    Script* script = userData;
    if (script->instructionsLeft > 0) {
        script->instructionsLeft -= HOOK_INTERVAL;
        if (script->instructionsLeft > 0) {
            return;
        }
        lua_sethook(state, countInstructions, LUA_MASKCOUNT, 1);
    }
    luaL_error(state, "the instruction budget is exhausted");
}

/*
 * Replaces the standard load, which is kept as an upvalue. The third
 * argument, the mode, is forced to text, so binary chunks never load.
 */
static int loadTextOnly(lua_State* state) {
    lua_settop(state, 4);
    lua_pushliteral(state, "t");
    lua_replace(state, 3);
    lua_pushvalue(state, lua_upvalueindex(1));
    lua_insert(state, 1);
    lua_call(state, 4, LUA_MULTRET);
    return lua_gettop(state);
}

/*
 * Replaces the standard setmetatable, which is kept as an upvalue, in the
 * states of the simulation. A metatable with __gc runs code whenever the
 * collector happens to free a table, and one with __mode lets the collector
 * empty a table at such a moment. The collector's timing depends on the
 * memory layout of each machine, so both would break determinism.
 */
static int setDeterministicMetatable(lua_State* state) {
    if (lua_type(state, 2) == LUA_TTABLE) {
        lua_pushliteral(state, "__gc");
        bool collects = lua_rawget(state, 2) != LUA_TNIL;
        lua_pushliteral(state, "__mode");
        bool weak = lua_rawget(state, 2) != LUA_TNIL;
        lua_pop(state, 2);
        if (collects || weak) {
            return luaL_error(state, "metatables with __gc or __mode are not deterministic");
        }
    }
    lua_pushvalue(state, lua_upvalueindex(1));
    lua_insert(state, 1);
    lua_call(state, lua_gettop(state) - 1, LUA_MULTRET);
    return lua_gettop(state);
}

static void removeField(lua_State* state, const char* table, const char* field) {
    if (lua_getglobal(state, table) == LUA_TTABLE) {
        lua_pushnil(state);
        lua_setfield(state, -2, field);
    }
    lua_pop(state, 1);
}

static void removeGlobal(lua_State* state, const char* name) {
    lua_pushnil(state);
    lua_setglobal(state, name);
}

/*
 * Opens the curated library set. The io, os, package and debug libraries
 * are never opened, and the base functions that reach files, control the
 * collector or load binary chunks are removed or replaced.
 */
static void openLibraries(lua_State* state, ScriptPurpose purpose) {
    luaL_openselectedlibs(
        state, LUA_GLIBK | LUA_COLIBK | LUA_MATHLIBK | LUA_STRLIBK | LUA_TABLIBK | LUA_UTF8LIBK, 0);
    removeGlobal(state, "dofile");
    removeGlobal(state, "loadfile");
    removeGlobal(state, "collectgarbage");
    removeField(state, "string", "dump");
    /* The math library's generator is seeded randomly, so it never stays. */
    removeField(state, "math", "random");
    removeField(state, "math", "randomseed");
    if (purpose == SCRIPT_FOR_SIMULATION) {
        removeField(state, "math", "pi");
        removeField(state, "math", "huge");
        lua_getglobal(state, "setmetatable");
        lua_pushcclosure(state, setDeterministicMetatable, 1);
        lua_setglobal(state, "setmetatable");
    }
    lua_getglobal(state, "load");
    lua_pushcclosure(state, loadTextOnly, 1);
    lua_setglobal(state, "load");
}

Script* scriptCreate(ScriptPurpose purpose, ScriptLimits limits) {
    Script* script = calloc(1, sizeof *script);
    if (script == NULL) {
        return NULL;
    }
    script->memoryLimit = limits.memoryBytes;
    script->instructionBudget = limits.instructions;
    script->instructionsLeft = (int64_t)limits.instructions;
    script->state = lua_newstate(limitedAllocate, script, HASH_SEED);
    if (script->state == NULL) {
        free(script);
        return NULL;
    }
    openLibraries(script->state, purpose);
    /* The libraries must exist before the mode starts, as vendor/README.md explains. */
    luaSetDeterministic(script->state, purpose == SCRIPT_FOR_SIMULATION);
    lua_sethook(script->state, countInstructions, LUA_MASKCOUNT, HOOK_INTERVAL);
    return script;
}

void scriptDestroy(Script* script) {
    if (script != NULL) {
        lua_close(script->state);
        free(script);
    }
}

static bool fail(Script* script, const char* message) {
    snprintf(script->error, sizeof script->error, "%s", message);
    return false;
}

/* Runs the chunk on top of the stack, or reports why it did not load. */
static bool runLoadedChunk(Script* script, int loadStatus) {
    lua_State* state = script->state;
    if (loadStatus == LUA_OK) {
        script->running = true;
        loadStatus = lua_pcall(state, 0, 0, 0);
        script->running = false;
    }
    if (loadStatus != LUA_OK) {
        const char* message = lua_tostring(state, -1);
        fail(script, message != NULL ? message : "the script failed without a message");
        lua_pop(state, 1);
        return false;
    }
    script->error[0] = '\0';
    return true;
}

bool scriptRunText(Script* script, const char* chunkName, const char* text) {
    int status = luaL_loadbufferx(script->state, text, strlen(text), chunkName, "t");
    return runLoadedChunk(script, status);
}

/* Reads a whole file into memory that the caller frees. */
static char* readFile(const char* path, size_t* size) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    if (length < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    size_t byteCount = (size_t)length;
    char* text = calloc(byteCount + 1, 1);
    if (text != NULL && fread(text, 1, byteCount, file) != byteCount) {
        free(text);
        text = NULL;
    }
    fclose(file);
    *size = byteCount;
    return text;
}

bool scriptRunFile(Script* script, const char* path) {
    size_t size = 0;
    char* text = readFile(path, &size);
    if (text == NULL) {
        snprintf(script->error, sizeof script->error, "%s cannot be read", path);
        return false;
    }
    /* The "@" prefix makes Lua name the file in its error messages. */
    char chunkName[ERROR_CAPACITY];
    snprintf(chunkName, sizeof chunkName, "@%s", path);
    int status = luaL_loadbufferx(script->state, text, size, chunkName, "t");
    free(text);
    return runLoadedChunk(script, status);
}

const char* scriptError(const Script* script) {
    return script->error;
}

lua_State* scriptLuaState(Script* script) {
    return script->state;
}

bool scriptCallProtected(Script* script, int argumentCount, int resultCount) {
    script->running = true;
    int status = lua_pcall(script->state, argumentCount, resultCount, 0);
    script->running = false;
    if (status != LUA_OK) {
        const char* message = lua_tostring(script->state, -1);
        fail(script, message != NULL ? message : "the script failed without a message");
        lua_pop(script->state, 1);
        return false;
    }
    script->error[0] = '\0';
    return true;
}

void scriptRefillBudget(Script* script) {
    script->instructionsLeft = (int64_t)script->instructionBudget;
    lua_sethook(script->state, countInstructions, LUA_MASKCOUNT, HOOK_INTERVAL);
}

size_t scriptMemoryUsed(const Script* script) {
    return script->memoryUsed;
}

/* Keeps the value on top when it is a table, and removes it otherwise. */
static bool keepTable(lua_State* state) {
    if (lua_type(state, -1) == LUA_TTABLE) {
        return true;
    }
    lua_pop(state, 1);
    return false;
}

/*
 * Pushes the value under a key of the innermost table. The raw access
 * ignores metatables, so reading never runs script code.
 */
static int pushField(lua_State* state, const char* key) {
    lua_pushstring(state, key);
    return lua_rawget(state, -2);
}

bool scriptOpenGlobal(Script* script, const char* name) {
    lua_pushglobaltable(script->state);
    pushField(script->state, name);
    lua_remove(script->state, -2);
    return keepTable(script->state);
}

bool scriptOpenField(Script* script, const char* key) {
    pushField(script->state, key);
    return keepTable(script->state);
}

bool scriptOpenElement(Script* script, uint32_t position) {
    lua_rawgeti(script->state, -1, position);
    return keepTable(script->state);
}

void scriptClose(Script* script) {
    lua_pop(script->state, 1);
}

uint32_t scriptLength(Script* script) {
    lua_Unsigned length = lua_rawlen(script->state, -1);
    return length > UINT32_MAX ? UINT32_MAX : (uint32_t)length;
}

uint32_t scriptFieldCount(Script* script) {
    uint32_t count = 0;
    lua_pushnil(script->state);
    while (lua_next(script->state, -2) != 0) {
        lua_pop(script->state, 1);
        count++;
    }
    return count;
}

bool scriptHasField(Script* script, const char* key) {
    bool present = pushField(script->state, key) != LUA_TNIL;
    lua_pop(script->state, 1);
    return present;
}

/* Converts the number on top of the stack to fixed point. */
static ScriptRead convertFixed(lua_State* state, Fixed* value) {
    if (lua_type(state, -1) != LUA_TNUMBER) {
        return lua_isnil(state, -1) ? SCRIPT_READ_MISSING : SCRIPT_READ_WRONG_TYPE;
    }
    if (lua_isinteger(state, -1)) {
        lua_Integer whole = lua_tointeger(state, -1);
        if (whole <= -FIXED_WHOLE_LIMIT || whole >= FIXED_WHOLE_LIMIT) {
            return SCRIPT_READ_WRONG_TYPE;
        }
        *value = fixedFromInt((int32_t)whole);
        return SCRIPT_READ_FOUND;
    }
    /*
     * Scaling by a power of two is exact, so the only rounding is the step
     * to the nearest whole number, which is done away from zero.
     */
    lua_Number scaled = lua_tonumber(state, -1) * FIXED_ONE;
    if (!(scaled > (lua_Number)FIXED_MIN && scaled < (lua_Number)FIXED_MAX)) {
        return SCRIPT_READ_WRONG_TYPE;
    }
    *value = (Fixed)(scaled < 0 ? scaled - 0.5 : scaled + 0.5);
    return SCRIPT_READ_FOUND;
}

static ScriptRead convertInteger(lua_State* state, int64_t* value) {
    if (lua_isnil(state, -1)) {
        return SCRIPT_READ_MISSING;
    }
    int isInteger = 0;
    lua_Integer whole = lua_tointegerx(state, -1, &isInteger);
    if (lua_type(state, -1) != LUA_TNUMBER || !isInteger) {
        return SCRIPT_READ_WRONG_TYPE;
    }
    *value = whole;
    return SCRIPT_READ_FOUND;
}

static ScriptRead convertText(lua_State* state, char* buffer, size_t capacity) {
    if (lua_type(state, -1) != LUA_TSTRING) {
        return lua_isnil(state, -1) ? SCRIPT_READ_MISSING : SCRIPT_READ_WRONG_TYPE;
    }
    size_t length = 0;
    const char* text = lua_tolstring(state, -1, &length);
    if (length >= capacity || strlen(text) != length) {
        return SCRIPT_READ_WRONG_TYPE;
    }
    memcpy(buffer, text, length + 1);
    return SCRIPT_READ_FOUND;
}

static ScriptRead convertBoolean(lua_State* state, bool* value) {
    if (lua_type(state, -1) != LUA_TBOOLEAN) {
        return lua_isnil(state, -1) ? SCRIPT_READ_MISSING : SCRIPT_READ_WRONG_TYPE;
    }
    *value = lua_toboolean(state, -1) != 0;
    return SCRIPT_READ_FOUND;
}

ScriptRead scriptReadBoolean(Script* script, const char* key, bool* value) {
    pushField(script->state, key);
    ScriptRead result = convertBoolean(script->state, value);
    lua_pop(script->state, 1);
    return result;
}

ScriptRead scriptReadFixed(Script* script, const char* key, Fixed* value) {
    pushField(script->state, key);
    ScriptRead result = convertFixed(script->state, value);
    lua_pop(script->state, 1);
    return result;
}

ScriptRead scriptReadInteger(Script* script, const char* key, int64_t* value) {
    pushField(script->state, key);
    ScriptRead result = convertInteger(script->state, value);
    lua_pop(script->state, 1);
    return result;
}

ScriptRead scriptReadText(Script* script, const char* key, char* buffer, size_t capacity) {
    pushField(script->state, key);
    ScriptRead result = convertText(script->state, buffer, capacity);
    lua_pop(script->state, 1);
    return result;
}

ScriptRead scriptReadElementInteger(Script* script, uint32_t position, int64_t* value) {
    lua_rawgeti(script->state, -1, position);
    ScriptRead result = convertInteger(script->state, value);
    lua_pop(script->state, 1);
    return result;
}

ScriptRead scriptReadElementText(Script* script, uint32_t position, char* buffer, size_t capacity) {
    lua_rawgeti(script->state, -1, position);
    ScriptRead result = convertText(script->state, buffer, capacity);
    lua_pop(script->state, 1);
    return result;
}

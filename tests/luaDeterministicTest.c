/*
 * Tests the deterministic mode that Phantom adds to Lua. Each script runs
 * in a fresh state whose libraries are opened before the mode is enabled,
 * because opening the math library creates the floats math.pi and
 * math.huge.
 */

#include "check.h"

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* A fixed hash seed keeps the order of table traversal reproducible. */
static const unsigned LUA_HASH_SEED = 1;

static lua_State* openState(bool deterministic) {
    lua_State* state = lua_newstate(luaL_alloc, NULL, LUA_HASH_SEED);
    luaL_openlibs(state);
    luaSetDeterministic(state, deterministic);
    return state;
}

/* Runs a chunk and tells whether it finished without an error. */
static bool runs(const char* script, bool deterministic) {
    lua_State* state = openState(deterministic);
    bool succeeded = luaL_dostring(state, script) == LUA_OK;
    lua_close(state);
    return succeeded;
}

/* Runs a chunk that must fail and checks that the message names the cause. */
static void checkRejected(const char* script, const char* expectedMessage) {
    lua_State* state = openState(true);
    bool failed = luaL_dostring(state, script) != LUA_OK;
    const char* message = failed ? lua_tostring(state, -1) : "";
    bool named = message != NULL && strstr(message, expectedMessage) != NULL;
    if (!failed || !named) {
        fprintf(stderr, "script: %s\nmessage: %s\n", script, message);
    }
    CHECK(failed && named);
    lua_close(state);
}

static void testIntegerCodeStillRuns(void) {
    CHECK(runs("local x = 7 // 2; assert(x == 3 and math.type(x) == 'integer')", true));
    CHECK(runs("assert(7 % 3 == 1 and -7 // 2 == -4 and 2 * 3 + 1 == 7)", true));
    CHECK(runs("assert(math.max(3, 9) == 9 and math.abs(-4) == 4)", true));
    CHECK(runs("assert(tonumber('42') == 42 and ('10' + 1) == 11)", true));
    CHECK(runs("assert(math.tointeger(8) == 8 and string.format('%d', 5) == '5')", true));
    CHECK(
        runs("local total = 0; for i = 1, 10 do total = total + i end; assert(total == 55)", true));
}

static void testFloatsAreRejected(void) {
    const char* rejected = "not allowed in deterministic mode";
    checkRejected("local x = 1.5", "floating-point literal in deterministic mode");
    checkRejected("local x = 1e3", "floating-point literal in deterministic mode");
    checkRejected("local x = 9223372036854775808", "floating-point literal");
    checkRejected("local a, b = 1, 2; local x = a / b", rejected);
    checkRejected("local x = 1 / 2", rejected);
    checkRejected("local x = 2 ^ 2", rejected);
    checkRejected("local x = math.sqrt(4)", rejected);
    checkRejected("local x = math.random()", rejected);
    checkRejected("local x = math.pi * 2", rejected);
    checkRejected("local x = -math.huge", rejected);
    checkRejected("local x = tonumber('1.5')", rejected);
    checkRejected("local x = '1.5' + 1", rejected);
    checkRejected("local x = '3' / 1", rejected);
    checkRejected("for x = 1, math.pi, 0.5 do end", "floating-point literal");
    checkRejected("for x = math.pi, 4 do end", rejected);
}

static void testErrorsReportTheLine(void) {
    checkRejected("local a = 1\nlocal b = a / 2", ":2:");
}

static void testModeIsOffByDefault(void) {
    CHECK(runs("assert(1.5 + 1 / 2 == 2.0 and math.sqrt(4) == 2.0)", false));
}

int main(void) {
    testIntegerCodeStillRuns();
    testFloatsAreRejected();
    testErrorsReportTheLine();
    testModeIsOffByDefault();
    return EXIT_SUCCESS;
}

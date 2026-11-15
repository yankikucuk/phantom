/*
 * Tests the sandbox of the script host: the libraries that must be
 * missing, the deterministic library set of simulation states, the memory
 * cap, the instruction budget and the readers for tables.
 */

#include "check.h"
#include "engine/script/script.h"

#include <stdio.h>
#include <string.h>

static const ScriptLimits LIMITS = {.memoryBytes = (size_t)4 * 1024 * 1024,
                                    .instructions = 10000000};

/* Runs a chunk in a fresh state and tells whether it finished without error. */
static bool runs(ScriptPurpose purpose, const char* text) {
    Script* script = scriptCreate(purpose, LIMITS);
    CHECK(script != NULL);
    bool succeeded = scriptRunText(script, "=test", text);
    if (!succeeded) {
        fprintf(stderr, "script: %s\nerror: %s\n", text, scriptError(script));
    }
    scriptDestroy(script);
    return succeeded;
}

/* Runs a chunk that must fail, and checks that the error names the cause. */
static void checkFails(ScriptPurpose purpose, ScriptLimits limits, const char* text,
                       const char* expectedMessage) {
    Script* script = scriptCreate(purpose, limits);
    CHECK(script != NULL);
    bool failed = !scriptRunText(script, "=test", text);
    bool named = strstr(scriptError(script), expectedMessage) != NULL;
    if (!failed || !named) {
        fprintf(stderr, "script: %s\nerror: %s\n", text, scriptError(script));
    }
    CHECK(failed && named);
    scriptDestroy(script);
}

static void testForbiddenLibrariesAreAbsent(void) {
    const ScriptPurpose purposes[] = {SCRIPT_FOR_LOADING, SCRIPT_FOR_SIMULATION};
    for (size_t index = 0; index < 2; index++) {
        CHECK(runs(purposes[index], "assert(io == nil and os == nil and debug == nil)"));
        CHECK(runs(purposes[index], "assert(package == nil and require == nil)"));
        CHECK(runs(purposes[index], "assert(dofile == nil and loadfile == nil)"));
        CHECK(runs(purposes[index], "assert(collectgarbage == nil and string.dump == nil)"));
        CHECK(runs(purposes[index], "assert(math.random == nil and math.randomseed == nil)"));
        CHECK(runs(purposes[index], "assert(string.format('%d', 3) == '3' and #{1, 2} == 2)"));
    }
}

static void testOnlyTextChunksLoad(void) {
    CHECK(runs(SCRIPT_FOR_SIMULATION, "assert(load('return 6 * 7')() == 42)"));
    CHECK(runs(SCRIPT_FOR_SIMULATION,
               "local chunk, message = load('\\27Lua binary', 'chunk', 'b')\n"
               "assert(chunk == nil and message:find('binary'))"));
}

static void testSimulationStatesAreDeterministic(void) {
    CHECK(runs(SCRIPT_FOR_SIMULATION, "assert(math.pi == nil and math.huge == nil)"));
    CHECK(runs(SCRIPT_FOR_SIMULATION, "assert(7 // 2 == 3 and math.max(1, 5) == 5)"));
    checkFails(SCRIPT_FOR_SIMULATION, LIMITS, "local half = 1 / 2", "deterministic mode");
    checkFails(SCRIPT_FOR_SIMULATION, LIMITS, "local half = 0.5", "deterministic mode");
    CHECK(runs(SCRIPT_FOR_LOADING, "assert(1 / 2 == 0.5 and math.pi > 3)"));
    /* Finalisers and weak tables depend on when the collector runs, so they are refused. */
    checkFails(SCRIPT_FOR_SIMULATION, LIMITS, "setmetatable({}, { __gc = print })",
               "not deterministic");
    checkFails(SCRIPT_FOR_SIMULATION, LIMITS, "setmetatable({}, { __mode = 'k' })",
               "not deterministic");
    CHECK(runs(SCRIPT_FOR_SIMULATION,
               "local t = setmetatable({}, { __index = function() return 7 end })\n"
               "assert(t.anything == 7 and getmetatable(t) ~= nil)"));
    CHECK(runs(SCRIPT_FOR_LOADING, "setmetatable({}, { __mode = 'k' })"));
}

static void testMemoryIsCapped(void) {
    ScriptLimits small = {.memoryBytes = (size_t)256 * 1024, .instructions = 100000000};
    checkFails(SCRIPT_FOR_SIMULATION, small,
               "local parts = {} for i = 1, 1000000 do parts[i] = {i} end", "not enough memory");
    checkFails(SCRIPT_FOR_SIMULATION, small, "local text = string.rep('x', 1000000)",
               "not enough memory");

    /* A state that ran out of memory still works once the memory is free again. */
    Script* script = scriptCreate(SCRIPT_FOR_SIMULATION, small);
    CHECK(
        !scriptRunText(script, "=test", "local parts = {} for i = 1, 1000000 do parts[i] = i end"));
    CHECK(scriptMemoryUsed(script) <= small.memoryBytes);
    CHECK(scriptRunText(script, "=test", "value = 5"));
    scriptDestroy(script);
}

static void testInstructionBudget(void) {
    ScriptLimits limits = {.memoryBytes = (size_t)1024 * 1024, .instructions = 100000};
    checkFails(SCRIPT_FOR_SIMULATION, limits, "while true do end", "instruction budget");
    /* Catching the error with pcall must not let the script continue. */
    checkFails(SCRIPT_FOR_SIMULATION, limits,
               "while true do pcall(function() while true do end end) end", "instruction budget");

    /* The budget is shared between runs until it is refilled. */
    Script* script = scriptCreate(SCRIPT_FOR_SIMULATION, limits);
    const char* work = "local total = 0 for i = 1, 20000 do total = total + i end";
    CHECK(scriptRunText(script, "=work", work));
    bool exhausted = false;
    for (int run = 0; run < 20 && !exhausted; run++) {
        exhausted = !scriptRunText(script, "=work", work);
    }
    CHECK(exhausted);
    scriptRefillBudget(script);
    CHECK(scriptRunText(script, "=work", work));
    scriptDestroy(script);
}

static void testReadingTables(void) {
    Script* script = scriptCreate(SCRIPT_FOR_LOADING, LIMITS);
    CHECK(
        scriptRunText(script, "=data",
                      "thing = { name = 'scout', speed = 1.5, count = 3, tags = { 'a', 'bb' } }"));
    CHECK(!scriptOpenGlobal(script, "missing"));
    CHECK(scriptOpenGlobal(script, "thing"));
    char name[8];
    CHECK(scriptReadText(script, "name", name, sizeof name) == SCRIPT_READ_FOUND);
    CHECK(strcmp(name, "scout") == 0);
    CHECK(scriptReadText(script, "name", name, 3) == SCRIPT_READ_WRONG_TYPE);
    Fixed speed = 0;
    CHECK(scriptReadFixed(script, "speed", &speed) == SCRIPT_READ_FOUND);
    CHECK(speed == FIXED_ONE + FIXED_ONE / 2);
    int64_t count = 0;
    CHECK(scriptReadInteger(script, "count", &count) == SCRIPT_READ_FOUND && count == 3);
    CHECK(scriptReadInteger(script, "speed", &count) == SCRIPT_READ_WRONG_TYPE);
    CHECK(scriptReadInteger(script, "absent", &count) == SCRIPT_READ_MISSING);
    CHECK(scriptHasField(script, "tags") && !scriptHasField(script, "absent"));
    CHECK(scriptOpenField(script, "tags"));
    CHECK(scriptLength(script) == 2);
    CHECK(scriptReadElementText(script, 2, name, sizeof name) == SCRIPT_READ_FOUND);
    CHECK(strcmp(name, "bb") == 0);
    scriptClose(script);
    scriptClose(script);
    scriptDestroy(script);
}

int main(void) {
    testForbiddenLibrariesAreAbsent();
    testOnlyTextChunksLoad();
    testSimulationStatesAreDeterministic();
    testMemoryIsCapped();
    testInstructionBudget();
    testReadingTables();
    return EXIT_SUCCESS;
}

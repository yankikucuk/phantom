#pragma once

#include "engine/core/fixedPoint.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The script host runs Lua inside a sandbox. Scripts cannot reach files,
 * the operating system, the debug library or binary chunks, their memory
 * use is capped, and every run spends instructions from a budget, so a
 * script that never ends is stopped instead of freezing the engine.
 *
 * The rest of the engine never sees the Lua interface itself. It runs
 * scripts and reads the tables they leave behind through the functions
 * below, which work on a stack of open tables.
 */
typedef struct Script Script;

/* The purpose of a Lua state decides its library set. */
typedef enum ScriptPurpose {
    /*
     * The state reads data while a game loads, such as definitions and
     * maps. Decimal numbers are allowed, because the host converts them to
     * fixed point once while it copies them into C structures.
     */
    SCRIPT_FOR_LOADING,
    /*
     * The state runs inside the simulation. It uses the deterministic mode
     * of Lua, so creating a floating-point number raises an error, and
     * math.pi, math.huge, math.random and math.randomseed are removed.
     * setmetatable refuses metatables with __gc or __mode, whose effects
     * would depend on when the collector runs.
     */
    SCRIPT_FOR_SIMULATION,
} ScriptPurpose;

/* These are the limits of a sandboxed state. */
typedef struct ScriptLimits {
    /* The state may hold at most this many bytes at once. */
    size_t memoryBytes;
    /* The runs may spend at most this many Lua instructions in total. */
    uint64_t instructions;
} ScriptLimits;

/* A read result tells how reading one value from an open table went. */
typedef enum ScriptRead {
    SCRIPT_READ_FOUND,
    SCRIPT_READ_MISSING,
    SCRIPT_READ_WRONG_TYPE,
} ScriptRead;

/*
 * Creates a sandboxed state. It returns NULL when memory runs out. The
 * caller owns the result and releases it with scriptDestroy.
 */
Script* scriptCreate(ScriptPurpose purpose, ScriptLimits limits);

/* Closes the state and releases all of its memory. */
void scriptDestroy(Script* script);

/*
 * Runs a Lua source file. The host reads the file itself, so scripts
 * never open files. It returns false when the file cannot be read, does
 * not compile, raises an error or runs out of memory or instructions;
 * scriptError then tells why.
 */
bool scriptRunFile(Script* script, const char* path);

/* Runs a piece of Lua source text under the given chunk name. */
bool scriptRunText(Script* script, const char* chunkName, const char* text);

/* Returns the message of the last failure, or an empty string. */
const char* scriptError(const Script* script);

/* Restores the full instruction budget, for example once per tick. */
void scriptRefillBudget(Script* script);

/* Returns the number of bytes that the state holds right now. */
size_t scriptMemoryUsed(const Script* script);

/*
 * Opens the global table with the given name. It returns false and opens
 * nothing when the global is not a table.
 */
bool scriptOpenGlobal(Script* script, const char* name);

/* Opens the table stored under a key of the innermost open table. */
bool scriptOpenField(Script* script, const char* key);

/* Opens the table at a position, counted from 1, of the innermost table. */
bool scriptOpenElement(Script* script, uint32_t position);

/* Closes the innermost open table. */
void scriptClose(Script* script);

/* Returns the length of the sequence in the innermost open table. */
uint32_t scriptLength(Script* script);

/*
 * Counts every key of the innermost open table, so a reader can tell
 * whether it holds keys that the reader did not ask for, such as a
 * misspelt name.
 */
uint32_t scriptFieldCount(Script* script);

/* Tells whether the innermost open table has a value under the key. */
bool scriptHasField(Script* script, const char* key);

/*
 * Reads a number under a key and converts it to fixed point, rounding to
 * the nearest step. A number outside the range of Fixed is a wrong type.
 */
ScriptRead scriptReadFixed(Script* script, const char* key, Fixed* value);

/* Reads true or false under a key. Any other value is the wrong type. */
ScriptRead scriptReadBoolean(Script* script, const char* key, bool* value);

/* Reads a whole number under a key. Decimals count as the wrong type. */
ScriptRead scriptReadInteger(Script* script, const char* key, int64_t* value);

/*
 * Reads a string under a key into a buffer of the given capacity. A string
 * that does not fit, terminator included, counts as the wrong type.
 */
ScriptRead scriptReadText(Script* script, const char* key, char* buffer, size_t capacity);

/* Reads a whole number at a position, counted from 1, of the innermost table. */
ScriptRead scriptReadElementInteger(Script* script, uint32_t position, int64_t* value);

/* Reads a string at a position, counted from 1, of the innermost table. */
ScriptRead scriptReadElementText(Script* script, uint32_t position, char* buffer, size_t capacity);

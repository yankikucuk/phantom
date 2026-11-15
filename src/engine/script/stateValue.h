#pragma once

#include "engine/core/byteStream.h"

#include <lua.h>

/*
 * The tables that deterministic scripts keep for saved games, such as
 * mission.state and opponent.state, are written and read here. They may
 * hold booleans, whole numbers, strings and tables whose keys are
 * booleans, whole numbers or strings, nested at most 32 deep. The keys of
 * every table are written in sorted order, so the same state always gives
 * the same bytes. Only the files of src/script include this header.
 *
 * Both functions raise Lua errors, so they must run in protected mode. The
 * name tells the errors which table they are about.
 */

/* Writes the value at the stack index, which must be a table or one of the allowed values. */
void stateValueWrite(lua_State* state, int index, ByteWriter* writer, const char* name);

/* Reads a value and pushes it onto the stack. */
void stateValueRead(lua_State* state, ByteReader* reader, const char* name);

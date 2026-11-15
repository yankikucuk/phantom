#pragma once

#include "engine/script/script.h"

#include <lua.h>

#include <stdbool.h>

/*
 * The parts of the script host that only the other files of src/script
 * may use, such as the mission runtime. They reach the Lua state of a
 * sandboxed script directly, which the rest of the engine never does.
 */

/* Returns the Lua state of the script. */
lua_State* scriptLuaState(Script* script);

/*
 * Calls the function below its arguments on the top of the stack in
 * protected mode, as scriptRunText runs a chunk: the call spends the
 * script's instruction budget and may not grow beyond its memory cap. The
 * results stay on the stack. It returns false when the call raised an
 * error, which scriptError then holds, and leaves no results then.
 */
bool scriptCallProtected(Script* script, int argumentCount, int resultCount);

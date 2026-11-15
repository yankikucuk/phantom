#include "engine/script/stateValue.h"

#include <lauxlib.h>

#include <string.h>

/*
 * A value starts with its kind: 1 false, 2 true, 3 a whole number (i64),
 * 4 a string, whose length is four bytes, and 5 a table, which holds its
 * number of pairs (u32) and its keys and values in sorted order of keys.
 */
enum {
    /* Tables nest at most this deep, which also stops a table that holds itself. */
    MAX_DEPTH = 32,
    VALUE_FALSE = 1,
    VALUE_TRUE = 2,
    VALUE_INTEGER = 3,
    VALUE_STRING = 4,
    VALUE_TABLE = 5,
};

/* The stream that a value goes to or comes from, and the value's name for errors. */
typedef struct ValueContext {
    ByteWriter* writer;
    ByteReader* reader;
    const char* name;
} ValueContext;

/* Orders keys by kind, booleans before whole numbers before strings, and then by value. */
static int keyRank(lua_State* state, int index) {
    int type = lua_type(state, index);
    return type == LUA_TBOOLEAN ? 0 : (type == LUA_TNUMBER ? 1 : 2);
}

/* Tells whether the key at the first index comes after the key at the second. */
static bool keyComesAfter(lua_State* state, int first, int second) {
    int firstRank = keyRank(state, first);
    int secondRank = keyRank(state, second);
    if (firstRank != secondRank) {
        return firstRank > secondRank;
    }
    if (firstRank == 0) {
        return lua_toboolean(state, first) > lua_toboolean(state, second);
    }
    if (firstRank == 1) {
        return lua_tointeger(state, first) > lua_tointeger(state, second);
    }
    size_t firstLength = 0;
    size_t secondLength = 0;
    const char* firstText = lua_tolstring(state, first, &firstLength);
    const char* secondText = lua_tolstring(state, second, &secondLength);
    int order =
        memcmp(firstText, secondText, firstLength < secondLength ? firstLength : secondLength);
    return order > 0 || (order == 0 && firstLength > secondLength);
}

/*
 * Sorts the sequence of keys on the top of the stack by insertion. The
 * tables of a mission's state are small, so the simple sort is enough, and
 * unlike table.sort it cannot be changed by the script.
 */
static void sortKeys(lua_State* state, lua_Integer count) {
    int keys = lua_gettop(state);
    for (lua_Integer position = 2; position <= count; position++) {
        lua_rawgeti(state, keys, position);
        lua_Integer place = position - 1;
        while (place >= 1) {
            lua_rawgeti(state, keys, place);
            if (!keyComesAfter(state, -1, -2)) {
                lua_pop(state, 1);
                break;
            }
            lua_rawseti(state, keys, place + 1);
            place--;
        }
        lua_rawseti(state, keys, place + 1);
    }
}

static void writeValue(lua_State* state, int index, int depth, const ValueContext* context);

/* Writes a table with its pairs in the order of their sorted keys. */
static void writeTable(lua_State* state, int table, int depth, const ValueContext* context) {
    ByteWriter* writer = context->writer;
    if (depth == MAX_DEPTH) {
        luaL_error(state, "%s nests tables more than %d deep", context->name, MAX_DEPTH);
    }
    /* Each level of tables holds its keys, a key and a value on the stack. */
    luaL_checkstack(state, 6, "the state nests tables too deep");
    lua_newtable(state);
    int keys = lua_gettop(state);
    lua_Integer count = 0;
    lua_pushnil(state);
    while (lua_next(state, table) != 0) {
        lua_pop(state, 1);
        int type = lua_type(state, -1);
        if (type != LUA_TBOOLEAN && type != LUA_TNUMBER && type != LUA_TSTRING) {
            luaL_error(state, "the keys of %s must be booleans, numbers or strings", context->name);
        }
        lua_pushvalue(state, -1);
        lua_rawseti(state, keys, ++count);
    }
    sortKeys(state, count);
    byteWriteNumber(writer, VALUE_TABLE, 1);
    byteWriteNumber(writer, (uint64_t)count, 4);
    for (lua_Integer position = 1; position <= count; position++) {
        lua_rawgeti(state, keys, position);
        writeValue(state, lua_gettop(state), depth, context);
        lua_pushvalue(state, -1);
        lua_rawget(state, table);
        writeValue(state, lua_gettop(state), depth, context);
        lua_pop(state, 2);
    }
    lua_pop(state, 1);
}

static void writeValue(lua_State* state, int index, int depth, const ValueContext* context) {
    ByteWriter* writer = context->writer;
    switch (lua_type(state, index)) {
    case LUA_TBOOLEAN:
        byteWriteNumber(writer, lua_toboolean(state, index) ? VALUE_TRUE : VALUE_FALSE, 1);
        break;
    case LUA_TNUMBER:
        byteWriteNumber(writer, VALUE_INTEGER, 1);
        byteWriteNumber(writer, (uint64_t)lua_tointeger(state, index), 8);
        break;
    case LUA_TSTRING: {
        size_t length = 0;
        const char* text = lua_tolstring(state, index, &length);
        byteWriteNumber(writer, VALUE_STRING, 1);
        byteWriteNumber(writer, length, 4);
        byteWrite(writer, text, length);
        break;
    }
    case LUA_TTABLE:
        writeTable(state, index, depth + 1, context);
        break;
    default:
        luaL_error(state, "%s may only hold booleans, whole numbers, strings and tables",
                   context->name);
    }
}

static void readValue(lua_State* state, const ValueContext* context, int depth, bool isKey);

static void readTable(lua_State* state, const ValueContext* context, int depth) {
    ByteReader* reader = context->reader;
    if (depth == MAX_DEPTH) {
        luaL_error(state, "the saved %s nests tables too deep", context->name);
    }
    luaL_checkstack(state, 4, "the saved state nests tables too deep");
    uint32_t count = (uint32_t)byteReadNumber(reader, 4);
    /* Every pair takes at least two bytes, which bounds the count before anything is made. */
    if (reader->broken || count > byteReaderRemaining(reader) / 2) {
        luaL_error(state, "the saved %s is malformed", context->name);
    }
    lua_createtable(state, 0, (int)count);
    for (uint32_t pair = 0; pair < count; pair++) {
        readValue(state, context, depth, true);
        readValue(state, context, depth, false);
        lua_rawset(state, -3);
    }
}

static void readValue(lua_State* state, const ValueContext* context, int depth, bool isKey) {
    ByteReader* reader = context->reader;
    uint64_t kind = byteReadNumber(reader, 1);
    if (kind == VALUE_FALSE || kind == VALUE_TRUE) {
        lua_pushboolean(state, kind == VALUE_TRUE);
    } else if (kind == VALUE_INTEGER) {
        lua_pushinteger(state, (lua_Integer)byteReadNumber(reader, 8));
    } else if (kind == VALUE_STRING) {
        size_t length = (size_t)byteReadNumber(reader, 4);
        const uint8_t* bytes = byteRead(reader, length);
        if (bytes == NULL) {
            luaL_error(state, "the saved %s is malformed", context->name);
        }
        lua_pushlstring(state, (const char*)bytes, length);
    } else if (kind == VALUE_TABLE && !isKey) {
        readTable(state, context, depth + 1);
    } else {
        luaL_error(state, "the saved %s is malformed", context->name);
    }
    if (reader->broken) {
        luaL_error(state, "the saved %s is malformed", context->name);
    }
}

void stateValueWrite(lua_State* state, int index, ByteWriter* writer, const char* name) {
    ValueContext context = {writer, NULL, name};
    writeValue(state, lua_absindex(state, index), 0, &context);
}

void stateValueRead(lua_State* state, ByteReader* reader, const char* name) {
    ValueContext context = {NULL, reader, name};
    readValue(state, &context, 0, false);
}

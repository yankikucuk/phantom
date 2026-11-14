#include "script/missionInternal.h"

#include "core/byteStream.h"
#include "script/scriptState.h"

#include <lauxlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * The mission section of a saved game, as fileFormats.md describes it: the
 * runtime's own data followed by the table mission.state. All numbers are
 * little-endian, and a text is its length as two bytes and its bytes.
 *
 *   header    "PHMS", section version (u32)
 *   random    state (u64), increment (u64)
 *   status    title, objective count (u32) and each objective's key, text
 *             and state (u8), message count (u32) and each message's text,
 *             shown tick (u32) and end tick (u32), the outcome of every
 *             player (u8 each) and whether the mission is over (u8)
 *   timers    count (u32) and each timer's name, due tick (u32), period (u32)
 *   areas     count (u32) and each area's name, x, y, width and height (i32
 *             each) and its bits of the slots inside
 *   state     one value
 *
 * A value starts with its kind: 1 false, 2 true, 3 a whole number (i64),
 * 4 a string, whose length is four bytes, and 5 a table, which holds its
 * number of pairs (u32) and its keys and values in sorted order of keys.
 */

enum {
    SECTION_VERSION = 1,
    /* Tables nest at most this deep, which also stops a table that holds itself. */
    MAX_DEPTH = 32,
    VALUE_FALSE = 1,
    VALUE_TRUE = 2,
    VALUE_INTEGER = 3,
    VALUE_STRING = 4,
    VALUE_TABLE = 5,
};

static const char MAGIC[4] = {'P', 'H', 'M', 'S'};

static void writeStatus(ByteWriter* writer, const MissionStatus* status) {
    byteWriteText(writer, status->title);
    byteWriteNumber(writer, status->objectiveCount, 4);
    for (uint32_t number = 0; number < status->objectiveCount; number++) {
        const MissionObjective* objective = &status->objectives[number];
        byteWriteText(writer, objective->key);
        byteWriteText(writer, objective->text);
        byteWriteNumber(writer, objective->state, 1);
    }
    byteWriteNumber(writer, status->messageCount, 4);
    for (uint32_t number = 0; number < status->messageCount; number++) {
        const MissionMessage* message = &status->messages[number];
        byteWriteText(writer, message->text);
        byteWriteNumber(writer, message->shownTick, 4);
        byteWriteNumber(writer, message->endTick, 4);
    }
    for (uint32_t player = 0; player < WORLD_MAX_PLAYERS; player++) {
        byteWriteNumber(writer, status->outcomes[player], 1);
    }
    byteWriteNumber(writer, status->over, 1);
}

static void readStatus(ByteReader* reader, MissionStatus* status) {
    *status = (MissionStatus){0};
    byteReadText(reader, status->title, sizeof status->title);
    status->objectiveCount = (uint32_t)byteReadNumber(reader, 4);
    reader->broken |= status->objectiveCount > MISSION_MAX_OBJECTIVES;
    for (uint32_t number = 0; number < status->objectiveCount && !reader->broken; number++) {
        MissionObjective* objective = &status->objectives[number];
        byteReadText(reader, objective->key, sizeof objective->key);
        byteReadText(reader, objective->text, sizeof objective->text);
        objective->state = (uint8_t)byteReadNumber(reader, 1);
        reader->broken |= objective->state > MISSION_OBJECTIVE_FAILED;
    }
    status->messageCount = (uint32_t)byteReadNumber(reader, 4);
    reader->broken |= status->messageCount > MISSION_MAX_MESSAGES;
    for (uint32_t number = 0; number < status->messageCount && !reader->broken; number++) {
        MissionMessage* message = &status->messages[number];
        byteReadText(reader, message->text, sizeof message->text);
        message->shownTick = (uint32_t)byteReadNumber(reader, 4);
        message->endTick = (uint32_t)byteReadNumber(reader, 4);
    }
    for (uint32_t player = 0; player < WORLD_MAX_PLAYERS; player++) {
        status->outcomes[player] = (uint8_t)byteReadNumber(reader, 1);
        reader->broken |= status->outcomes[player] > MISSION_LOST;
    }
    status->over = byteReadNumber(reader, 1) != 0;
}

static void writeRuntime(ByteWriter* writer, const Mission* mission) {
    byteWrite(writer, MAGIC, sizeof MAGIC);
    byteWriteNumber(writer, SECTION_VERSION, 4);
    byteWriteNumber(writer, mission->random.state, 8);
    byteWriteNumber(writer, mission->random.increment, 8);
    writeStatus(writer, &mission->status);
    byteWriteNumber(writer, mission->timerCount, 4);
    for (uint32_t number = 0; number < mission->timerCount; number++) {
        const MissionTimer* timer = &mission->timers[number];
        byteWriteText(writer, timer->name);
        byteWriteNumber(writer, timer->dueTick, 4);
        byteWriteNumber(writer, timer->period, 4);
    }
    byteWriteNumber(writer, mission->areaCount, 4);
    for (uint32_t number = 0; number < mission->areaCount; number++) {
        const MissionArea* area = &mission->areas[number];
        byteWriteText(writer, area->name);
        byteWriteNumber(writer, (uint32_t)area->x, 4);
        byteWriteNumber(writer, (uint32_t)area->y, 4);
        byteWriteNumber(writer, (uint32_t)area->width, 4);
        byteWriteNumber(writer, (uint32_t)area->height, 4);
        byteWrite(writer, area->inside, sizeof area->inside);
    }
}

static void readRuntime(ByteReader* reader, Mission* mission) {
    const uint8_t* magic = byteRead(reader, sizeof MAGIC);
    reader->broken |= magic == NULL || memcmp(magic, MAGIC, sizeof MAGIC) != 0;
    reader->broken |= byteReadNumber(reader, 4) != SECTION_VERSION;
    mission->random.state = byteReadNumber(reader, 8);
    mission->random.increment = byteReadNumber(reader, 8);
    readStatus(reader, &mission->status);
    mission->timerCount = (uint32_t)byteReadNumber(reader, 4);
    reader->broken |= mission->timerCount > MISSION_MAX_TIMERS;
    for (uint32_t number = 0; number < mission->timerCount && !reader->broken; number++) {
        MissionTimer* timer = &mission->timers[number];
        byteReadText(reader, timer->name, sizeof timer->name);
        timer->dueTick = (uint32_t)byteReadNumber(reader, 4);
        timer->period = (uint32_t)byteReadNumber(reader, 4);
    }
    mission->areaCount = (uint32_t)byteReadNumber(reader, 4);
    reader->broken |= mission->areaCount > MISSION_MAX_AREAS;
    for (uint32_t number = 0; number < mission->areaCount && !reader->broken; number++) {
        MissionArea* area = &mission->areas[number];
        byteReadText(reader, area->name, sizeof area->name);
        area->x = (int32_t)byteReadNumber(reader, 4);
        area->y = (int32_t)byteReadNumber(reader, 4);
        area->width = (int32_t)byteReadNumber(reader, 4);
        area->height = (int32_t)byteReadNumber(reader, 4);
        const uint8_t* inside = byteRead(reader, sizeof area->inside);
        if (inside != NULL) {
            memcpy(area->inside, inside, sizeof area->inside);
        }
    }
}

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

static void writeValue(lua_State* state, int index, int depth, ByteWriter* writer);

/* Writes a table with its pairs in the order of their sorted keys. */
static void writeTable(lua_State* state, int table, int depth, ByteWriter* writer) {
    if (depth == MAX_DEPTH) {
        luaL_error(state, "mission.state nests tables more than %d deep", MAX_DEPTH);
    }
    /* Each level of tables holds its keys, a key and a value on the stack. */
    luaL_checkstack(state, 6, "mission.state nests tables too deep");
    lua_newtable(state);
    int keys = lua_gettop(state);
    lua_Integer count = 0;
    lua_pushnil(state);
    while (lua_next(state, table) != 0) {
        lua_pop(state, 1);
        int type = lua_type(state, -1);
        if (type != LUA_TBOOLEAN && type != LUA_TNUMBER && type != LUA_TSTRING) {
            luaL_error(state, "the keys of mission.state must be booleans, numbers or strings");
        }
        lua_pushvalue(state, -1);
        lua_rawseti(state, keys, ++count);
    }
    sortKeys(state, count);
    byteWriteNumber(writer, VALUE_TABLE, 1);
    byteWriteNumber(writer, (uint64_t)count, 4);
    for (lua_Integer position = 1; position <= count; position++) {
        lua_rawgeti(state, keys, position);
        writeValue(state, lua_gettop(state), depth, writer);
        lua_pushvalue(state, -1);
        lua_rawget(state, table);
        writeValue(state, lua_gettop(state), depth, writer);
        lua_pop(state, 2);
    }
    lua_pop(state, 1);
}

static void writeValue(lua_State* state, int index, int depth, ByteWriter* writer) {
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
        writeTable(state, index, depth + 1, writer);
        break;
    default:
        luaL_error(state,
                   "mission.state may only hold booleans, whole numbers, strings and tables");
    }
}

/* The mission and the buffer or the bytes that a protected save or restore works on. */
typedef struct StateWork {
    Mission* mission;
    ByteWriter* writer;
    ByteReader* reader;
} StateWork;

/* Pushes the table that the script knows as mission. */
static void pushMissionTable(lua_State* state, const Mission* mission) {
    lua_rawgeti(state, LUA_REGISTRYINDEX, mission->missionTable);
}

/* Writes mission.state, in protected mode, so a bad value raises an error rather than ending. */
static int saveState(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    pushMissionTable(state, work->mission);
    lua_pushliteral(state, "state");
    lua_rawget(state, -2);
    writeValue(state, lua_gettop(state), 0, work->writer);
    return 0;
}

bool missionSave(Mission* mission, MissionBytes* saved, char* error, size_t errorCapacity) {
    *saved = (MissionBytes){0};
    ByteWriter writer = {0};
    writeRuntime(&writer, mission);
    StateWork work = {mission, &writer, NULL};
    lua_State* state = scriptLuaState(mission->script);
    lua_pushcfunction(state, saveState);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(mission->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(mission->script));
        byteWriterRelease(&writer);
        return false;
    }
    if (writer.failed) {
        snprintf(error, errorCapacity, "there is not enough memory to save the mission");
        byteWriterRelease(&writer);
        return false;
    }
    *saved = (MissionBytes){writer.bytes, writer.size};
    return true;
}

static void readValue(lua_State* state, ByteReader* reader, int depth, bool isKey);

static void readTable(lua_State* state, ByteReader* reader, int depth) {
    if (depth == MAX_DEPTH) {
        luaL_error(state, "the saved mission.state nests tables too deep");
    }
    luaL_checkstack(state, 4, "the saved mission.state nests tables too deep");
    uint32_t count = (uint32_t)byteReadNumber(reader, 4);
    /* Every pair takes at least two bytes, which bounds the count before anything is made. */
    if (reader->broken || count > byteReaderRemaining(reader) / 2) {
        luaL_error(state, "the saved mission.state is malformed");
    }
    lua_createtable(state, 0, (int)count);
    for (uint32_t pair = 0; pair < count; pair++) {
        readValue(state, reader, depth, true);
        readValue(state, reader, depth, false);
        lua_rawset(state, -3);
    }
}

static void readValue(lua_State* state, ByteReader* reader, int depth, bool isKey) {
    uint64_t kind = byteReadNumber(reader, 1);
    if (kind == VALUE_FALSE || kind == VALUE_TRUE) {
        lua_pushboolean(state, kind == VALUE_TRUE);
    } else if (kind == VALUE_INTEGER) {
        lua_pushinteger(state, (lua_Integer)byteReadNumber(reader, 8));
    } else if (kind == VALUE_STRING) {
        size_t length = (size_t)byteReadNumber(reader, 4);
        const uint8_t* bytes = byteRead(reader, length);
        if (bytes == NULL) {
            luaL_error(state, "the saved mission.state is malformed");
        }
        lua_pushlstring(state, (const char*)bytes, length);
    } else if (kind == VALUE_TABLE && !isKey) {
        readTable(state, reader, depth + 1);
    } else {
        luaL_error(state, "the saved mission.state is malformed");
    }
    if (reader->broken) {
        luaL_error(state, "the saved mission.state is malformed");
    }
}

/* Reads mission.state and puts it into the mission table, in protected mode. */
static int restoreState(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    pushMissionTable(state, work->mission);
    lua_pushliteral(state, "state");
    readValue(state, work->reader, 0, false);
    if (byteReaderRemaining(work->reader) != 0) {
        luaL_error(state, "the saved mission section has bytes left over");
    }
    lua_rawset(state, -3);
    return 0;
}

bool missionRestore(Mission* mission, const uint8_t* bytes, size_t size, char* error,
                    size_t errorCapacity) {
    ByteReader reader = byteReaderOf(bytes, size);
    readRuntime(&reader, mission);
    if (reader.broken) {
        snprintf(error, errorCapacity, "the saved mission section is malformed");
        return false;
    }
    StateWork work = {mission, NULL, &reader};
    lua_State* state = scriptLuaState(mission->script);
    lua_pushcfunction(state, restoreState);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(mission->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(mission->script));
        return false;
    }
    return true;
}

void missionFreeBytes(MissionBytes* saved) {
    free(saved->bytes);
    *saved = (MissionBytes){0};
}

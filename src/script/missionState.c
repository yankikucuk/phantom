#include "script/missionInternal.h"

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
    FIRST_CAPACITY = 4096,
};

static const char MAGIC[4] = {'P', 'H', 'M', 'S'};

/* A buffer that grows while a section is written. */
typedef struct Writer {
    uint8_t* bytes;
    size_t size;
    size_t capacity;
    bool failed;
} Writer;

/* A cursor over the bytes of a section while it is read. */
typedef struct Reader {
    const uint8_t* bytes;
    size_t size;
    size_t offset;
    bool broken;
} Reader;

static void writeBytes(Writer* writer, const void* bytes, size_t count) {
    if (writer->failed) {
        return;
    }
    if (writer->size + count > writer->capacity) {
        size_t capacity = writer->capacity > 0 ? writer->capacity : FIRST_CAPACITY;
        while (capacity < writer->size + count) {
            capacity *= 2;
        }
        uint8_t* grown = realloc(writer->bytes, capacity);
        if (grown == NULL) {
            writer->failed = true;
            return;
        }
        writer->bytes = grown;
        writer->capacity = capacity;
    }
    memcpy(writer->bytes + writer->size, bytes, count);
    writer->size += count;
}

static void writeNumber(Writer* writer, uint64_t value, size_t byteCount) {
    uint8_t bytes[8];
    for (size_t index = 0; index < byteCount; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
    writeBytes(writer, bytes, byteCount);
}

static void writeText(Writer* writer, const char* text) {
    size_t length = strlen(text);
    writeNumber(writer, length, 2);
    writeBytes(writer, text, length);
}

static const uint8_t* readBytes(Reader* reader, size_t count) {
    if (reader->broken || count > reader->size - reader->offset) {
        reader->broken = true;
        return NULL;
    }
    const uint8_t* bytes = reader->bytes + reader->offset;
    reader->offset += count;
    return bytes;
}

static uint64_t readNumber(Reader* reader, size_t byteCount) {
    const uint8_t* bytes = readBytes(reader, byteCount);
    uint64_t value = 0;
    for (size_t index = 0; bytes != NULL && index < byteCount; index++) {
        value |= (uint64_t)bytes[index] << (8 * index);
    }
    return value;
}

/* Reads a text into a buffer of the given capacity; a text that does not fit breaks the reader. */
static void readText(Reader* reader, char* buffer, size_t capacity) {
    size_t length = (size_t)readNumber(reader, 2);
    const uint8_t* bytes = length < capacity ? readBytes(reader, length) : NULL;
    if (bytes == NULL) {
        reader->broken = true;
        buffer[0] = '\0';
        return;
    }
    memcpy(buffer, bytes, length);
    buffer[length] = '\0';
}

static void writeStatus(Writer* writer, const MissionStatus* status) {
    writeText(writer, status->title);
    writeNumber(writer, status->objectiveCount, 4);
    for (uint32_t number = 0; number < status->objectiveCount; number++) {
        const MissionObjective* objective = &status->objectives[number];
        writeText(writer, objective->key);
        writeText(writer, objective->text);
        writeNumber(writer, objective->state, 1);
    }
    writeNumber(writer, status->messageCount, 4);
    for (uint32_t number = 0; number < status->messageCount; number++) {
        const MissionMessage* message = &status->messages[number];
        writeText(writer, message->text);
        writeNumber(writer, message->shownTick, 4);
        writeNumber(writer, message->endTick, 4);
    }
    for (uint32_t player = 0; player < WORLD_MAX_PLAYERS; player++) {
        writeNumber(writer, status->outcomes[player], 1);
    }
    writeNumber(writer, status->over, 1);
}

static void readStatus(Reader* reader, MissionStatus* status) {
    *status = (MissionStatus){0};
    readText(reader, status->title, sizeof status->title);
    status->objectiveCount = (uint32_t)readNumber(reader, 4);
    reader->broken |= status->objectiveCount > MISSION_MAX_OBJECTIVES;
    for (uint32_t number = 0; number < status->objectiveCount && !reader->broken; number++) {
        MissionObjective* objective = &status->objectives[number];
        readText(reader, objective->key, sizeof objective->key);
        readText(reader, objective->text, sizeof objective->text);
        objective->state = (uint8_t)readNumber(reader, 1);
        reader->broken |= objective->state > MISSION_OBJECTIVE_FAILED;
    }
    status->messageCount = (uint32_t)readNumber(reader, 4);
    reader->broken |= status->messageCount > MISSION_MAX_MESSAGES;
    for (uint32_t number = 0; number < status->messageCount && !reader->broken; number++) {
        MissionMessage* message = &status->messages[number];
        readText(reader, message->text, sizeof message->text);
        message->shownTick = (uint32_t)readNumber(reader, 4);
        message->endTick = (uint32_t)readNumber(reader, 4);
    }
    for (uint32_t player = 0; player < WORLD_MAX_PLAYERS; player++) {
        status->outcomes[player] = (uint8_t)readNumber(reader, 1);
        reader->broken |= status->outcomes[player] > MISSION_LOST;
    }
    status->over = readNumber(reader, 1) != 0;
}

static void writeRuntime(Writer* writer, const Mission* mission) {
    writeBytes(writer, MAGIC, sizeof MAGIC);
    writeNumber(writer, SECTION_VERSION, 4);
    writeNumber(writer, mission->random.state, 8);
    writeNumber(writer, mission->random.increment, 8);
    writeStatus(writer, &mission->status);
    writeNumber(writer, mission->timerCount, 4);
    for (uint32_t number = 0; number < mission->timerCount; number++) {
        const MissionTimer* timer = &mission->timers[number];
        writeText(writer, timer->name);
        writeNumber(writer, timer->dueTick, 4);
        writeNumber(writer, timer->period, 4);
    }
    writeNumber(writer, mission->areaCount, 4);
    for (uint32_t number = 0; number < mission->areaCount; number++) {
        const MissionArea* area = &mission->areas[number];
        writeText(writer, area->name);
        writeNumber(writer, (uint32_t)area->x, 4);
        writeNumber(writer, (uint32_t)area->y, 4);
        writeNumber(writer, (uint32_t)area->width, 4);
        writeNumber(writer, (uint32_t)area->height, 4);
        writeBytes(writer, area->inside, sizeof area->inside);
    }
}

static void readRuntime(Reader* reader, Mission* mission) {
    const uint8_t* magic = readBytes(reader, sizeof MAGIC);
    reader->broken |= magic == NULL || memcmp(magic, MAGIC, sizeof MAGIC) != 0;
    reader->broken |= readNumber(reader, 4) != SECTION_VERSION;
    mission->random.state = readNumber(reader, 8);
    mission->random.increment = readNumber(reader, 8);
    readStatus(reader, &mission->status);
    mission->timerCount = (uint32_t)readNumber(reader, 4);
    reader->broken |= mission->timerCount > MISSION_MAX_TIMERS;
    for (uint32_t number = 0; number < mission->timerCount && !reader->broken; number++) {
        MissionTimer* timer = &mission->timers[number];
        readText(reader, timer->name, sizeof timer->name);
        timer->dueTick = (uint32_t)readNumber(reader, 4);
        timer->period = (uint32_t)readNumber(reader, 4);
    }
    mission->areaCount = (uint32_t)readNumber(reader, 4);
    reader->broken |= mission->areaCount > MISSION_MAX_AREAS;
    for (uint32_t number = 0; number < mission->areaCount && !reader->broken; number++) {
        MissionArea* area = &mission->areas[number];
        readText(reader, area->name, sizeof area->name);
        area->x = (int32_t)readNumber(reader, 4);
        area->y = (int32_t)readNumber(reader, 4);
        area->width = (int32_t)readNumber(reader, 4);
        area->height = (int32_t)readNumber(reader, 4);
        const uint8_t* inside = readBytes(reader, sizeof area->inside);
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

static void writeValue(lua_State* state, int index, int depth, Writer* writer);

/* Writes a table with its pairs in the order of their sorted keys. */
static void writeTable(lua_State* state, int table, int depth, Writer* writer) {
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
    writeNumber(writer, VALUE_TABLE, 1);
    writeNumber(writer, (uint64_t)count, 4);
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

static void writeValue(lua_State* state, int index, int depth, Writer* writer) {
    switch (lua_type(state, index)) {
    case LUA_TBOOLEAN:
        writeNumber(writer, lua_toboolean(state, index) ? VALUE_TRUE : VALUE_FALSE, 1);
        break;
    case LUA_TNUMBER:
        writeNumber(writer, VALUE_INTEGER, 1);
        writeNumber(writer, (uint64_t)lua_tointeger(state, index), 8);
        break;
    case LUA_TSTRING: {
        size_t length = 0;
        const char* text = lua_tolstring(state, index, &length);
        writeNumber(writer, VALUE_STRING, 1);
        writeNumber(writer, length, 4);
        writeBytes(writer, text, length);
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
    Writer* writer;
    Reader* reader;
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
    Writer writer = {0};
    writeRuntime(&writer, mission);
    StateWork work = {mission, &writer, NULL};
    lua_State* state = scriptLuaState(mission->script);
    lua_pushcfunction(state, saveState);
    lua_pushlightuserdata(state, &work);
    if (!scriptCallProtected(mission->script, 1, 0)) {
        snprintf(error, errorCapacity, "%s", scriptError(mission->script));
        free(writer.bytes);
        return false;
    }
    if (writer.failed) {
        snprintf(error, errorCapacity, "there is not enough memory to save the mission");
        free(writer.bytes);
        return false;
    }
    *saved = (MissionBytes){writer.bytes, writer.size};
    return true;
}

static void readValue(lua_State* state, Reader* reader, int depth, bool isKey);

static void readTable(lua_State* state, Reader* reader, int depth) {
    if (depth == MAX_DEPTH) {
        luaL_error(state, "the saved mission.state nests tables too deep");
    }
    luaL_checkstack(state, 4, "the saved mission.state nests tables too deep");
    uint32_t count = (uint32_t)readNumber(reader, 4);
    /* Every pair takes at least two bytes, which bounds the count before anything is made. */
    if (reader->broken || count > (reader->size - reader->offset) / 2) {
        luaL_error(state, "the saved mission.state is malformed");
    }
    lua_createtable(state, 0, (int)count);
    for (uint32_t pair = 0; pair < count; pair++) {
        readValue(state, reader, depth, true);
        readValue(state, reader, depth, false);
        lua_rawset(state, -3);
    }
}

static void readValue(lua_State* state, Reader* reader, int depth, bool isKey) {
    uint64_t kind = readNumber(reader, 1);
    if (kind == VALUE_FALSE || kind == VALUE_TRUE) {
        lua_pushboolean(state, kind == VALUE_TRUE);
    } else if (kind == VALUE_INTEGER) {
        lua_pushinteger(state, (lua_Integer)readNumber(reader, 8));
    } else if (kind == VALUE_STRING) {
        size_t length = (size_t)readNumber(reader, 4);
        const uint8_t* bytes = readBytes(reader, length);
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
    if (work->reader->offset != work->reader->size) {
        luaL_error(state, "the saved mission section has bytes left over");
    }
    lua_rawset(state, -3);
    return 0;
}

bool missionRestore(Mission* mission, const uint8_t* bytes, size_t size, char* error,
                    size_t errorCapacity) {
    Reader reader = {bytes, size, 0, false};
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

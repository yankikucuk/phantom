#include "strategy/mission/missionInternal.h"

#include "engine/core/byteStream.h"
#include "engine/script/scriptState.h"
#include "engine/script/stateValue.h"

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
 *             player (u8 each), whether the mission is over (u8) and, from
 *             the second version on, the name of its music
 *   timers    count (u32) and each timer's name, due tick (u32), period (u32)
 *   areas     count (u32) and each area's name, x, y, width and height (i32
 *             each) and its bits of the slots inside
 *   cut-scene from the fourth version on, the name of the cut-scene whose
 *             end the mission waits for, empty for none, and the tick that
 *             asked for it (u32)
 *   kind      from the third version on, how the state follows (u8): 0 for
 *             the table of a Lua script, 1 for the block of a mission in C
 *   state     the table as one value, as stateValue.c writes it, or the
 *             block's size (u32) and its bytes
 */

enum {
    /*
     * The second version added the mission's music, the third the kind of
     * the state, for missions written in C, and the fourth the cut-scene
     * whose end the mission waits for. A section of an older version is
     * still read, with the game's first piece as its music, the state of a
     * Lua script and no cut-scene to wait for, which is how saved games are
     * upgraded.
     */
    SECTION_VERSION = 4,
    STATE_OF_SCRIPT = 0,
    STATE_OF_BLOCK = 1,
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
    byteWriteText(writer, status->music);
}

static void readStatus(ByteReader* reader, uint32_t version, MissionStatus* status) {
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
    if (version >= 2) {
        byteReadText(reader, status->music, sizeof status->music);
    }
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
    byteWriteText(writer, mission->awaitedCutscene);
    byteWriteNumber(writer, mission->awaitedCutsceneTick, 4);
}

/* Reads the runtime's own data and returns the section's version. */
static uint32_t readRuntime(ByteReader* reader, Mission* mission) {
    const uint8_t* magic = byteRead(reader, sizeof MAGIC);
    reader->broken |= magic == NULL || memcmp(magic, MAGIC, sizeof MAGIC) != 0;
    uint32_t version = (uint32_t)byteReadNumber(reader, 4);
    reader->broken |= version == 0 || version > SECTION_VERSION;
    mission->random.state = byteReadNumber(reader, 8);
    mission->random.increment = byteReadNumber(reader, 8);
    readStatus(reader, version, &mission->status);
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
    mission->awaitedCutscene[0] = '\0';
    mission->awaitedCutsceneTick = 0;
    if (version >= 4) {
        byteReadText(reader, mission->awaitedCutscene, sizeof mission->awaitedCutscene);
        mission->awaitedCutsceneTick = (uint32_t)byteReadNumber(reader, 4);
    }
    return version;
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
    stateValueWrite(state, lua_gettop(state), work->writer, "mission.state");
    return 0;
}

/* Writes the block of a mission in C after the runtime's data, as it is. */
static bool saveBlock(Mission* mission, ByteWriter* writer, MissionBytes* saved, char* error,
                      size_t errorCapacity) {
    byteWriteNumber(writer, STATE_OF_BLOCK, 1);
    byteWriteNumber(writer, mission->native->stateSize, 4);
    byteWrite(writer, mission->nativeState, mission->native->stateSize);
    if (writer->failed) {
        snprintf(error, errorCapacity, "there is not enough memory to save the mission");
        byteWriterRelease(writer);
        return false;
    }
    *saved = (MissionBytes){writer->bytes, writer->size};
    return true;
}

bool missionSave(Mission* mission, MissionBytes* saved, char* error, size_t errorCapacity) {
    *saved = (MissionBytes){0};
    ByteWriter writer = {0};
    writeRuntime(&writer, mission);
    if (mission->native != NULL) {
        return saveBlock(mission, &writer, saved, error, errorCapacity);
    }
    byteWriteNumber(&writer, STATE_OF_SCRIPT, 1);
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

/* Reads mission.state and puts it into the mission table, in protected mode. */
static int restoreState(lua_State* state) {
    const StateWork* work = lua_touserdata(state, 1);
    pushMissionTable(state, work->mission);
    lua_pushliteral(state, "state");
    stateValueRead(state, work->reader, "mission.state");
    if (byteReaderRemaining(work->reader) != 0) {
        luaL_error(state, "the saved mission section has bytes left over");
    }
    lua_rawset(state, -3);
    return 0;
}

/* Reads the block of a mission in C, which must have the size the game states. */
static bool restoreBlock(Mission* mission, ByteReader* reader, char* error, size_t errorCapacity) {
    uint64_t blockSize = byteReadNumber(reader, 4);
    const uint8_t* block = blockSize == mission->native->stateSize && blockSize > 0
                               ? byteRead(reader, (size_t)blockSize)
                               : NULL;
    if (reader->broken || blockSize != mission->native->stateSize ||
        (blockSize > 0 && block == NULL) || byteReaderRemaining(reader) != 0) {
        snprintf(error, errorCapacity, "the saved state of the mission does not fit this mission");
        return false;
    }
    if (blockSize > 0) {
        memcpy(mission->nativeState, block, (size_t)blockSize);
    }
    return true;
}

bool missionRestore(Mission* mission, const uint8_t* bytes, size_t size, char* error,
                    size_t errorCapacity) {
    ByteReader reader = byteReaderOf(bytes, size);
    uint32_t version = readRuntime(&reader, mission);
    uint32_t kind = version >= 3 ? (uint32_t)byteReadNumber(&reader, 1) : STATE_OF_SCRIPT;
    if (reader.broken) {
        snprintf(error, errorCapacity, "the saved mission section is malformed");
        return false;
    }
    if ((kind == STATE_OF_BLOCK) != (mission->native != NULL)) {
        snprintf(error, errorCapacity,
                 "the saved mission was written in another way than this one");
        return false;
    }
    if (mission->native != NULL) {
        return restoreBlock(mission, &reader, error, errorCapacity);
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

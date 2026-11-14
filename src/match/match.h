#pragma once

#include "data/mapLoader.h"
#include "replay/replay.h"
#include "script/mission.h"
#include "simulation/commands.h"
#include "simulation/definitions.h"
#include "simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A match ties one game together: it loads the definitions and the map,
 * creates the world with the starting units, starts the map's mission
 * script when the game is a mission, takes the commands of each tick from
 * the command queue or from a replay, runs the mission after every tick,
 * and records a replay when asked to. The windowed program, the headless
 * mode and the tests all run their games through a match, so they share
 * one path.
 */

enum {
    MATCH_ERROR_CAPACITY = 512,
};

/* The settings say how a match starts, and the paths may be NULL. */
typedef struct MatchSettings {
    const char* gameFolder;
    /* This names the map to play, but a replay names its own map, which wins. */
    const char* mapName;
    /*
     * This names a mission to play instead of a map. A mission is a map
     * whose folder also holds the script mission.lua, as fileFormats.md
     * describes, so the name is the map's name.
     */
    const char* missionName;
    /* This is the seed of the simulation, and a replay brings its own seed as well. */
    uint64_t seed;
    /* This names the replay file to write while playing. */
    const char* recordPath;
    /* This names the replay file to play back instead of using the queue. */
    const char* replayPath;
} MatchSettings;

/*
 * The state of a match. It is large, so it belongs on the heap rather than
 * on the stack. The queue is where the interface puts the local player's
 * commands.
 */
typedef struct Match {
    GameDefinitions definitions;
    GameMap map;
    World world;
    CommandQueue queue;
    bool recording;
    ReplayWriter writer;
    bool replaying;
    ReplayReader reader;
    uint32_t hashInterval;
    /* This counts the stored hashes compared so far during a playback. */
    uint32_t hashesChecked;
    /* This is the first tick whose hash differed from the replay, or zero. */
    uint32_t firstMismatchTick;
    /* This tells whether the playback reached the end of the replay or found it broken. */
    bool replayFinished;
    /* The mission's runtime, or NULL when the game is not a mission. */
    Mission* mission;
    uint64_t missionHash;
    char error[MATCH_ERROR_CAPACITY];
} Match;

/*
 * Starts a match. It returns false and writes the reason into the match's
 * error buffer when loading fails, when a replay does not belong to these
 * definitions and this map, or when the replay file cannot be created. In
 * that case nothing needs to be ended.
 */
bool matchStart(Match* match, const MatchSettings* settings);

/*
 * Runs one tick, followed by the mission. During a playback the tick's
 * commands come from the replay and its hashes are compared. Once the
 * replay is finished or the mission is over, the call does nothing.
 */
void matchStep(Match* match);

/* Tells whether the match's mission has decided its outcome, which ends the game. */
bool matchMissionOver(const Match* match);

/* Returns the status of the match's mission, or NULL when the game is not a mission. */
const MissionStatus* matchMissionStatus(const Match* match);

/*
 * Ends the match. A recording receives its end record here. It returns
 * false when the recording could not be written completely.
 */
bool matchEnd(Match* match);

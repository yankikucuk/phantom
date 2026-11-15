#pragma once

#include "engine/save/saveFile.h"
#include "strategy/behaviour/behaviours.h"
#include "strategy/data/mapLoader.h"
#include "strategy/data/mods.h"
#include "strategy/match/gameCode.h"
#include "strategy/mission/mission.h"
#include "strategy/opponent/opponent.h"
#include "strategy/replay/replay.h"
#include "strategy/simulation/commands.h"
#include "strategy/simulation/craterLog.h"
#include "strategy/simulation/definitions.h"
#include "strategy/simulation/world.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * A match ties one game together: it loads the definitions and the map,
 * creates the world with the starting units, starts the map's mission
 * script when the game is a mission and the computer opponents, takes the
 * commands of each tick from the command queue or from a replay, runs the
 * mission after every tick and lets the opponents think, whose commands go
 * into the queue for the next tick, and records a replay when asked to. The windowed program, the
 * headless mode and the tests all run their games through a match, so they share one path.
 */

enum {
    MATCH_ERROR_CAPACITY = 512,
    MATCH_OPPONENT_NAME_CAPACITY = 32,
};

/*
 * A computer opponent of a match: the player it plays, counted from zero,
 * the name of its script in the game's opponents folder and its difficulty.
 */
typedef struct MatchOpponent {
    uint8_t player;
    char script[MATCH_OPPONENT_NAME_CAPACITY];
    OpponentDifficulty difficulty;
} MatchOpponent;

/* The settings say how a match starts, and the paths may be NULL. */
typedef struct MatchSettings {
    const char* gameFolder;
    /* The game's code, such as its missions in C, or NULL for a game of data alone. */
    const GameCode* code;
    /* The mods of the run, which must outlive the match, or NULL for none. */
    const ModSet* mods;
    /* This names the map to play, but a replay names its own map, which wins. */
    const char* mapName;
    /*
     * This names a mission to play instead of a map. A mission is a map
     * whose map.lua names a mission of the game's code, or whose folder
     * holds the script mission.lua, as fileFormats.md describes, so the
     * name is the map's name.
     */
    const char* missionName;
    /* This is the seed of the simulation, and a replay brings its own seed as well. */
    uint64_t seed;
    /* This names the replay file to write while playing. */
    const char* recordPath;
    /* This names the replay file to play back instead of using the queue. */
    const char* replayPath;
    /*
     * This names a saved game to continue, which brings its own map,
     * mission and seed. A loaded game is recorded from the saved game it
     * goes on from, which the replay carries.
     */
    const char* loadPath;
    /*
     * The players that computer opponents play. A replay brings their
     * commands and a saved game their state, so neither takes any here.
     */
    MatchOpponent opponents[WORLD_MAX_PLAYERS];
    uint32_t opponentCount;
    /*
     * This turns the fog of war off for the match when the game has it on.
     * A replay and a saved game bring their own.
     */
    bool fogDisabled;
} MatchSettings;

/*
 * The state of a match. It is large, so it belongs on the heap rather than
 * on the stack. The queue is where the interface puts the local player's
 * commands. In a multiplayer game the interface puts them into the outbox
 * instead, where they wait until their turn goes out to the relay, and the
 * relay's turns fill the queue.
 */
typedef struct Match {
    /* The game's code, which the match's missions and opponents come from, and the mods. */
    const GameCode* code;
    const ModSet* mods;
    GameDefinitions definitions;
    GameMap map;
    World world;
    CommandQueue queue;
    CommandQueue outbox;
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
    /* The computer opponents, which do not run while a replay is played back. */
    uint32_t opponentCount;
    MatchOpponent opponentSettings[WORLD_MAX_PLAYERS];
    Opponent* opponents[WORLD_MAX_PLAYERS];
    uint64_t opponentHashes[WORLD_MAX_PLAYERS];
    /* The seed the match started with, which a saved game records. */
    uint64_t seed;
    char mapName[SAVE_TEXT_CAPACITY];
    /* A loaded game keeps its file until the end, so the interface can read its own section. */
    bool loaded;
    SaveFile loadedFile;
    char error[MATCH_ERROR_CAPACITY];
    /* The craters of play, which a renderer draws and saved games keep. */
    CraterLog craters;
    /*
     * The Lua behaviours of the mods, or NULL without any, and the code that
     * the world runs: the game's, followed by the behaviours'.
     */
    Behaviours* behaviours;
    const SimulationCode* simulation;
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

/*
 * Lets a computer opponent take over a player during the game, as when a
 * player of a multiplayer game leaves. It starts at once, so every machine
 * must add it before the same tick. It returns false and writes the reason
 * when the opponent cannot be created, during a playback, or when another
 * opponent plays the player already.
 */
bool matchAddOpponent(Match* match, const char* gameFolder, const MatchOpponent* settings);

/*
 * Stops the computer opponent that plays the player, as when a player of a
 * multiplayer game takes the slot back. Every machine must remove it before
 * the same tick. It returns false when no opponent plays the player.
 */
bool matchRemoveOpponent(Match* match, uint8_t player);

/* Tells whether the match's mission has decided its outcome, which ends the game. */
bool matchMissionOver(const Match* match);

/* Returns the status of the match's mission, or NULL when the game is not a mission. */
const MissionStatus* matchMissionStatus(const Match* match);

/* What the caller adds to a saved game besides the match's own sections. */
typedef struct MatchSaveExtras {
    /* Sections of the caller's own, such as the interface's. */
    const SaveSection* sections;
    uint32_t sectionCount;
    /* A small picture of the game for the header, or NULL for none. */
    const uint8_t* thumbnail;
    uint32_t thumbnailWidth;
    uint32_t thumbnailHeight;
} MatchSaveExtras;

/*
 * Writes a saved game of the match as it stands between two ticks: the
 * header, the simulation, the commands that wait in the queue and the
 * mission, followed by the extras, which may be NULL. It returns false and
 * writes the reason into the error buffer when the game cannot be saved;
 * a replay that is being played back cannot.
 */
bool matchSave(Match* match, const char* path, const MatchSaveExtras* extras, char* error,
               size_t errorCapacity);

/*
 * Returns a section of the saved game that the match was loaded from, such
 * as the interface's, or NULL when the match was not loaded or the file has
 * no such section.
 */
const SaveSection* matchLoadedSection(const Match* match, const char tag[4]);

/*
 * Ends the match. A recording receives its end record here. It returns
 * false when the recording could not be written completely.
 */
bool matchEnd(Match* match);

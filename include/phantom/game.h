#pragma once

#include "phantom/component.h"
#include "phantom/export.h"
#include "phantom/mission.h"
#include "phantom/opponent.h"
#include "phantom/panel.h"
#include "phantom/version.h"

/*
 * A game describes itself to the engine and hands over: its program's
 * main fills a PhantomGame and returns what phantomRun returns. The engine
 * then runs everything else, the window or the headless mode, the lobby,
 * matches, saves, replays and multiplayer, as docs/decisions/engineSdk.md
 * describes.
 *
 *     int main(int argc, char** argv) {
 *         PhantomGame game = {
 *             .interfaceVersion = PHANTOM_VERSION_MAJOR,
 *             .name = "Proving Ground",
 *             .version = "1.0.0",
 *             .dataFolder = "data",
 *             .defaultMap = "crossing",
 *         };
 *         return phantomRun(&game, argc, argv);
 *     }
 */
/*
 * The parts of a game that mods may change, as docs/decisions/engineSdk.md
 * decides. Nothing is open unless the game opens it, and the permissions
 * live in the game's code, so a mod cannot open what the game keeps
 * closed. Lua missions and opponents in the game's data folder count as
 * mods: the engine runs them only when their part is open. The parts of
 * definitions, maps and behaviours are kept for mod packages.
 */
typedef enum PhantomModdingPart {
    PHANTOM_MOD_DEFINITIONS = 1 << 0,
    PHANTOM_MOD_MAPS = 1 << 1,
    PHANTOM_MOD_MISSIONS = 1 << 2,
    PHANTOM_MOD_OPPONENTS = 1 << 3,
    PHANTOM_MOD_BEHAVIOURS = 1 << 4,
} PhantomModdingPart;

typedef struct PhantomGame {
    /*
     * The major version of the public interface that the game was written
     * for, which is PHANTOM_VERSION_MAJOR when it is compiled. The engine
     * refuses to run a game of another major version.
     */
    int interfaceVersion;
    /* The game's name and version, as its maker states them. */
    const char* name;
    const char* version;
    /*
     * The folder of the game's data: its game.lua, definitions, maps and
     * art. A relative path is taken from the working folder. The option
     * --game replaces it for one run.
     */
    const char* dataFolder;
    /* The map that a run plays when the command line names none. */
    const char* defaultMap;
    /*
     * The game's missions, which maps name in map.lua. The array must live
     * as long as phantomRun runs; it may be NULL when the count is zero.
     */
    const PhantomMissionDefinition* missions;
    int missionCount;
    /*
     * The game's computer opponents, which --opponent and the lobby choose
     * by name. The array must live as long as phantomRun runs.
     */
    const PhantomOpponentDefinition* opponents;
    int opponentCount;
    /*
     * The opponent that the lobby puts into slots and that takes over a
     * player who leaves a multiplayer game. When it is NULL, the first of
     * the opponents is chosen, or the script opponents/standard.lua when the
     * game has none in C.
     */
    const char* computerOpponent;
    /*
     * The game's own components, which definitions name by their tables,
     * and the systems that run on their entities, as phantom/component.h
     * describes. The arrays must live as long as phantomRun runs.
     */
    const PhantomComponentDefinition* components;
    int componentCount;
    const PhantomSystemDefinition* systems;
    int systemCount;
    /* The parts that mods may change, PhantomModdingPart values joined by |, or zero. */
    unsigned modding;
    /*
     * The game's own panels over the map, as phantom/panel.h describes,
     * drawn in their order. The array must live as long as phantomRun runs.
     */
    const PhantomPanelDefinition* panels;
    int panelCount;
} PhantomGame;

/*
 * Runs the game with the program's command line and returns the exit
 * status for main: zero when everything succeeded. It writes the reason
 * of a failure to the standard error, such as a description that misses
 * a name, was written for another major version, or gives two missions
 * or two opponents the same name.
 */
PHANTOM_API int phantomRun(const PhantomGame* game, int argumentCount, char** arguments);

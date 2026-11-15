#pragma once

#include "phantom/mission.h"
#include "phantom/opponent.h"
#include "phantom/panel.h"
#include "strategy/simulation/gameComponents.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The code that a game wrote in C and gave the engine in its description,
 * as docs/decisions/engineSdk.md decides: its name and version, which say
 * which build of the game a match was played with, its missions, its
 * computer opponents and its own components and systems. A
 * match without code plays only what the game's data and its mods bring.
 */
typedef struct GameCode {
    const char* name;
    const char* version;
    const PhantomMissionDefinition* missions;
    uint32_t missionCount;
    const PhantomOpponentDefinition* opponents;
    uint32_t opponentCount;
    SimulationCode simulation;
    /* The parts that mods may change, as the PhantomModdingPart values of phantom/game.h. */
    uint32_t modding;
    /* The game's panels over the map, which only the window draws. */
    const PhantomPanelDefinition* panels;
    uint32_t panelCount;
} GameCode;

/*
 * Tells whether mods may change the part, a PhantomModdingPart value. A
 * match without code, which only the engine's own tests start, keeps
 * every part open.
 */
bool gameCodeAllowsMods(const GameCode* code, uint32_t part);

/* Returns the components and systems of the code, or NULL when there is no code. */
const SimulationCode* gameCodeSimulation(const GameCode* code);

/* Finds the game's mission of the name, or returns NULL. The code may be NULL. */
const PhantomMissionDefinition* gameCodeMission(const GameCode* code, const char* name);

/* Finds the game's computer opponent of the name, or returns NULL. The code may be NULL. */
const PhantomOpponentDefinition* gameCodeOpponent(const GameCode* code, const char* name);

/*
 * Hashes what stands for a piece of the game's code that cannot be read:
 * the game's name and version and the piece's name. A replay or a saved
 * game therefore continues only with the same build of the game.
 */
uint64_t gameCodeHash(const GameCode* code, const char* name);

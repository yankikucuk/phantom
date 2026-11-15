#pragma once

#include "phantom/mission.h"

#include <stdint.h>

/*
 * The code that a game wrote in C and gave the engine in its description,
 * as docs/decisions/engineSdk.md decides: its name and version, which say
 * which build of the game a match was played with, and its missions. A
 * match without code plays only what the game's data and its mods bring.
 */
typedef struct GameCode {
    const char* name;
    const char* version;
    const PhantomMissionDefinition* missions;
    uint32_t missionCount;
} GameCode;

/* Finds the game's mission of the name, or returns NULL. The code may be NULL. */
const PhantomMissionDefinition* gameCodeMission(const GameCode* code, const char* name);

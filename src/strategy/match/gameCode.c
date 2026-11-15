#include "strategy/match/gameCode.h"

#include "engine/core/stateHash.h"
#include "phantom/game.h"

#include <string.h>

const PhantomMissionDefinition* gameCodeMission(const GameCode* code, const char* name) {
    for (uint32_t number = 0; code != NULL && number < code->missionCount; number++) {
        const PhantomMissionDefinition* mission = &code->missions[number];
        if (mission->name != NULL && strcmp(mission->name, name) == 0) {
            return mission;
        }
    }
    return NULL;
}

const PhantomOpponentDefinition* gameCodeOpponent(const GameCode* code, const char* name) {
    for (uint32_t number = 0; code != NULL && number < code->opponentCount; number++) {
        const PhantomOpponentDefinition* opponent = &code->opponents[number];
        if (opponent->name != NULL && strcmp(opponent->name, name) == 0) {
            return opponent;
        }
    }
    return NULL;
}

uint64_t gameCodeHash(const GameCode* code, const char* name) {
    StateHash hash = stateHashBegin();
    stateHashBytes(&hash, code->name, strlen(code->name) + 1);
    stateHashBytes(&hash, code->version, strlen(code->version) + 1);
    stateHashBytes(&hash, name, strlen(name) + 1);
    return hash.value;
}

const SimulationCode* gameCodeSimulation(const GameCode* code) {
    return code != NULL ? &code->simulation : NULL;
}

bool gameCodeAllowsMods(const GameCode* code, uint32_t part) {
    return code == NULL || (code->modding & part) != 0;
}

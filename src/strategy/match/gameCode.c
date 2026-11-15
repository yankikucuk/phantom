#include "strategy/match/gameCode.h"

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

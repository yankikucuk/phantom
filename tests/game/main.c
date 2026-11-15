/*
 * The test game of the engine: a game made the way any game is made with
 * the kit, from its data in the folder data and this program, which
 * includes nothing but the public headers. Its content is the old proving
 * ground's, whose Lua mission and opponent stay as mods that the game
 * allows (it opens every part to mods), so the tests cover both ways of writing them. Beside them
 * it gives one mission in C, which the map outpost names.
 *
 * The outpost asks the blue player to hold out for twenty seconds. A
 * message warns halfway, and losing every building loses the mission.
 */
#include "phantom/phantom.h"

#include <stdint.h>

enum {
    BLUE = 1,
    HOLD_SECONDS = 20,
};

/* The outpost remembers how many of its warnings it gave. */
typedef struct OutpostState {
    uint32_t warnings;
} OutpostState;

static void outpostStart(PhantomMission* mission, void* state) {
    (void)state;
    phantomMissionSetTitle(mission, "Outpost");
    phantomMissionSetObjective(mission, "hold", "Hold out for twenty seconds");
    phantomMissionStartTimer(mission, "half", HOLD_SECONDS / 2);
    phantomMissionStartTimer(mission, "end", HOLD_SECONDS);
}

static void outpostTimer(PhantomMission* mission, void* state, const char* timer) {
    OutpostState* outpost = state;
    if (timer[0] == 'h') {
        outpost->warnings++;
        phantomMissionShowMessage(mission, "Half of the time has passed", -1);
        return;
    }
    phantomMissionCompleteObjective(mission, "hold");
    phantomMissionWin(mission, BLUE);
}

static void outpostDestroyed(PhantomMission* mission, void* state, const PhantomUnit* unit) {
    (void)state;
    if (unit->building && unit->owner == BLUE &&
        phantomMissionBuildings(mission, BLUE, NULL, 0) == 0) {
        phantomMissionFailObjective(mission, "hold");
        phantomMissionLose(mission, BLUE);
    }
}

static const PhantomMissionDefinition MISSIONS[] = {
    {
        .name = "outpost",
        .stateSize = sizeof(OutpostState),
        .onStart = outpostStart,
        .onTimer = outpostTimer,
        .onUnitDestroyed = outpostDestroyed,
    },
};

int main(int argumentCount, char** arguments) {
    PhantomGame game = {
        .interfaceVersion = PHANTOM_VERSION_MAJOR,
        .name = "Test Game",
        .version = "1.0.0",
        .dataFolder = "data",
        .defaultMap = "crossing",
        .missions = MISSIONS,
        .missionCount = 1,
        /* The engine's test game opens every part, so the tests can try every kind of mod. */
        .modding = PHANTOM_MOD_DEFINITIONS | PHANTOM_MOD_MAPS | PHANTOM_MOD_MISSIONS |
                   PHANTOM_MOD_OPPONENTS | PHANTOM_MOD_BEHAVIOURS,
    };
    return phantomRun(&game, argumentCount, arguments);
}
